# Third-party licenses and redistribution notices

PureCore original code and documentation are licensed under the MIT License
(see `LICENSE`), except files/directories that carry their own license notice.
The following third-party components are **not** MIT and retain their licenses.

## Linux kernel patches and kernel-derived files

- `ext_tree/patches/linux_rv1106*.patch`, `ext_tree/patches/uboot.patch`
- `linux/patch/0001-ALSA-usb-audio-add-PureCore-1209-2468-QUIRK_FLAG_DSD_RAW.patch`
- `sound/soc/rockchip/rockchip_i2s_tdm.c` — the customized I2S/TDM controller
  driver produced by `ext_tree/patches/linux_rv1106.patch` (and the follow-up
  feedback/MCLK patches). It is a derivative of the Rockchip
  GPL-2.0-only driver; the original Rockchip copyright and authors are
  preserved and the file keeps `SPDX-License-Identifier: GPL-2.0-only`.
- `drivers/usb/gadget/function/f_vendor.c` (SPDX: `GPL-2.0+`)
- License: **GPL-2.0** (the Linux kernel and the Rockchip-derived
  `rockchip_i2s_tdm.c` driver are GPL-2.0-only; `linux/patch/...quirks...`
  and `f_vendor.c` are GPL-2.0-or-later). Full text:
  `LICENSES/GPL-2.0.txt`.
- Distribution of firmware binaries containing the kernel requires the
  corresponding kernel source, these patches, the kernel configuration, and
  the GPL notices/source offer.

## Buildroot and firmware components

- `buildroot/` is Buildroot, distributed under **GPL-2.0-or-later** with the
  exceptions stated in `buildroot/COPYING` (some files have other licenses).
  It is not covered by the root MIT license.
- Firmware images built with Buildroot contain third-party packages under
  their own licenses, including Linux (GPL-2.0-only), U-Boot
  (GPL-2.0-or-later), BusyBox (GPL-2.0-only), ALSA libraries (LGPL-2.1-or-later),
  Dropbear (MIT-style), and others. See each package's source/COPYING and
  Buildroot's `legal-info` output.
- Full text of LGPL-2.1: `LICENSES/LGPL-2.1-or-later.txt`.
- When publishing a firmware archive, include the third-party license notices
  and provide the corresponding source code (or a valid written offer) for
  the GPL/LGPL components.

## Windows ASIO driver and Steinberg ASIO SDK

- `win/asio/` (PureCore glue code, excluding `win/asio/sdk/`) is licensed
  under **GPL-3.0-or-later**. Full text: `LICENSES/GPL-3.0-or-later.txt`.
- `linux/alsa-plugin/` (PureCore ALSA raw bulk PCM plugin, a userspace port
  of the ASIO transport) is licensed under **GPL-3.0-or-later**. It links
  against system `alsa-lib` (LGPL-2.1-or-later) and `libusb-1.0`
  (LGPL-2.1-or-later).
- `win/asio/sdk/` contains the Steinberg ASIO SDK. Its own
  `win/asio/sdk/LICENSE.txt` offers a dual choice: the proprietary Steinberg
  ASIO License or **GPLv3**. This project uses the **GPLv3 option**; the
  original SDK files and their copyright notices are kept unchanged.
- The prebuilt `win/build/PureCoreASIO*.dll` and the installer contain
  GPLv3-covered code. When distributing them, include `LICENSES/GPL-3.0-or-later.txt`,
  this notice, and the corresponding source code (or a written offer).
  The tray/control-panel icon uses the Steinberg ASIO-compatible logo artwork
  under the Steinberg ASIO Usage Guidelines.
- **"ASIO is a trademark and software of Steinberg Media Technologies GmbH."**
  Follow Steinberg's ASIO Usage Guidelines for the ASIO name and logo.

## PureCore MIT components

Original PureCore code (for example `ext_tree/package/uac2_router/`,
`ext_tree/package/buffer_daemon/`, project scripts and documentation, and
`win/common/purecore_abi.h`) is MIT-licensed unless a file says otherwise.
