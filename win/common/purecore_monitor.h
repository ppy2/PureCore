/* SPDX-License-Identifier: MIT */
/*
 * PureCore ASIO telemetry shared memory ABI.
 *
 * PureCoreASIO.dll publishes a lock-free snapshot every time it polls the
 * vendor status endpoint. PureCoreCPL.exe maps the same named mapping and
 * reads it without opening WinUSB (the ASIO host owns the USB interface).
 */
#ifndef PURECORE_MONITOR_H
#define PURECORE_MONITOR_H

#include <stdint.h>

#define PURECORE_MONITOR_MAP_NAME L"Local\\PureCoreASIO.Telemetry.v1"
#define PURECORE_MONITOR_MAGIC 0x50434D4Fu /* 'PCMO' */
#define PURECORE_MONITOR_VERSION 1u

#pragma pack(push, 1)
typedef struct _PURECORE_MONITOR_SNAPSHOT {
    volatile uint32_t seq;        /* seqlock: odd while writing */
    uint32_t magic;
    uint32_t version;
    uint32_t size;
    uint64_t updated_tick_ms;     /* GetTickCount64() in driver process */
    uint32_t pid;
    uint32_t driver_version;
    uint32_t state;               /* 0 stopped, 1 running */
    uint32_t format;              /* 0 PCM, 1 DSD */
    uint32_t asio_rate;           /* ASIO sample rate: Hz or DSD bit/s */
    uint32_t device_rate;         /* wire rate in LRCK frames/s */
    uint32_t buffer_frames;       /* current ASIO buffer size */
    uint32_t min_buffer;
    uint32_t max_buffer;
    uint32_t buffer_granularity;
    uint32_t channels;
    uint32_t queued_frames;       /* gadget capture ring fill / transport queue */
    uint32_t target_fill_frames;
    uint32_t device_underruns;
    uint32_t device_overruns;
    uint32_t queue_overruns;      /* dropped ASIO blocks */
    uint32_t usb_errors;
    uint64_t frames_played;
    uint64_t frames_submitted;
    uint64_t blocks_sent;
    char last_error[160];
    char driver_name[32];
    uint8_t reserved[64];
} PURECORE_MONITOR_SNAPSHOT;
#pragma pack(pop)

#endif /* PURECORE_MONITOR_H */
