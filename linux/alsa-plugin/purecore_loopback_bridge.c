// SPDX-License-Identifier: GPL-3.0-or-later
// PureCore loopback bridge: snd-aloop playback side -> purecore_raw plugin.
//
// Applications (HQPlayer, system players, mixers) see the kernel "Loopback"
// sound card as an ordinary hardware output.  This daemon mirrors the ALSA
// parameters chosen on hw:Loopback,0,0, reads the looped PCM/DSD stream from
// hw:Loopback,1,0 and forwards it bit-for-bit to the PureCore raw bulk ALSA
// plugin (pcm.purecore_raw).  PCM S16_LE/S24_LE are widened to S32_LE;
// DSD_U32_BE/DSD_U32_LE are passed through unchanged.
#include <alsa/asoundlib.h>
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static int find_loopback_card(void)
{
    FILE *f = fopen("/proc/asound/cards", "r");
    if (!f)
        return -1;
    char line[512];
    int card = -1;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "]: Loopback - ") != NULL) {
            card = (int)strtol(line, NULL, 10);
            break;
        }
    }
    fclose(f);
    return card;
}

struct play_params {
    char format[64];
    unsigned int rate;
    unsigned int channels;
    unsigned int period_size;
    unsigned int buffer_size;
};

static int read_play_params(int card, int dev, struct play_params *p)
{
    char path[96];
    snprintf(path, sizeof(path), "/proc/asound/card%d/pcm%dp/sub0/hw_params", card, dev);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    memset(p, 0, sizeof(*p));
    int have_fmt = 0, have_rate = 0, have_ch = 0;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *v;
        if (strncmp(line, "format: ", 8) == 0) {
            v = line + 8;
            v[strcspn(v, "\r\n")] = 0;
            size_t fn = strcspn(v, "\r\n");
            if (fn >= sizeof(p->format)) fn = sizeof(p->format) - 1;
            memcpy(p->format, v, fn);
            p->format[fn] = 0;
            have_fmt = 1;
        } else if (strncmp(line, "channels: ", 10) == 0) {
            v = line + 10;
            p->channels = (unsigned int)strtoul(v, NULL, 10);
            have_ch = 1;
        } else if (strncmp(line, "rate: ", 6) == 0) {
            v = line + 6;
            p->rate = (unsigned int)strtoul(v, NULL, 10);
            have_rate = 1;
        } else if (strncmp(line, "period_size: ", 13) == 0) {
            v = line + 13;
            p->period_size = (unsigned int)strtoul(v, NULL, 10);
        } else if (strncmp(line, "buffer_size: ", 13) == 0) {
            v = line + 13;
            p->buffer_size = (unsigned int)strtoul(v, NULL, 10);
        }
    }
    fclose(f);
    return have_fmt && have_rate && have_ch && p->rate > 0 && p->channels > 0;
}

static int read_play_running(int card, int dev)
{
    char path[96];
    snprintf(path, sizeof(path), "/proc/asound/card%d/pcm%dp/sub0/status", card, dev);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    char line[128] = "";
    int ok = fgets(line, sizeof(line), f) != NULL && strstr(line, "state: RUNNING") != NULL;
    fclose(f);
    return ok;
}

static int parse_format(const char *name, snd_pcm_format_t *fmt)
{
    if (strcmp(name, "S32_LE") == 0) { *fmt = SND_PCM_FORMAT_S32_LE; return 0; }
    if (strcmp(name, "S16_LE") == 0) { *fmt = SND_PCM_FORMAT_S16_LE; return 0; }
    if (strcmp(name, "S24_LE") == 0) { *fmt = SND_PCM_FORMAT_S24_LE; return 0; }
    if (strcmp(name, "DSD_U32_BE") == 0) { *fmt = SND_PCM_FORMAT_DSD_U32_BE; return 0; }
    if (strcmp(name, "DSD_U32_LE") == 0) { *fmt = SND_PCM_FORMAT_DSD_U32_LE; return 0; }
    return -1;
}

static int fmt_bytes_per_sample(snd_pcm_format_t fmt)
{
    return snd_pcm_format_physical_width(fmt) / 8;
}

static int setup_capture(snd_pcm_t **pcm, int card, int cap_dev,
                         snd_pcm_format_t fmt, unsigned int channels,
                         unsigned int rate, snd_pcm_uframes_t *period_out)
{
    char dev[64];
    snprintf(dev, sizeof(dev), "hw:%d,%d,0", card, cap_dev);
    int r = snd_pcm_open(pcm, dev, SND_PCM_STREAM_CAPTURE, SND_PCM_NONBLOCK);
    if (r < 0)
        return r;
    snd_pcm_hw_params_t *hw;
    snd_pcm_hw_params_alloca(&hw);
    if ((r = snd_pcm_hw_params_any(*pcm, hw)) < 0) goto fail;
    if ((r = snd_pcm_hw_params_set_access(*pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0) goto fail;
    if ((r = snd_pcm_hw_params_set_format(*pcm, hw, fmt)) < 0) goto fail;
    if ((r = snd_pcm_hw_params_set_channels(*pcm, hw, channels)) < 0) goto fail;
    if ((r = snd_pcm_hw_params_set_rate(*pcm, hw, rate, 0)) < 0) goto fail;
    int frame_bytes = fmt_bytes_per_sample(fmt) * (int)channels;
    snd_pcm_uframes_t period = (snd_pcm_uframes_t)(8192 / (frame_bytes > 0 ? frame_bytes : 8));
    if (period < 64) period = 64;
    if (period > 2048) period = 2048;
    if ((r = snd_pcm_hw_params_set_period_size_near(*pcm, hw, &period, NULL)) < 0) goto fail;
    snd_pcm_uframes_t buffer = period * 8;
    if ((r = snd_pcm_hw_params_set_buffer_size_near(*pcm, hw, &buffer)) < 0) goto fail;
    if ((r = snd_pcm_hw_params(*pcm, hw)) < 0) goto fail;
    if ((r = snd_pcm_prepare(*pcm)) < 0) goto fail;
    *period_out = period;
    return 0;
fail:
    snd_pcm_close(*pcm);
    *pcm = NULL;
    return r;
}

static int setup_output(snd_pcm_t **pcm, snd_pcm_format_t fmt,
                        unsigned int channels, unsigned int rate,
                        snd_pcm_uframes_t period)
{
    int r = snd_pcm_open(pcm, "purecore_raw", SND_PCM_STREAM_PLAYBACK, 0);
    if (r < 0)
        return r;
    snd_pcm_hw_params_t *hw;
    snd_pcm_hw_params_alloca(&hw);
    if ((r = snd_pcm_hw_params_any(*pcm, hw)) < 0) goto fail;
    if ((r = snd_pcm_hw_params_set_access(*pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0) goto fail;
    if ((r = snd_pcm_hw_params_set_format(*pcm, hw, fmt)) < 0) goto fail;
    if ((r = snd_pcm_hw_params_set_channels(*pcm, hw, channels)) < 0) goto fail;
    if ((r = snd_pcm_hw_params_set_rate(*pcm, hw, rate, 0)) < 0) goto fail;
    snd_pcm_uframes_t p = period;
    int frame_bytes = 4 * (int)channels;
    while ((int)p * frame_bytes > 32768 && p > 64)
        p /= 2;
    if ((r = snd_pcm_hw_params_set_period_size_near(*pcm, hw, &p, NULL)) < 0) goto fail;
    snd_pcm_uframes_t b = p * 8;
    while ((int)b * frame_bytes > 131072 && b > p * 2)
        b = p * 2;
    if ((r = snd_pcm_hw_params_set_buffer_size_near(*pcm, hw, &b)) < 0) goto fail;
    if ((r = snd_pcm_hw_params(*pcm, hw)) < 0) goto fail;
    if ((r = snd_pcm_prepare(*pcm)) < 0) goto fail;
    return 0;
fail:
    snd_pcm_close(*pcm);
    *pcm = NULL;
    return r;
}

static int run_stream(int card, int dev, const struct play_params *pp)
{
    snd_pcm_format_t in_fmt;
    if (parse_format(pp->format, &in_fmt) < 0) {
        fprintf(stderr, "purecore-loopback: unsupported format %s\n", pp->format);
        return -ENOTSUP;
    }
    int is_s16 = (in_fmt == SND_PCM_FORMAT_S16_LE);
    int is_s24 = (in_fmt == SND_PCM_FORMAT_S24_LE);
    int is_dsd = (in_fmt == SND_PCM_FORMAT_DSD_U32_BE ||
                  in_fmt == SND_PCM_FORMAT_DSD_U32_LE);
    if (is_dsd && pp->channels != 2) {
        fprintf(stderr, "purecore-loopback: DSD requires stereo (got %u ch)\n",
                pp->channels);
        return -EINVAL;
    }
    if (!is_dsd && pp->channels != 2 && pp->channels != 4 &&
        pp->channels != 6 && pp->channels != 8) {
        fprintf(stderr, "purecore-loopback: unsupported PCM channels %u\n",
                pp->channels);
        return -EINVAL;
    }
    snd_pcm_format_t out_fmt = is_s16 || is_s24 ? SND_PCM_FORMAT_S32_LE : in_fmt;
    unsigned int channels = pp->channels;
    unsigned int rate = pp->rate;
    snd_pcm_t *cap = NULL, *out = NULL;
    snd_pcm_uframes_t cap_period = 0;
    int r = setup_capture(&cap, card, 1 - dev, in_fmt, channels, rate, &cap_period);
    if (r < 0) {
        fprintf(stderr, "purecore-loopback: capture open failed: %s\n", snd_strerror(r));
        return r;
    }
    r = setup_output(&out, out_fmt, channels, rate, cap_period);
    if (r < 0) {
        fprintf(stderr, "purecore-loopback: purecore_raw open failed: %s\n", snd_strerror(r));
        snd_pcm_close(cap);
        return r;
    }
    fprintf(stderr, "purecore-loopback: start dev%d %s/%u Hz/%u ch -> purecore_raw (%s)\n",
            dev, pp->format, rate, channels, snd_pcm_format_name(out_fmt));
    snd_pcm_start(cap);

    size_t in_frame_bytes = (size_t)fmt_bytes_per_sample(in_fmt) * channels;
    size_t out_frame_bytes = (size_t)4 * channels;
    unsigned char *ibuf = calloc(cap_period, in_frame_bytes);
    unsigned char *obuf = calloc(cap_period, out_frame_bytes);
    if (!ibuf || !obuf) {
        free(ibuf); free(obuf);
        snd_pcm_close(cap); snd_pcm_close(out);
        return -ENOMEM;
    }
    // DSD silence is alt0101 (0xAA), not zero (zero would be DC).
    // PCM silence is zero.
    unsigned char silence = is_dsd ? 0xAA : 0x00;

    double last_data = now_s();
    double last_proc = 0.0;
    int result = 0;
    while (!g_stop) {
        double t = now_s();
        if (t - last_proc > 0.1) {
            struct play_params cur;
            last_proc = t;
            if (!read_play_params(card, dev, &cur) ||
                strcmp(cur.format, pp->format) != 0 ||
                cur.rate != rate || cur.channels != channels) {
                result = 0;
                break;
            }
            if (!read_play_running(card, dev)) {
                result = 0;
                break;
            }
        }
        snd_pcm_sframes_t n = snd_pcm_readi(cap, ibuf, cap_period);
        if (n == -EAGAIN) {
            if (now_s() - last_data > 0.05 && read_play_running(card, dev)) {
                memset(obuf, silence, cap_period * out_frame_bytes);
                snd_pcm_uframes_t done = 0;
                while (done < cap_period && !g_stop) {
                    snd_pcm_sframes_t w = snd_pcm_writei(out, obuf, cap_period - done);
                    if (w < 0) {
                        if (w == -EAGAIN || w == -EINTR) continue;
                        if (snd_pcm_recover(out, (int)w, 0) < 0) { result = -1; break; }
                        continue;
                    }
                    done += (snd_pcm_uframes_t)w;
                }
                if (result < 0) break;
                last_data = now_s();
            } else {
                snd_pcm_wait(cap, 10);
            }
            continue;
        }
        if (n == -EINTR) continue;
        if (n < 0) {
            if (snd_pcm_recover(cap, (int)n, 0) < 0) {
                result = (int)n;
                break;
            }
            continue;
        }
        if (n == 0) continue;
        last_data = now_s();
        snd_pcm_uframes_t frames = (snd_pcm_uframes_t)n;
        unsigned char *wp = ibuf;
        if (is_s16) {
            int16_t *src = (int16_t *)ibuf;
            int32_t *dst = (int32_t *)obuf;
            size_t ns = frames * channels;
            for (size_t i = 0; i < ns; ++i)
                dst[i] = (int32_t)src[i] << 16;
            wp = obuf;
        } else if (is_s24) {
            int32_t *src = (int32_t *)ibuf;
            int32_t *dst = (int32_t *)obuf;
            size_t ns = frames * channels;
            for (size_t i = 0; i < ns; ++i)
                dst[i] = (int32_t)((uint32_t)src[i] << 8);
            wp = obuf;
        }
        snd_pcm_uframes_t done = 0;
        while (done < frames && !g_stop) {
            snd_pcm_sframes_t w = snd_pcm_writei(out,
                wp + done * out_frame_bytes, frames - done);
            if (w < 0) {
                if (w == -EAGAIN || w == -EINTR) continue;
                int rr = snd_pcm_recover(out, (int)w, 0);
                if (rr < 0) {
                    result = (int)w;
                    break;
                }
                continue;
            }
            done += (snd_pcm_uframes_t)w;
        }
        if (result < 0) break;
    }
    free(ibuf);
    free(obuf);
    snd_pcm_drop(cap);
    snd_pcm_close(cap);
    snd_pcm_drop(out);
    snd_pcm_close(out);
    fprintf(stderr, "purecore-loopback: stop\n");
    return result;
}

int main(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    fprintf(stderr, "purecore-loopback: waiting for Loopback playback\n");
    int card = -1;
    while (!g_stop) {
        if (card < 0 || find_loopback_card() != card) {
            card = find_loopback_card();
            if (card < 0) {
                usleep(500000);
                continue;
            }
            fprintf(stderr, "purecore-loopback: Loopback card %d\n", card);
        }
        int handled = 0;
        for (int dev = 0; dev < 2 && !g_stop; ++dev) {
            struct play_params pp;
            if (read_play_params(card, dev, &pp) && read_play_running(card, dev)) {
                handled = 1;
                int r = run_stream(card, dev, &pp);
                if (r != 0)
                    usleep(200000);
                break;
            }
        }
        if (!handled)
            usleep(20000);
    }
    fprintf(stderr, "purecore-loopback: exiting\n");
    return 0;
}
