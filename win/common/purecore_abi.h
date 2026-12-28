/* SPDX-License-Identifier: MIT */
/*
 * PureCore WinUSB ASIO - shared user-mode ABI.
 *
 * The RV1106 composite gadget exposes:
 *   MI_00 - UAC2 audio function (Windows usbaudio2.sys, WASAPI)
 *   MI_02 - vendor raw function (WinUSB, PureCoreASIO.dll)
 *
 * Vendor interface B (class 0xFF) has two alternate settings:
 *   alt 0 - idle
 *   alt 1 - streaming: bulk OUT (audio) + bulk IN (status)
 *
 * Wire audio is interleaved 32-bit frames:
 *   PCM: signed 32-bit little-endian samples; 2/4/6/8 channels (channel count
 *        selected by SET_CHANNELS, default 2), wire rate = sample rate.
 *        Multichannel PCM is limited to 384 kHz on 4 parallel I2S data lanes.
 *   DSD: stereo only, four MSB-first DSD bytes per 32-bit word per channel,
 *        wire rate = bitrate / 32 (one 8-byte L/R frame per LRCK).
 */

#ifndef PURECORE_ABI_H
#define PURECORE_ABI_H

#include <windows.h>

#define PURECORE_ABI_VERSION 1

#define PURECORE_VID 0x1209
#define PURECORE_PID 0x2468

#define PURECORE_MAX_PCM_RATES 16
#define PURECORE_MAX_DSD_RATES 8
#define PURECORE_MAX_CHANNELS 8
#define PURECORE_CHANNELS PURECORE_MAX_CHANNELS
#define PURECORE_BYTES_PER_SAMPLE 4
#define PURECORE_BYTES_PER_FRAME (PURECORE_MAX_CHANNELS * PURECORE_BYTES_PER_SAMPLE)
#define PURECORE_MULTICH_MAX_RATE 384000

/* DeviceInterfaceGUID advertised by the gadget via MS OS 1.0 descriptors. */
#define PURECORE_WINUSB_GUID_STR L"{4C1E9A72-6B3D-4F58-A2E7-9D0C5B8F1A36}"
static const GUID PURECORE_WINUSB_GUID = {
    0x4c1e9a72, 0x6b3d, 0x4f58, {0xa2, 0xe7, 0x9d, 0x0c, 0x5b, 0x8f, 0x1a, 0x36}};

/* Vendor control requests (no data stage for SET_FORMAT). */
#define PURECORE_REQ_SET_FORMAT   0x10
#define PURECORE_REQ_START        0x11
#define PURECORE_REQ_STOP         0x12
#define PURECORE_REQ_GET_STATUS   0x13
#define PURECORE_REQ_SET_CHANNELS 0x14 /* wValue = 2/4/6/8; no data */

#define PURECORE_FMT_PCM          0
#define PURECORE_FMT_DSD          1

#define PURECORE_VENDOR_ALT_STREAM 1

/* PURECORE_STATUS.state */
#define PURECORE_STATE_STOPPED 0
#define PURECORE_STATE_RUNNING 1
/* PURECORE_STATUS.active_mode */
#define PURECORE_MODE_NONE 0
#define PURECORE_MODE_KS 1
#define PURECORE_MODE_ASIO 2

typedef struct _PURECORE_CAPS {
    ULONG abi_version;
    ULONG flags; /* bit 0: native DSD supported */
    ULONG channels;
    ULONG bytes_per_frame;
    ULONG num_pcm_rates;
    ULONG pcm_rates[PURECORE_MAX_PCM_RATES];
    ULONG num_dsd_rates;
    ULONG dsd_rates[PURECORE_MAX_DSD_RATES]; /* DSD bit rates */
    ULONG max_write_bytes;
} PURECORE_CAPS, *PPURECORE_CAPS;

#define PURECORE_CAP_DSD 0x00000001UL
#define PURECORE_CAP_MULTICHANNEL 0x00000002UL

typedef struct _PURECORE_OPEN {
    ULONG abi_version;
    ULONG sample_rate; /* ASIO rate: PCM Hz or DSD bit rate */
    ULONG dsd;         /* 0 = PCM, 1 = native DSD */
    ULONG channels;    /* PCM: 2/4/6/8 (0 = legacy stereo); DSD: 2 */
} PURECORE_OPEN, *PPURECORE_OPEN;

typedef struct _PURECORE_WRITE_RESULT {
    ULONG accepted_bytes;
    ULONG queued_frames;
} PURECORE_WRITE_RESULT, *PPURECORE_WRITE_RESULT;

typedef struct _PURECORE_STATUS {
    ULONG abi_version;
    ULONG state;
    ULONG active_mode;
    ULONG device_rate; /* wire rate in frames per second */
    ULONG dsd;
    ULONG underruns;
    ULONG overruns;
    ULONG usb_errors;
    ULONG queued_blocks;
    ULONG queued_frames;
    ULONG64 frames_played;
    ULONG64 frames_submitted;
    ULONG64 driver_version;
} PURECORE_STATUS, *PPURECORE_STATUS;

typedef struct _PURECORE_WAIT {
    ULONG abi_version;
    ULONG timeout_ms;
    ULONG64 target_frame;
} PURECORE_WAIT, *PPURECORE_WAIT;

#endif /* PURECORE_ABI_H */
