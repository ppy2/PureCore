/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * PureCore Linux raw bulk transport (Function B vendor interface).
 *
 * Shared by the ALSA plugin and the standalone test tools.  Wire protocol
 * matches win/asio/win_device.cpp and docs/PROTOCOL.md.
 */
#ifndef PURECORE_RAW_H
#define PURECORE_RAW_H

#include <stddef.h>
#include <stdint.h>

#define PC_VID 0x1209
#define PC_PID 0x2468

#define PC_REQ_SET_FORMAT   0x10
#define PC_REQ_START        0x11
#define PC_REQ_STOP         0x12
#define PC_REQ_GET_STATUS   0x13
#define PC_REQ_SET_CHANNELS 0x14

#define PC_FMT_PCM 0
#define PC_FMT_DSD 1

#define PC_ALT_IDLE     0
#define PC_ALT_STREAM   1

#define PC_MAX_CHANNELS 8
#define PC_BYTES_PER_SAMPLE 4
#define PC_MAX_PACKET 4096

#define PC_PCM_RATE_COUNT 10
#define PC_DSD_RATE_COUNT 8

extern const uint32_t pc_pcm_rates[PC_PCM_RATE_COUNT];
extern const uint32_t pc_dsd_rates[PC_DSD_RATE_COUNT];

struct pc_vendor_status {
    uint32_t magic;
    uint16_t version;
    uint16_t state; /* bit0 alt1 streaming, bit1 capture ALSA running */
    uint32_t sample_rate;
    uint32_t format;
    uint32_t frames_consumed;
    uint32_t underruns;
    uint32_t overruns;
    uint32_t queued_frames;
};

typedef struct pc_transport pc_transport_t;

/* Opens the device (or the mock backend when PURECORE_RAW_TRANSPORT=mock). */
int pc_transport_open(pc_transport_t **out, char *err, size_t errlen);
void pc_transport_close(pc_transport_t *t);
const char *pc_transport_name(const pc_transport_t *t);

/* Configures the next stream in alt 0: channels, format/rate index. */
int pc_transport_configure(pc_transport_t *t, unsigned int format,
                           unsigned int rate_index, unsigned int channels,
                           char *err, size_t errlen);

/* Selects alt 1 (streaming) / alt 0 (idle). */
int pc_transport_stream_start(pc_transport_t *t, char *err, size_t errlen);
void pc_transport_stream_stop(pc_transport_t *t);

/* Synchronous bulk OUT. Returns 0 on short transfer. */
int pc_transport_bulk_write(pc_transport_t *t, const void *data, size_t len,
                            unsigned int timeout_ms, size_t *written,
                            char *err, size_t errlen);

/* Vendor GET_STATUS (32 bytes, version 2). */
int pc_transport_get_status(pc_transport_t *t, struct pc_vendor_status *st,
                            char *err, size_t errlen);

#endif /* PURECORE_RAW_H */
