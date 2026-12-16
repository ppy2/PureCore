// SPDX-License-Identifier: GPL-2.0+
/*
 * PureCore vendor-specific raw audio function.
 *
 * Second function of the composite gadget.  It exposes a virtual ALSA
 * capture card (via the u_audio framework) and receives raw stereo frames
 * through a bulk OUT endpoint.  The host selects the format/rate with a
 * vendor control request; the userspace uac2_router listens to the
 * uac_cardN uevents and automatically switches the I2S path to the
 * active USB function.
 *
 * Interface layout (selected by bAlternateSetting):
 *   alt 0 - idle, no endpoints
 *   alt 1 - streaming: bulk OUT (audio) + bulk IN (status)
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/usb/composite.h>
#include <linux/usb/ch9.h>
#include <linux/usb/gadget.h>
#include <linux/configfs.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "u_audio.h"
#include "u_os_desc.h"

/* ── Supported formats ─────────────────────────────────────────── */

static const unsigned int vendor_pcm_rates[] = {
	44100, 48000, 88200, 96000, 176400, 192000,
	352800, 384000, 705600, 768000,
};

static const unsigned int vendor_dsd_rates[] = {
	2822400, 5644800, 11289600, 22579200, 3072000, 6144000,
	12288000, 24576000,
};

#define VENDOR_RATE_COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* Vendor control requests (no data stage for SET_FORMAT). */
#define VENDOR_REQ_SET_FORMAT	0x10
#define VENDOR_REQ_START	0x11
#define VENDOR_REQ_STOP		0x12
#define VENDOR_REQ_GET_STATUS	0x13

#define VENDOR_FMT_PCM		0
#define VENDOR_FMT_DSD		1

/* DeviceInterfaceGUID exposed to Windows via MS OS 1.0 descriptors. */
#define VENDOR_WINUSB_GUID	"{4C1E9A72-6B3D-4F58-A2E7-9D0C5B8F1A36}"

/* ── Descriptors ───────────────────────────────────────────────── */

static struct usb_interface_descriptor vendor_intf0_desc = {
	.bLength =		sizeof(vendor_intf0_desc),
	.bDescriptorType =	USB_DT_INTERFACE,
	.bInterfaceNumber =	0, /* dynamic */
	.bAlternateSetting =	0,
	.bNumEndpoints =	0,
	.bInterfaceClass =	USB_CLASS_VENDOR_SPEC,
	.bInterfaceSubClass =	0,
	.bInterfaceProtocol =	0,
	.iInterface =		0,
};

static struct usb_interface_descriptor vendor_intf1_desc = {
	.bLength =		sizeof(vendor_intf1_desc),
	.bDescriptorType =	USB_DT_INTERFACE,
	.bInterfaceNumber =	0, /* dynamic */
	.bAlternateSetting =	1,
	.bNumEndpoints =	2,
	.bInterfaceClass =	USB_CLASS_VENDOR_SPEC,
	.bInterfaceSubClass =	0,
	.bInterfaceProtocol =	0,
	.iInterface =		0,
};

static struct usb_endpoint_descriptor fs_epout_desc = {
	.bLength =		USB_DT_ENDPOINT_SIZE,
	.bDescriptorType =	USB_DT_ENDPOINT,
	.bEndpointAddress =	USB_DIR_OUT,
	.bmAttributes =		USB_ENDPOINT_XFER_BULK,
	.wMaxPacketSize =	cpu_to_le16(64),
	.bInterval =		0,
};

static struct usb_endpoint_descriptor hs_epout_desc = {
	.bLength =		USB_DT_ENDPOINT_SIZE,
	.bDescriptorType =	USB_DT_ENDPOINT,
	.bEndpointAddress =	USB_DIR_OUT,
	.bmAttributes =		USB_ENDPOINT_XFER_BULK,
	.wMaxPacketSize =	cpu_to_le16(512),
	.bInterval =		0,
};

static struct usb_endpoint_descriptor ss_epout_desc = {
	.bLength =		USB_DT_ENDPOINT_SIZE,
	.bDescriptorType =	USB_DT_ENDPOINT,
	.bEndpointAddress =	USB_DIR_OUT,
	.bmAttributes =		USB_ENDPOINT_XFER_BULK,
	.wMaxPacketSize =	cpu_to_le16(1024),
	.bInterval =		0,
};

static struct usb_ss_ep_comp_descriptor ss_epout_comp_desc = {
	.bLength =		sizeof(ss_epout_comp_desc),
	.bDescriptorType =	USB_DT_SS_ENDPOINT_COMP,
	.bMaxBurst =		0,
	.bmAttributes =		0,
	.wBytesPerInterval =	0,
};

static struct usb_endpoint_descriptor fs_epin_desc = {
	.bLength =		USB_DT_ENDPOINT_SIZE,
	.bDescriptorType =	USB_DT_ENDPOINT,
	.bEndpointAddress =	USB_DIR_IN,
	.bmAttributes =		USB_ENDPOINT_XFER_BULK,
	.wMaxPacketSize =	cpu_to_le16(64),
	.bInterval =		0,
};

static struct usb_endpoint_descriptor hs_epin_desc = {
	.bLength =		USB_DT_ENDPOINT_SIZE,
	.bDescriptorType =	USB_DT_ENDPOINT,
	.bEndpointAddress =	USB_DIR_IN,
	.bmAttributes =		USB_ENDPOINT_XFER_BULK,
	.wMaxPacketSize =	cpu_to_le16(512),
	.bInterval =		0,
};

static struct usb_endpoint_descriptor ss_epin_desc = {
	.bLength =		USB_DT_ENDPOINT_SIZE,
	.bDescriptorType =	USB_DT_ENDPOINT,
	.bEndpointAddress =	USB_DIR_IN,
	.bmAttributes =		USB_ENDPOINT_XFER_BULK,
	.wMaxPacketSize =	cpu_to_le16(1024),
	.bInterval =		0,
};

static struct usb_ss_ep_comp_descriptor ss_epin_comp_desc = {
	.bLength =		sizeof(ss_epin_comp_desc),
	.bDescriptorType =	USB_DT_SS_ENDPOINT_COMP,
	.bMaxBurst =		0,
	.bmAttributes =		0,
	.wBytesPerInterval =	0,
};

static struct usb_descriptor_header *vendor_fs_function[] = {
	(struct usb_descriptor_header *)&vendor_intf0_desc,
	(struct usb_descriptor_header *)&vendor_intf1_desc,
	(struct usb_descriptor_header *)&fs_epout_desc,
	(struct usb_descriptor_header *)&fs_epin_desc,
	NULL,
};

static struct usb_descriptor_header *vendor_hs_function[] = {
	(struct usb_descriptor_header *)&vendor_intf0_desc,
	(struct usb_descriptor_header *)&vendor_intf1_desc,
	(struct usb_descriptor_header *)&hs_epout_desc,
	(struct usb_descriptor_header *)&hs_epin_desc,
	NULL,
};

static struct usb_descriptor_header *vendor_ss_function[] = {
	(struct usb_descriptor_header *)&vendor_intf0_desc,
	(struct usb_descriptor_header *)&vendor_intf1_desc,
	(struct usb_descriptor_header *)&ss_epout_desc,
	(struct usb_descriptor_header *)&ss_epout_comp_desc,
	(struct usb_descriptor_header *)&ss_epin_desc,
	(struct usb_descriptor_header *)&ss_epin_comp_desc,
	NULL,
};

/* ── Function state ────────────────────────────────────────────── */

struct f_vendor {
	struct g_audio g_audio;
	struct usb_ep *in_ep;
	int intf;
	unsigned char alt;
	bool in_enabled;
	unsigned int raw_rate;
	unsigned int format;
	unsigned int channels;

	/* MS OS 1.0 descriptors: WINUSB compatible ID + DeviceInterfaceGUID */
	char ext_compat_id[16];
	char guid_name[32];
	char guid_data[64];
	struct usb_os_desc os_desc;
	struct usb_os_desc_ext_prop os_desc_prop;
	struct usb_os_desc_table os_desc_table;
};

static void vendor_init_os_desc(struct f_vendor *v)
{
	memcpy(v->ext_compat_id, "WINUSB", 6);
	strscpy(v->guid_name, "DeviceInterfaceGUID", sizeof(v->guid_name));
	strscpy(v->guid_data, VENDOR_WINUSB_GUID, sizeof(v->guid_data));

	INIT_LIST_HEAD(&v->os_desc.ext_prop);
	v->os_desc.ext_compat_id = v->ext_compat_id;
	v->os_desc.ext_prop_len = 0;
	v->os_desc.ext_prop_count = 0;

	memset(&v->os_desc_prop, 0, sizeof(v->os_desc_prop));
	v->os_desc_prop.type = USB_EXT_PROP_UNICODE;
	v->os_desc_prop.name = v->guid_name;
	v->os_desc_prop.name_len = 2 * strlen(v->guid_name) + 2;
	v->os_desc_prop.data = v->guid_data;
	v->os_desc_prop.data_len = 2 * strlen(v->guid_data) + 2;
	INIT_LIST_HEAD(&v->os_desc_prop.entry);
	list_add_tail(&v->os_desc_prop.entry, &v->os_desc.ext_prop);
	v->os_desc.ext_prop_count = 1;
	v->os_desc.ext_prop_len = 14 + v->os_desc_prop.name_len +
				  v->os_desc_prop.data_len;
}

static inline struct f_vendor *func_to_vendor(struct usb_function *f)
{
	struct g_audio *agdev = container_of(f, struct g_audio, func);

	return container_of(agdev, struct f_vendor, g_audio);
}

/* ── Control requests ──────────────────────────────────────────── */

#define VENDOR_STATUS_MAGIC	0x50555245 /* 'PURE' */

struct vendor_status {
	__le32 magic;
	__le16 version;
	__le16 state;
	__le32 sample_rate;
	__le32 format;
	__le32 frames_consumed;
	__le32 underruns;
	__le32 overruns;
	__le32 reserved;
} __packed;

static int vendor_setup(struct usb_function *f, const struct usb_ctrlrequest *ctrl)
{
	struct f_vendor *v = func_to_vendor(f);
	struct usb_composite_dev *cdev = f->config->cdev;
	struct usb_request *req = cdev->req;
	u16 w_value = le16_to_cpu(ctrl->wValue);
	u16 w_index = le16_to_cpu(ctrl->wIndex);
	u16 w_length = le16_to_cpu(ctrl->wLength);
	int value = -EOPNOTSUPP;

	if ((ctrl->bRequestType & USB_TYPE_MASK) != USB_TYPE_VENDOR)
		return -EOPNOTSUPP;
	if ((ctrl->bRequestType & USB_RECIP_MASK) != USB_RECIP_INTERFACE)
		return -EOPNOTSUPP;
	if (w_index != v->intf)
		return -EOPNOTSUPP;

	switch (ctrl->bRequest) {
	case VENDOR_REQ_SET_FORMAT:
		if ((ctrl->bRequestType & USB_DIR_IN) || w_length != 0)
			return -EINVAL;
		{
			u8 fmt = (w_value >> 8) & 0xff;
			u8 idx = w_value & 0xff;
			unsigned int raw_rate, alsa_rate;

			if (fmt == VENDOR_FMT_PCM) {
				if (idx >= VENDOR_RATE_COUNT(vendor_pcm_rates))
					return -EINVAL;
				raw_rate = vendor_pcm_rates[idx];
				alsa_rate = raw_rate;
			} else if (fmt == VENDOR_FMT_DSD) {
				if (idx >= VENDOR_RATE_COUNT(vendor_dsd_rates))
					return -EINVAL;
				raw_rate = vendor_dsd_rates[idx];
				alsa_rate = raw_rate / 32;
			} else {
				return -EINVAL;
			}

			v->raw_rate = raw_rate;
			v->format = fmt;
			v->channels = 2;
			u_audio_set_raw_format(&v->g_audio, raw_rate,
					       alsa_rate, 4, v->channels);
			dev_info(&cdev->gadget->dev,
				 "vendor: format %u rate %u (ALSA LRCK %u)\n",
				 fmt, raw_rate, alsa_rate);
			value = 0;
		}
		break;

	case VENDOR_REQ_START:
	case VENDOR_REQ_STOP:
		if (w_length != 0)
			return -EINVAL;
		/* Stream is controlled by SET_INTERFACE (alt 0/1); ack only. */
		value = 0;
		break;

	case VENDOR_REQ_GET_STATUS:
		if (!(ctrl->bRequestType & USB_DIR_IN) || w_length < sizeof(struct vendor_status))
			return -EINVAL;
		{
			struct vendor_status st;

			memset(&st, 0, sizeof(st));
			st.magic = cpu_to_le32(VENDOR_STATUS_MAGIC);
			st.version = cpu_to_le16(1);
			st.state = cpu_to_le16(v->alt ? 1 : 0);
			st.sample_rate = cpu_to_le32(v->raw_rate);
			st.format = cpu_to_le32(v->format);
			memcpy(req->buf, &st, sizeof(st));
			req->zero = 0;
			req->length = sizeof(st);
			value = usb_ep_queue(cdev->gadget->ep0, req, GFP_ATOMIC);
			if (value < 0)
				dev_err(&cdev->gadget->dev,
					"vendor: status response failed: %d\n", value);
			return value;
		}

	default:
		return -EOPNOTSUPP;
	}

	/* Complete the status stage for no-data requests. */
	if (value >= 0) {
		req->zero = 0;
		req->length = value;
		value = usb_ep_queue(cdev->gadget->ep0, req, GFP_ATOMIC);
		if (value < 0)
			dev_err(&cdev->gadget->dev,
				"vendor: ep0 queue failed: %d\n", value);
	}
	return value;
}

/* ── Function callbacks ────────────────────────────────────────── */

static int vendor_set_alt(struct usb_function *f, unsigned int intf, unsigned int alt)
{
	struct f_vendor *v = func_to_vendor(f);
	struct g_audio *agdev = &v->g_audio;
	struct usb_gadget *gadget = f->config->cdev->gadget;
	int ret;

	if (intf != v->intf)
		return -EINVAL;
	if (alt > 1)
		return -EINVAL;
	if (v->alt == alt)
		return 0;

	if (alt == 1) {
		ret = config_ep_by_speed(gadget, f, agdev->in_ep);
		if (ret)
			return ret;
		ret = usb_ep_enable(agdev->in_ep);
		if (ret)
			return ret;
		v->in_enabled = true;

		ret = u_audio_start_capture(agdev);
		if (ret) {
			usb_ep_disable(agdev->in_ep);
			v->in_enabled = false;
			return ret;
		}
		dev_info(&gadget->dev, "vendor: stream ON\n");
	} else {
		u_audio_stop_capture(agdev);
		if (v->in_enabled) {
			usb_ep_disable(agdev->in_ep);
			v->in_enabled = false;
		}
		dev_info(&gadget->dev, "vendor: stream OFF\n");
	}

	v->alt = alt;
	return 0;
}

static int vendor_get_alt(struct usb_function *f, unsigned int intf)
{
	struct f_vendor *v = func_to_vendor(f);

	if (intf != v->intf)
		return -EINVAL;
	return v->alt;
}

static void vendor_disable(struct usb_function *f)
{
	struct f_vendor *v = func_to_vendor(f);
	struct g_audio *agdev = &v->g_audio;

	u_audio_stop_capture(agdev);
	if (v->in_enabled) {
		usb_ep_disable(agdev->in_ep);
		v->in_enabled = false;
	}
	v->alt = 0;
}

static void vendor_unbind(struct usb_configuration *c, struct usb_function *f)
{
	struct f_vendor *v = func_to_vendor(f);

	g_audio_cleanup(&v->g_audio);
	usb_free_all_descriptors(f);
	v->g_audio.gadget = NULL;
	f->os_desc_table = NULL;
	f->os_desc_n = 0;
}

static int vendor_bind(struct usb_configuration *c, struct usb_function *f)
{
	struct g_audio *agdev = func_to_g_audio(f);
	struct f_vendor *v = func_to_vendor(f);
	struct usb_composite_dev *cdev = c->cdev;
	struct usb_gadget *gadget = cdev->gadget;
	struct device *dev = &gadget->dev;
	int intf;
	int ret;

	intf = usb_interface_id(c, f);
	if (intf < 0)
		return intf;
	v->intf = intf;
	vendor_intf0_desc.bInterfaceNumber = intf;
	vendor_intf1_desc.bInterfaceNumber = intf;

	agdev->out_ep = usb_ep_autoconfig(gadget, &fs_epout_desc);
	if (!agdev->out_ep) {
		dev_err(dev, "vendor: no bulk OUT endpoint\n");
		return -ENODEV;
	}
	v->in_ep = usb_ep_autoconfig(gadget, &fs_epin_desc);
	if (!v->in_ep) {
		dev_err(dev, "vendor: no bulk IN endpoint\n");
		return -ENODEV;
	}
	agdev->in_ep = v->in_ep;

	hs_epout_desc.bEndpointAddress = fs_epout_desc.bEndpointAddress;
	ss_epout_desc.bEndpointAddress = fs_epout_desc.bEndpointAddress;
	hs_epin_desc.bEndpointAddress = fs_epin_desc.bEndpointAddress;
	ss_epin_desc.bEndpointAddress = fs_epin_desc.bEndpointAddress;

	ret = usb_assign_descriptors(f, vendor_fs_function, vendor_hs_function,
				     vendor_ss_function, NULL);
	if (ret)
		return ret;

	agdev->gadget = gadget;
	v->alt = 0;
	v->raw_rate = 48000;
	v->format = VENDOR_FMT_PCM;
	v->channels = 2;

	memset(&agdev->params, 0, sizeof(agdev->params));
	agdev->params.p_chmask = 0;
	agdev->params.c_chmask = 3;
	agdev->params.c_ssize = 4;
	agdev->params.c_srates[0] = 44100;
	agdev->params.c_srates[1] = 48000;
	agdev->params.c_srates[2] = 88200;
	agdev->params.c_srates[3] = 96000;
	agdev->params.c_srates[4] = 176400;
	agdev->params.c_srates[5] = 192000;
	agdev->params.c_srates[6] = 352800;
	agdev->params.c_srates[7] = 384000;
	agdev->params.c_srates[8] = 705600;
	agdev->params.c_srates[9] = 768000;
	agdev->params.req_number = 16;
	agdev->out_req_len = 4096;
	agdev->out_ep_maxpsize = 4096;
	agdev->in_ep_maxpsize = 64;

	ret = g_audio_setup(agdev, "PureCore Raw PCM", "PureCoreRaw_Gadget");
	if (ret) {
		usb_free_all_descriptors(f);
		agdev->gadget = NULL;
		return ret;
	}
	if (cdev->use_os_string) {
		f->os_desc_table = &v->os_desc_table;
		f->os_desc_n = 1;
		v->os_desc_table.if_id = intf;
		v->os_desc_table.os_desc = &v->os_desc;
	}
	dev_info(dev, "vendor: raw audio function ready (intf %d)\n", intf);
	return 0;
}

static void vendor_free_func(struct usb_function *f)
{
	kfree(func_to_vendor(f));
}

/* ── ConfigFS registration ─────────────────────────────────────── */

static const struct config_item_type vendor_func_type = {
	.ct_owner = THIS_MODULE,
};

static void vendor_free_instance(struct usb_function_instance *fi)
{
	kfree(fi);
}

static struct usb_function_instance *vendor_alloc_inst(void)
{
	struct usb_function_instance *fi;

	fi = kzalloc(sizeof(*fi), GFP_KERNEL);
	if (!fi)
		return ERR_PTR(-ENOMEM);

	fi->free_func_inst = vendor_free_instance;
	config_group_init_type_name(&fi->group, "", &vendor_func_type);
	return fi;
}

static struct usb_function *vendor_alloc(struct usb_function_instance *fi)
{
	struct f_vendor *v;
	struct g_audio *agdev;

	v = kzalloc(sizeof(*v), GFP_KERNEL);
	if (!v)
		return ERR_PTR(-ENOMEM);

	agdev = &v->g_audio;
	agdev->func.name = "vendor";
	agdev->func.bind = vendor_bind;
	agdev->func.unbind = vendor_unbind;
	agdev->func.set_alt = vendor_set_alt;
	agdev->func.get_alt = vendor_get_alt;
	agdev->func.disable = vendor_disable;
	agdev->func.setup = vendor_setup;
	agdev->func.free_func = vendor_free_func;
	v->raw_rate = 48000;
	v->format = VENDOR_FMT_PCM;
	v->channels = 2;
	vendor_init_os_desc(v);

	return &agdev->func;
}

DECLARE_USB_FUNCTION_INIT(vendor, vendor_alloc_inst, vendor_alloc);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("PureCore");
MODULE_DESCRIPTION("PureCore vendor raw audio USB function");
