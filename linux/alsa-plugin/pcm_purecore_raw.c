/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * PureCore Linux ALSA PCM plugin over the vendor raw bulk interface.
 *
 * Exposes pcm.purecore_raw (type purecore_raw) for direct bit-perfect PCM
 * output via Function B (bulk OUT + GET_STATUS v2 closed-loop pacing).
 *
 * This is the Linux counterpart of win/asio/PureCoreASIO.dll: it bypasses
 * snd-usb-audio/UAC2 isochronous transfers, so the gadget only services a
 * few hundred bulk completions per second instead of ~8000 microframe
 * interrupts. No kernel modification or VID/PID quirk is required.
 */
#define _GNU_SOURCE
#include "purecore_raw.h"

#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <alsa/pcm_ioplug.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifndef SND_PCM_IOPLUG_FLAG_BOUNDARY_WA
#error "alsa-lib >= 1.1.6 with SND_PCM_IOPLUG_FLAG_BOUNDARY_WA is required"
#endif

typedef struct {
    snd_pcm_ioplug_t io;

    pc_transport_t *transport;
    char transport_err[256];

    int wake_pipe[2];
    pthread_t thread;
    bool thread_started;
    atomic_int stop_requested;
    atomic_int running;
    atomic_int fatal_error;

    unsigned int rate;
    unsigned int channels;
    unsigned int rate_index;
    unsigned int frame_bytes;
    unsigned int wire_format; /* PC_FMT_PCM / PC_FMT_DSD */
    snd_pcm_format_t pcm_format;
    snd_pcm_uframes_t boundary;
    snd_pcm_uframes_t min_avail;
    double fill_ms;
    double target_fill_frames;

    pthread_mutex_t lock;
    uint64_t hw_abs;       /* frames considered played (ALSA hw_ptr) */
    uint64_t send_abs;     /* frames written into USB bulk */
    uint64_t appl_total;   /* unwrapped ALSA appl_ptr */
    uint64_t appl_epoch;
    snd_pcm_uframes_t last_appl_raw;
    bool appl_started;
    uint64_t underruns;
    uint64_t usb_errors;

    /* Owned by the pacing thread. */
    double clock_frames;
    double last_clock_time;
    double rate_est;
    int trim_ppm;
    double phase_rem;
    bool clock_started;
    double target_queued;
    bool fill_init;
    bool have_consumed;
    uint32_t last_consumed;
    double fill_avg;
    double last_status_time;
    uint32_t last_status_queued;
} purecore_pcm_t;

static int dsd_index_for_lrck(unsigned int lrck)
{
    for (int i = 0; i < PC_DSD_RATE_COUNT; ++i) {
        if (pc_dsd_rates[i] / 32 == lrck)
            return i;
    }
    return -1;
}

static double monotonic_seconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void wake_app(snd_pcm_ioplug_t *io)
{
    purecore_pcm_t *p = io->private_data;
    char b = 1;
    if (p->wake_pipe[1] >= 0) {
        ssize_t r = write(p->wake_pipe[1], &b, 1);
        (void)r;
    }
}

static void drain_wake_pipe(snd_pcm_ioplug_t *io)
{
    purecore_pcm_t *p = io->private_data;
    char buf[64];
    if (p->wake_pipe[0] >= 0) {
        while (read(p->wake_pipe[0], buf, sizeof(buf)) > 0)
            ;
    }
}

static void *pacing_thread(void *arg)
{
    snd_pcm_ioplug_t *io = arg;
    purecore_pcm_t *p = io->private_data;
    const bool is_playback = (io->stream == SND_PCM_STREAM_PLAYBACK);
    (void)is_playback;

    double last_loop = monotonic_seconds();
    p->clock_frames = 0.0;
    p->clock_started = false;
    p->last_clock_time = last_loop;
    p->rate_est = (double)p->rate;
    p->trim_ppm = 0;
    p->phase_rem = 0.0;
    p->fill_init = false;
    p->have_consumed = false;
    p->last_consumed = 0;
    p->fill_avg = 0.0;
    p->last_status_time = last_loop;
    p->last_status_queued = 0;

    unsigned char txbuf[PC_MAX_PACKET];
    snd_pcm_channel_area_t dst_areas[PC_MAX_CHANNELS];

    while (!atomic_load_explicit(&p->stop_requested, memory_order_relaxed)) {
        double now = monotonic_seconds();
        double dt = now - last_loop;
        if (dt < 0.0)
            dt = 0.0;
        last_loop = now;

        /* ---- Feedback: GET_STATUS v2 every 20 ms. ---- */
        if (now - p->last_status_time >= 0.020) {
            double st_dt = now - p->last_status_time;
            p->last_status_time = now;
            struct pc_vendor_status st;
            char e[128];
            if (pc_transport_get_status(p->transport, &st, e, sizeof(e)) == 0) {
                bool active = (st.state & 2) != 0;
                if (active) {
                    double fill = (double)st.queued_frames;
                    p->last_status_queued = st.queued_frames;
                    if (!p->fill_init) {
                        p->fill_avg = fill;
                        p->fill_init = true;
                    } else {
                        p->fill_avg += (fill - p->fill_avg) * 0.15;
                    }

                    if (st_dt > 0.001) {
                        if (!p->have_consumed) {
                            p->have_consumed = true;
                            p->last_consumed = st.frames_consumed;
                        } else {
                            uint32_t d = st.frames_consumed - p->last_consumed;
                            if (d < 0x80000000u) {
                                if (d > 0 && st_dt > 0.004 && p->fill_avg > 256.0) {
                                    double inst = (double)d / st_dt;
                                    if (inst > (double)p->rate * 0.95 &&
                                        inst < (double)p->rate * 1.05) {
                                        double alpha = st_dt / 2.0;
                                        if (alpha > 0.25)
                                            alpha = 0.25;
                                        p->rate_est += (inst - p->rate_est) * alpha;
                                        double ppm = (p->rate_est / (double)p->rate - 1.0) * 1e6;
                                        if (ppm > 1500.0) ppm = 1500.0;
                                        if (ppm < -1500.0) ppm = -1500.0;
                                        p->trim_ppm = (int)llround(ppm);
                                    }
                                }
                                p->last_consumed = st.frames_consumed;
                            } else {
                                /* Device substream reopened/reconfigured. */
                                p->have_consumed = true;
                                p->last_consumed = st.frames_consumed;
                                p->fill_init = false;
                                p->rate_est = (double)p->rate;
                                p->trim_ppm = 0;
                            }
                        }
                    }

                    double target = p->target_fill_frames;
                    double err = target - p->fill_avg;
                    double dead = fmax((double)p->rate * 0.0005, 128.0);
                    double nudge = 0.0;
                    if (err > dead)
                        nudge = (err - dead) * 0.15;
                    else if (err < -dead)
                        nudge = (err + dead) * 0.15;
                    double lim = fmax((double)p->rate * 0.001, 512.0);
                    if (nudge > lim) nudge = lim;
                    if (nudge < -lim) nudge = -lim;
                    p->phase_rem += nudge;
                    int pi = (int)p->phase_rem;
                    if (pi != 0) {
                        p->clock_frames += pi;
                        p->phase_rem -= (double)pi;
                    }
                } else {
                    p->fill_init = false;
                    p->have_consumed = false;
                    p->fill_avg = 0.0;
                    p->trim_ppm = 0;
                    p->rate_est = (double)p->rate;
                    p->phase_rem = 0.0;
                    p->last_status_queued = 0;
                }
            } else {
                p->usb_errors++;
            }
        }

        /* ---- Playback clock follows the learned device rate. ---- */
        double scale = 1.0 + (double)p->trim_ppm * 1e-6;
        if (scale < 0.5)
            scale = 0.5;
        if (p->clock_started) {
            p->clock_frames += dt * (double)p->rate * scale;
        }

        /* ---- Unwrap appl_ptr and compute data available. ---- */
        uint64_t appl_now;
        {
            snd_pcm_uframes_t raw = io->appl_ptr;
            if (!p->appl_started) {
                p->appl_started = true;
                p->last_appl_raw = raw;
                appl_now = (uint64_t)raw;
            } else {
                if (raw < p->last_appl_raw)
                    p->appl_epoch += (uint64_t)(p->boundary ? p->boundary : 0x7fffffffUL);
                p->last_appl_raw = raw;
                appl_now = p->appl_epoch + (uint64_t)raw;
            }
            pthread_mutex_lock(&p->lock);
            p->appl_total = appl_now;
            pthread_mutex_unlock(&p->lock);
            __sync_synchronize();
        }

        /* ---- Send frames up to played clock + target fill. ---- */
        uint64_t send_abs_now;
        uint64_t hw_abs_now;
        pthread_mutex_lock(&p->lock);
        send_abs_now = p->send_abs;
        hw_abs_now = p->hw_abs;
        pthread_mutex_unlock(&p->lock);

        double played_est = p->clock_frames;
        if (played_est < 0.0)
            played_est = 0.0;
        if (played_est < (double)hw_abs_now)
            played_est = (double)hw_abs_now;

        /* Advance the ALSA hw pointer only up to frames sent to USB. */
        uint64_t played_frames = (uint64_t)floor(played_est);
        if (played_frames > send_abs_now)
            played_frames = send_abs_now;
        if (played_frames > hw_abs_now) {
            pthread_mutex_lock(&p->lock);
            if (played_frames > p->hw_abs) {
                p->hw_abs = played_frames;
                pthread_mutex_unlock(&p->lock);
                wake_app(io);
            } else {
                pthread_mutex_unlock(&p->lock);
            }
        }

        if (appl_now > send_abs_now && !atomic_load(&p->fatal_error)) {
            if (!p->clock_started) {
                p->clock_started = true;
                p->clock_frames = 0.0;
                p->last_clock_time = now;
                /* First data: send the initial target fill ahead. */
            }
            size_t max_frames = sizeof(txbuf) / p->frame_bytes;
            if (max_frames < 1)
                max_frames = 1;
            const snd_pcm_channel_area_t *src = snd_pcm_ioplug_mmap_areas(io);
            if (src) {
                for (unsigned int c = 0; c < p->channels; ++c) {
                    dst_areas[c].addr = txbuf;
                    dst_areas[c].first = c * 32;
                    dst_areas[c].step = p->channels * 32;
                }
                /* Keep the device queue near target_fill; one loop can send
                 * several bulk packets so 8ch/384k (128 frames per 4 KiB)
                 * keeps up with the playback clock. */
                for (int burst = 0; burst < 16; ++burst) {
                    double ahead = p->clock_frames + p->target_fill_frames -
                                   (double)send_abs_now;
                    if (ahead <= 0.0)
                        break;
                    uint64_t avail = appl_now - send_abs_now;
                    if (!avail)
                        break;
                    snd_pcm_uframes_t want = (snd_pcm_uframes_t)floor(ahead);
                    if (want > avail)
                        want = (snd_pcm_uframes_t)avail;
                    if (want > max_frames)
                        want = max_frames;
                    if (!want)
                        break;
                    snd_pcm_uframes_t off = (snd_pcm_uframes_t)(send_abs_now %
                                             (uint64_t)(io->buffer_size ?
                                                        io->buffer_size : 1));
                    snd_pcm_areas_copy_wrap(dst_areas, 0, want, src, off,
                                            io->buffer_size, p->channels,
                                            want, p->pcm_format);
                    if (p->wire_format == PC_FMT_DSD &&
                        p->pcm_format == SND_PCM_FORMAT_DSD_U32_LE) {
                        /* ALSA DSD_U32_LE stores the oldest bit at the MSB of
                         * the word, i.e. the wire (DSD_U32_BE) byte order is
                         * the byte-swapped word.  DSD_U32_BE needs no swap. */
                        uint32_t *w = (uint32_t *)txbuf;
                        size_t nwords = (size_t)want * p->channels;
                        for (size_t i = 0; i < nwords; ++i)
                            w[i] = __builtin_bswap32(w[i]);
                    }
                    size_t bytes = (size_t)want * p->frame_bytes;
                    size_t written = 0;
                    char e[160];
                    int r = pc_transport_bulk_write(p->transport, txbuf, bytes,
                                                    500, &written, e, sizeof(e));
                    if (r == 0 && written > 0 &&
                        (written % p->frame_bytes) == 0) {
                        uint64_t frames_sent = written / p->frame_bytes;
                        if (!frames_sent)
                            break;
                        pthread_mutex_lock(&p->lock);
                        p->send_abs += frames_sent;
                        send_abs_now = p->send_abs;
                        pthread_mutex_unlock(&p->lock);
                    } else {
                        p->usb_errors++;
                        if (!atomic_exchange(&p->fatal_error, 1)) {
                            fprintf(stderr,
                                    "purecore_raw: bulk write failed: %s (r=%d short=%zu/%zu)\n",
                                    r ? e : "short/misaligned transfer", r,
                                    written, bytes);
                        }
                        break;
                    }
                }
            }
        }

        /* 500 us pacing tick. */
        struct timespec ts = {0, 500000};
        nanosleep(&ts, NULL);
    }

    return NULL;
}

static snd_pcm_sframes_t pc_pointer(snd_pcm_ioplug_t *io)
{
    purecore_pcm_t *p = io->private_data;
    if (atomic_load(&p->fatal_error))
        return -EPIPE;
    uint64_t hw;
    pthread_mutex_lock(&p->lock);
    hw = p->hw_abs;
    pthread_mutex_unlock(&p->lock);
    if (p->boundary)
        return (snd_pcm_sframes_t)(hw % (uint64_t)p->boundary);
    return (snd_pcm_sframes_t)hw;
}

static int pc_start(snd_pcm_ioplug_t *io)
{
    purecore_pcm_t *p = io->private_data;
    if (io->stream != SND_PCM_STREAM_PLAYBACK)
        return -ENOTSUP;
    if (p->thread_started)
        return 0;

    char err[256];
    int r = pc_transport_configure(p->transport, p->wire_format, p->rate_index,
                                   p->channels, err, sizeof(err));
    if (r != 0) {
        SNDERR("purecore_raw: configure failed: %s", err);
        return -EINVAL;
    }
    r = pc_transport_stream_start(p->transport, err, sizeof(err));
    if (r != 0) {
        SNDERR("purecore_raw: stream start failed: %s", err);
        return -EIO;
    }

    atomic_store(&p->stop_requested, 0);
    atomic_store(&p->fatal_error, 0);
    atomic_store(&p->running, 1);
    if (pthread_create(&p->thread, NULL, pacing_thread, io) != 0) {
        SNDERR("purecore_raw: cannot create pacing thread");
        pc_transport_stream_stop(p->transport);
        atomic_store(&p->running, 0);
        return -ENOMEM;
    }
    p->thread_started = true;
    return 0;
}

static int pc_stop(snd_pcm_ioplug_t *io)
{
    purecore_pcm_t *p = io->private_data;
    if (p->thread_started) {
        atomic_store(&p->stop_requested, 1);
        pthread_join(p->thread, NULL);
        p->thread_started = false;
    }
    pc_transport_stream_stop(p->transport);
    atomic_store(&p->running, 0);
    return 0;
}

static int pc_hw_free(snd_pcm_ioplug_t *io)
{
    pc_stop(io);
    return 0;
}

static int pc_close(snd_pcm_ioplug_t *io)
{
    purecore_pcm_t *p = io->private_data;
    pc_stop(io);
    if (p->wake_pipe[0] >= 0)
        close(p->wake_pipe[0]);
    if (p->wake_pipe[1] >= 0)
        close(p->wake_pipe[1]);
    p->wake_pipe[0] = p->wake_pipe[1] = -1;
    pc_transport_close(p->transport);
    p->transport = NULL;
    pthread_mutex_destroy(&p->lock);
    free(p);
    return 0;
}

static int pc_prepare(snd_pcm_ioplug_t *io)
{
    purecore_pcm_t *p = io->private_data;
    if (p->thread_started)
        pc_stop(io);

    snd_pcm_sw_params_t *swparams;
    p->boundary = 0x7fffffff;
    p->min_avail = io->period_size;
    snd_pcm_sw_params_alloca(&swparams);
    if (snd_pcm_sw_params_current(io->pcm, swparams) == 0) {
        snd_pcm_sw_params_get_avail_min(swparams, &p->min_avail);
        snd_pcm_sw_params_get_boundary(swparams, &p->boundary);
        if (!p->boundary)
            p->boundary = 0x7fffffff;
    }

    double target = (double)p->rate * p->fill_ms / 1000.0;
    if (target < 1024.0)
        target = 1024.0;
    if ((double)io->buffer_size * 0.5 < target)
        target = (double)io->buffer_size * 0.5;
    if (target < 1.0)
        target = 1.0;
    p->target_fill_frames = target;

    pthread_mutex_lock(&p->lock);
    p->hw_abs = 0;
    p->send_abs = 0;
    p->appl_total = 0;
    p->appl_epoch = 0;
    p->last_appl_raw = 0;
    p->appl_started = false;
    p->underruns = 0;
    p->usb_errors = 0;
    pthread_mutex_unlock(&p->lock);
    atomic_store(&p->fatal_error, 0);
    atomic_store(&p->running, 0);
    wake_app(io);
    return 0;
}

static int pc_hw_params(snd_pcm_ioplug_t *io, snd_pcm_hw_params_t *params)
{
    purecore_pcm_t *p = io->private_data;
    (void)params;

    if (io->stream != SND_PCM_STREAM_PLAYBACK)
        return -ENOTSUP;
    if (io->format == SND_PCM_FORMAT_S32_LE) {
        if (io->channels != 2 && io->channels != 4 &&
            io->channels != 6 && io->channels != 8) {
            SNDERR("purecore_raw: unsupported channel count %u", io->channels);
            return -EINVAL;
        }
        int idx = -1;
        for (int i = 0; i < PC_PCM_RATE_COUNT; ++i) {
            if (pc_pcm_rates[i] == io->rate) {
                idx = i;
                break;
            }
        }
        if (idx < 0) {
            SNDERR("purecore_raw: unsupported PCM rate %u", io->rate);
            return -EINVAL;
        }
        if (io->channels > 2 && io->rate > 384000) {
            SNDERR("purecore_raw: %u-channel PCM limited to 384000 Hz",
                   io->channels);
            return -EINVAL;
        }
        p->rate = io->rate;
        p->channels = io->channels;
        p->rate_index = (unsigned int)idx;
        p->frame_bytes = io->channels * 4;
        p->wire_format = PC_FMT_PCM;
        p->pcm_format = io->format;
        return 0;
    }
    if (io->format == SND_PCM_FORMAT_DSD_U32_BE ||
        io->format == SND_PCM_FORMAT_DSD_U32_LE) {
        if (io->channels != 2) {
            SNDERR("purecore_raw: DSD supports stereo only (%u channels)",
                   io->channels);
            return -EINVAL;
        }
        int idx = dsd_index_for_lrck(io->rate);
        if (idx < 0) {
            SNDERR("purecore_raw: unsupported DSD LRCK rate %u "
                   "(use 88200/96000...705600/768000)", io->rate);
            return -EINVAL;
        }
        p->rate = io->rate;
        p->channels = 2;
        p->rate_index = (unsigned int)idx;
        p->frame_bytes = 8;
        p->wire_format = PC_FMT_DSD;
        p->pcm_format = io->format;
        return 0;
    }
    SNDERR("purecore_raw: unsupported format %s (need S32_LE, "
           "DSD_U32_BE or DSD_U32_LE)", snd_pcm_format_name(io->format));
    return -EINVAL;
}

static int pc_sw_params(snd_pcm_ioplug_t *io, snd_pcm_sw_params_t *params)
{
    purecore_pcm_t *p = io->private_data;
    snd_pcm_sw_params_get_avail_min(params, &p->min_avail);
    snd_pcm_sw_params_get_boundary(params, &p->boundary);
    if (!p->boundary)
        p->boundary = 0x7fffffff;
    return 0;
}

static int pc_drain(snd_pcm_ioplug_t *io)
{
    purecore_pcm_t *p = io->private_data;
    double deadline = monotonic_seconds() + 3.0;
    while (monotonic_seconds() < deadline) {
        uint64_t target, sent, hw;
        pthread_mutex_lock(&p->lock);
        target = p->appl_total;
        sent = p->send_abs;
        hw = p->hw_abs;
        pthread_mutex_unlock(&p->lock);
        if (sent >= target && hw >= target)
            break;
        if (!p->thread_started)
            break;
        struct timespec ts = {0, 500000};
        nanosleep(&ts, NULL);
    }
    return 0;
}

static int pc_poll_revents(snd_pcm_ioplug_t *io, struct pollfd *pfds,
                           unsigned int nfds, unsigned short *revents)
{
    purecore_pcm_t *p = io->private_data;
    if (!pfds || nfds != 1 || !revents)
        return -EINVAL;
    unsigned short r = pfds[0].revents & ~(POLLIN | POLLOUT);
    if (pfds[0].revents & POLLIN) {
        drain_wake_pipe(io);
        snd_pcm_uframes_t hw;
        pthread_mutex_lock(&p->lock);
        hw = (snd_pcm_uframes_t)(p->hw_abs % (uint64_t)(p->boundary ?
                                                          p->boundary : 0x7fffffffUL));
        pthread_mutex_unlock(&p->lock);
        snd_pcm_uframes_t avail = snd_pcm_ioplug_avail(io, hw, io->appl_ptr);
        if (avail >= p->min_avail)
            r |= POLLOUT;
    }
    if (pfds[0].revents & POLLOUT)
        r |= POLLOUT;
    *revents = r;
    return 0;
}

static snd_pcm_ioplug_callback_t purecore_callbacks = {
    .start = pc_start,
    .stop = pc_stop,
    .pointer = pc_pointer,
    .close = pc_close,
    .prepare = pc_prepare,
    .drain = pc_drain,
    .hw_params = pc_hw_params,
    .hw_free = pc_hw_free,
    .sw_params = pc_sw_params,
    .poll_revents = pc_poll_revents,
};

static int make_nonblock(int fd)
{
    int fl = fcntl(fd, F_GETFL);
    if (fl < 0)
        return fl;
    if (fl & O_NONBLOCK)
        return 0;
    return fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

static int purecore_open(snd_pcm_t **pcmp, const char *name,
                         snd_pcm_stream_t stream, int mode,
                         double fill_ms)
{
    if (stream != SND_PCM_STREAM_PLAYBACK) {
        SNDERR("purecore_raw: capture is not supported");
        return -ENOTSUP;
    }

    purecore_pcm_t *p = calloc(1, sizeof(*p));
    if (!p)
        return -ENOMEM;
    p->wake_pipe[0] = p->wake_pipe[1] = -1;
    pthread_mutex_init(&p->lock, NULL);
    atomic_init(&p->stop_requested, 0);
    atomic_init(&p->running, 0);
    atomic_init(&p->fatal_error, 0);
    p->fill_ms = fill_ms > 0.0 ? fill_ms : 5.0;
    p->target_fill_frames = 0.0;

    char err[256];
    int r = pc_transport_open(&p->transport, err, sizeof(err));
    if (r != 0) {
        SNDERR("purecore_raw: %s", err);
        pthread_mutex_destroy(&p->lock);
        free(p);
        return -ENODEV;
    }

    if (pipe(p->wake_pipe) != 0) {
        SNDERR("purecore_raw: pipe: %s", strerror(errno));
        pc_transport_close(p->transport);
        pthread_mutex_destroy(&p->lock);
        free(p);
        return -errno;
    }
    make_nonblock(p->wake_pipe[0]);
    make_nonblock(p->wake_pipe[1]);

    p->io.version = SND_PCM_IOPLUG_VERSION;
    p->io.name = "PureCore Raw bulk PCM plugin";
    p->io.callback = &purecore_callbacks;
    p->io.private_data = p;
    p->io.poll_fd = p->wake_pipe[0];
    p->io.poll_events = POLLIN;
    p->io.mmap_rw = 1;
    p->io.flags = SND_PCM_IOPLUG_FLAG_BOUNDARY_WA | SND_PCM_IOPLUG_FLAG_MONOTONIC;

    r = snd_pcm_ioplug_create(&p->io, name, stream, mode);
    if (r < 0) {
        close(p->wake_pipe[0]);
        close(p->wake_pipe[1]);
        pc_transport_close(p->transport);
        pthread_mutex_destroy(&p->lock);
        free(p);
        return r;
    }

    unsigned int access_list[] = {
        SND_PCM_ACCESS_MMAP_INTERLEAVED,
        SND_PCM_ACCESS_RW_INTERLEAVED,
    };
    unsigned int format_list[] = {
        SND_PCM_FORMAT_S32_LE,
        SND_PCM_FORMAT_DSD_U32_BE,
        SND_PCM_FORMAT_DSD_U32_LE,
    };
    unsigned int channel_list[] = { 2, 4, 6, 8 };
    unsigned int rate_list[PC_PCM_RATE_COUNT];
    for (int i = 0; i < PC_PCM_RATE_COUNT; ++i)
        rate_list[i] = pc_pcm_rates[i];

    if ((r = snd_pcm_ioplug_set_param_list(&p->io, SND_PCM_IOPLUG_HW_ACCESS,
                                           2, access_list)) < 0 ||
        (r = snd_pcm_ioplug_set_param_list(&p->io, SND_PCM_IOPLUG_HW_FORMAT,
                                           3, format_list)) < 0 ||
        (r = snd_pcm_ioplug_set_param_list(&p->io, SND_PCM_IOPLUG_HW_CHANNELS,
                                           4, channel_list)) < 0 ||
        (r = snd_pcm_ioplug_set_param_list(&p->io, SND_PCM_IOPLUG_HW_RATE,
                                           PC_PCM_RATE_COUNT, rate_list)) < 0 ||
        (r = snd_pcm_ioplug_set_param_minmax(&p->io,
                                             SND_PCM_IOPLUG_HW_PERIOD_BYTES,
                                             512, 65536)) < 0 ||
        (r = snd_pcm_ioplug_set_param_minmax(&p->io, SND_PCM_IOPLUG_HW_PERIODS,
                                             2, 16)) < 0) {
        SNDERR("purecore_raw: cannot set hw constraints: %s", snd_strerror(r));
        snd_pcm_ioplug_delete(&p->io);
        return r;
    }

    *pcmp = p->io.pcm;
    return 0;
}

SND_PCM_PLUGIN_DEFINE_FUNC(purecore_raw)
{
    snd_config_iterator_t i, next;
    double fill_ms = 5.0;
    snd_config_for_each(i, next, conf) {
        snd_config_t *n = snd_config_iterator_entry(i);
        const char *id;
        if (snd_config_get_id(n, &id) < 0)
            continue;
        if (strcmp(id, "comment") == 0 || strcmp(id, "type") == 0 ||
            strcmp(id, "hint") == 0)
            continue;
        if (strcmp(id, "time_fill_ms") == 0) {
            long v;
            if (snd_config_get_integer(n, &v) < 0 || v <= 0 || v > 100) {
                SNDERR("purecore_raw: invalid time_fill_ms");
                return -EINVAL;
            }
            fill_ms = (double)v;
            continue;
        }
        SNDERR("purecore_raw: unknown field %s", id);
        return -EINVAL;
    }
    return purecore_open(pcmp, name, stream, mode, fill_ms);
}

SND_PCM_PLUGIN_SYMBOL(purecore_raw);
