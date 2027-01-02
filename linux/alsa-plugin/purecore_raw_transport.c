/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * PureCore Linux raw bulk transport (Function B vendor interface).
 *
 * Protocol mirrors win/asio/win_device.cpp and docs/PROTOCOL.md.
 * A small mock backend (PURECORE_RAW_TRANSPORT=mock) exists solely for
 * host-side plugin testing without hardware.
 */
#define _GNU_SOURCE
#include "purecore_raw.h"

#include <errno.h>
#include <libusb-1.0/libusb.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

const uint32_t pc_pcm_rates[PC_PCM_RATE_COUNT] = {
    44100, 48000, 88200, 96000, 176400,
    192000, 352800, 384000, 705600, 768000
};
const uint32_t pc_dsd_rates[PC_DSD_RATE_COUNT] = {
    2822400, 5644800, 11289600, 22579200,
    3072000, 6144000, 12288000, 24576000
};

static void set_err(char *err, size_t errlen, const char *fmt, ...)
{
    if (!err || !errlen)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    err[errlen - 1] = 0;
    va_end(ap);
}

static double now_seconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

enum backend { BACKEND_USB, BACKEND_MOCK };

struct pc_transport {
    enum backend backend;
    const char *name;
    char err[256];

    /* libusb state */
    libusb_context *ctx;
    libusb_device_handle *dev;
    unsigned int interface_number;
    unsigned char ep_out;
    bool claimed;
    bool streaming;

    /* stream configuration */
    unsigned int format;
    unsigned int rate_index;
    unsigned int channels;
    unsigned int wire_rate;

    /* mock backend state */
    double mock_start;
    double mock_sent_frames;
    double mock_active_at;
    bool mock_streaming;
    unsigned int mock_channels;
    unsigned int mock_wire_rate;
    FILE *mock_dump;
};

static int find_vendor_interface(libusb_device *d, unsigned int *ifnum,
                                 unsigned char *ep_out)
{
    struct libusb_config_descriptor *cfg = NULL;
    int r = libusb_get_active_config_descriptor(d, &cfg);
    if (r != 0 || !cfg) {
        if (cfg)
            libusb_free_config_descriptor(cfg);
        return -1;
    }

    int rc = -1;
    for (int i = 0; i < cfg->bNumInterfaces && rc < 0; ++i) {
        const struct libusb_interface *intf = &cfg->interface[i];
        for (int a = 0; a < intf->num_altsetting; ++a) {
            const struct libusb_interface_descriptor *id = &intf->altsetting[a];
            if (id->bInterfaceClass != 0xff)
                continue;
            if (id->bAlternateSetting != PC_ALT_STREAM)
                continue;
            for (int e = 0; e < id->bNumEndpoints; ++e) {
                const struct libusb_endpoint_descriptor *ep = &id->endpoint[e];
                if ((ep->bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) !=
                    LIBUSB_TRANSFER_TYPE_BULK)
                    continue;
                if (ep->bEndpointAddress & LIBUSB_ENDPOINT_IN)
                    continue;
                *ifnum = id->bInterfaceNumber;
                *ep_out = ep->bEndpointAddress;
                rc = 0;
                break;
            }
            if (rc == 0)
                break;
        }
    }
    libusb_free_config_descriptor(cfg);
    return rc;
}

static int usb_open(struct pc_transport *t)
{
    int init = libusb_init(&t->ctx);
    if (init != 0) {
        set_err(t->err, sizeof(t->err), "libusb_init: %s",
                libusb_error_name(init));
        return -ENODEV;
    }

    libusb_device **list = NULL;
    ssize_t n = libusb_get_device_list(t->ctx, &list);
    if (n < 0) {
        set_err(t->err, sizeof(t->err), "libusb_get_device_list: %s",
                libusb_error_name((int)n));
        return -ENODEV;
    }

    int last_err = -ENOENT;
    int rc = -ENOENT;
    for (ssize_t i = 0; i < n; ++i) {
        struct libusb_device_descriptor desc;
        if (libusb_get_device_descriptor(list[i], &desc) != 0)
            continue;
        if (desc.idVendor != PC_VID || desc.idProduct != PC_PID)
            continue;

        unsigned int ifnum = 0;
        unsigned char ep = 0;
        if (find_vendor_interface(list[i], &ifnum, &ep) != 0)
            continue;

        libusb_device_handle *h = NULL;
        int r = libusb_open(list[i], &h);
        if (r != 0) {
            set_err(t->err, sizeof(t->err),
                    "usb %04x:%04x interface %u: libusb_open: %s",
                    PC_VID, PC_PID, ifnum, libusb_error_name(r));
            last_err = r < 0 ? r : -EIO;
            continue;
        }

        libusb_set_auto_detach_kernel_driver(h, 1);
        r = libusb_claim_interface(h, (int)ifnum);
        if (r != 0) {
            set_err(t->err, sizeof(t->err),
                    "usb %04x:%04x interface %u: libusb_claim_interface: %s",
                    PC_VID, PC_PID, ifnum, libusb_error_name(r));
            libusb_close(h);
            last_err = r < 0 ? r : -EBUSY;
            continue;
        }
        libusb_set_interface_alt_setting(h, (int)ifnum, PC_ALT_IDLE);
        t->dev = h;
        t->interface_number = ifnum;
        t->ep_out = ep;
        t->claimed = true;
        rc = 0;
        break;
    }
    libusb_free_device_list(list, 1);

    if (rc == 0)
        return 0;
    if (last_err == -ENOENT) {
        set_err(t->err, sizeof(t->err),
                "PureCore %04x:%04x vendor bulk interface not found",
                PC_VID, PC_PID);
    } else if (t->err[0] == 0) {
        set_err(t->err, sizeof(t->err), "usb open failed (%d)", last_err);
    }
    return last_err;
}

static int mock_open(struct pc_transport *t)
{
    t->backend = BACKEND_MOCK;
    t->name = "mock";
    t->interface_number = 2;
    t->ep_out = 0x01;
    t->claimed = true;
    const char *dump = getenv("PURECORE_RAW_MOCK_DUMP");
    if (dump && dump[0]) {
        t->mock_dump = fopen(dump, "wb");
        if (!t->mock_dump) {
            set_err(t->err, sizeof(t->err), "cannot open mock dump %s: %s",
                    dump, strerror(errno));
            return -errno;
        }
    }
    return 0;
}

int pc_transport_open(pc_transport_t **out, char *err, size_t errlen)
{
    if (!out)
        return -EINVAL;
    *out = NULL;
    struct pc_transport *t = calloc(1, sizeof(*t));
    if (!t) {
        set_err(err, errlen, "out of memory");
        return -ENOMEM;
    }
    t->backend = BACKEND_USB;
    t->name = "usb";

    const char *env = getenv("PURECORE_RAW_TRANSPORT");
    if (env && strcmp(env, "mock") == 0) {
        int mr = mock_open(t);
        if (mr != 0) {
            if (err)
                set_err(err, errlen, "%s", t->err);
            free(t);
            return mr;
        }
        *out = t;
        return 0;
    }

    int rc = usb_open(t);
    if (rc != 0) {
        if (err)
            set_err(err, errlen, "%s", t->err[0] ? t->err : "usb open failed");
        if (t->ctx) {
            libusb_exit(t->ctx);
            t->ctx = NULL;
        }
        free(t);
        return rc;
    }
    *out = t;
    return 0;
}

void pc_transport_close(pc_transport_t *t)
{
    if (!t)
        return;
    if (t->backend == BACKEND_MOCK && t->mock_dump) {
        fclose(t->mock_dump);
        t->mock_dump = NULL;
    }
    if (t->backend == BACKEND_USB) {
        if (t->claimed && t->dev) {
            if (t->streaming)
                libusb_set_interface_alt_setting(t->dev,
                                                 (int)t->interface_number,
                                                 PC_ALT_IDLE);
            libusb_release_interface(t->dev, (int)t->interface_number);
        }
        if (t->dev)
            libusb_close(t->dev);
        if (t->ctx)
            libusb_exit(t->ctx);
    }
    free(t);
}

const char *pc_transport_name(const pc_transport_t *t)
{
    return t ? t->name : "?";
}

int pc_transport_configure(pc_transport_t *t, unsigned int format,
                           unsigned int rate_index, unsigned int channels,
                           char *err, size_t errlen)
{
    if (!t)
        return -EINVAL;

    if (format == PC_FMT_DSD) {
        if (rate_index >= PC_DSD_RATE_COUNT) {
            set_err(err, errlen, "invalid DSD rate index %u", rate_index);
            return -EINVAL;
        }
        if (channels != 2) {
            set_err(err, errlen, "DSD supports stereo only");
            return -EINVAL;
        }
        t->wire_rate = pc_dsd_rates[rate_index] / 32;
    } else if (format == PC_FMT_PCM) {
        if (rate_index >= PC_PCM_RATE_COUNT) {
            set_err(err, errlen, "invalid PCM rate index %u", rate_index);
            return -EINVAL;
        }
        if (channels != 2 && channels != 4 && channels != 6 && channels != 8) {
            set_err(err, errlen, "unsupported PCM channel count %u", channels);
            return -EINVAL;
        }
        if (channels > 2 && pc_pcm_rates[rate_index] > 384000) {
            set_err(err, errlen,
                    "%u-channel PCM is limited to 384000 Hz", channels);
            return -EINVAL;
        }
        t->wire_rate = pc_pcm_rates[rate_index];
    } else {
        set_err(err, errlen, "invalid format %u", format);
        return -EINVAL;
    }

    t->format = format;
    t->rate_index = rate_index;
    t->channels = channels;

    if (t->backend == BACKEND_MOCK) {
        t->mock_channels = channels;
        t->mock_wire_rate = t->wire_rate;
        return 0;
    }

    /* SET_CHANNELS is only needed for multichannel PCM; the device resets it
     * to stereo after SET_FORMAT and on alt 0. */
    if (format == PC_FMT_PCM && channels != 2) {
        int r = libusb_control_transfer(t->dev, 0x41, PC_REQ_SET_CHANNELS,
                                        (uint16_t)channels,
                                        (uint16_t)t->interface_number,
                                        NULL, 0, 1000);
        if (r < 0) {
            set_err(err, errlen, "SET_CHANNELS(%u) failed: %s",
                    channels, libusb_error_name(r));
            return r;
        }
    }

    uint16_t wValue = (uint16_t)(((uint16_t)format << 8) |
                                 (uint16_t)rate_index);
    int r = libusb_control_transfer(t->dev, 0x41, PC_REQ_SET_FORMAT, wValue,
                                    (uint16_t)t->interface_number,
                                    NULL, 0, 1000);
    if (r < 0) {
        set_err(err, errlen, "SET_FORMAT(fmt=%u idx=%u) failed: %s",
                format, rate_index, libusb_error_name(r));
        return r;
    }
    return 0;
}

int pc_transport_stream_start(pc_transport_t *t, char *err, size_t errlen)
{
    if (!t)
        return -EINVAL;
    if (t->backend == BACKEND_MOCK) {
        t->mock_start = now_seconds();
        t->mock_sent_frames = 0.0;
        t->mock_active_at = t->mock_start + 0.010;
        t->mock_streaming = true;
        t->streaming = true;
        return 0;
    }
    int r = libusb_set_interface_alt_setting(t->dev, (int)t->interface_number,
                                             PC_ALT_STREAM);
    if (r < 0) {
        set_err(err, errlen, "set vendor alt setting 1 failed: %s",
                libusb_error_name(r));
        return r;
    }
    t->streaming = true;
    return 0;
}

void pc_transport_stream_stop(pc_transport_t *t)
{
    if (!t || !t->streaming)
        return;
    if (t->backend == BACKEND_MOCK) {
        t->mock_streaming = false;
        t->streaming = false;
        return;
    }
    libusb_set_interface_alt_setting(t->dev, (int)t->interface_number,
                                     PC_ALT_IDLE);
    t->streaming = false;
}

int pc_transport_bulk_write(pc_transport_t *t, const void *data, size_t len,
                            unsigned int timeout_ms, size_t *written,
                            char *err, size_t errlen)
{
    if (written)
        *written = 0;
    if (!t || !t->streaming)
        return -EIO;

    if (t->backend == BACKEND_MOCK) {
        unsigned int frame_bytes = t->mock_channels * 4;
        if (!frame_bytes || (len % frame_bytes) != 0) {
            set_err(err, errlen, "mock: unaligned write (%zu, frame %u)",
                    len, frame_bytes);
            return -EINVAL;
        }
        double frames = (double)(len / frame_bytes);
        /* Natural backpressure: keep the simulated device queue under 50 ms. */
        double limit = (double)t->mock_wire_rate * 0.050;
        for (;;) {
            double now = now_seconds();
            double consumed = now > t->mock_start
                ? (now - t->mock_start) * (double)t->mock_wire_rate : 0.0;
            if (t->mock_sent_frames - consumed < limit)
                break;
            struct timespec ts = {0, 500000};
            nanosleep(&ts, NULL);
        }
        /* Small transfer cost, like one bulk request. */
        struct timespec ts = {0, 100000};
        nanosleep(&ts, NULL);
        if (t->mock_dump && len) {
            if (fwrite(data, 1, len, t->mock_dump) != len) {
                set_err(err, errlen, "mock dump write failed");
                return -EIO;
            }
        }
        t->mock_sent_frames += frames;
        if (written)
            *written = len;
        return 0;
    }

    int xfer = 0;
    int r = libusb_bulk_transfer(t->dev, t->ep_out, (unsigned char *)data,
                                 (int)len, &xfer, (int)timeout_ms);
    if (r != 0) {
        set_err(err, errlen, "bulk OUT failed: %s", libusb_error_name(r));
        if (r == LIBUSB_ERROR_TIMEOUT)
            return -ETIMEDOUT;
        return r;
    }
    if (written)
        *written = (size_t)xfer;
    return 0;
}

int pc_transport_get_status(pc_transport_t *t, struct pc_vendor_status *st,
                            char *err, size_t errlen)
{
    if (!t || !st)
        return -EINVAL;
    memset(st, 0, sizeof(*st));

    if (t->backend == BACKEND_MOCK) {
        double now = now_seconds();
        double consumed = 0.0;
        if (t->mock_streaming && now > t->mock_start)
            consumed = (now - t->mock_start) * (double)t->mock_wire_rate;
        if (consumed > t->mock_sent_frames)
            consumed = t->mock_sent_frames;
        st->magic = 0x50555245u;
        st->version = 2;
        st->state = t->mock_streaming && now >= t->mock_active_at ? 3 : 1;
        st->sample_rate = t->format == PC_FMT_DSD ? t->wire_rate * 32 : t->wire_rate;
        st->format = t->format;
        st->frames_consumed = (uint32_t)(uint64_t)consumed;
        st->queued_frames = (uint32_t)(uint64_t)(t->mock_sent_frames - consumed);
        return 0;
    }

    unsigned char buf[32];
    int r = libusb_control_transfer(t->dev, 0xC1, PC_REQ_GET_STATUS, 0,
                                    (uint16_t)t->interface_number,
                                    buf, sizeof(buf), 1000);
    if (r < (int)sizeof(buf)) {
        set_err(err, errlen, "GET_STATUS failed: %s", libusb_error_name(r));
        return r < 0 ? r : -EIO;
    }
    memcpy(st, buf, sizeof(*st));
    if (st->magic != 0x50555245u) {
        set_err(err, errlen, "GET_STATUS bad magic 0x%08x", st->magic);
        return -EPROTO;
    }
    return 0;
}
