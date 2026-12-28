/* SPDX-License-Identifier: MIT */
/*
 * PureCore Auto Router: UAC2 / Raw Vendor → I2S
 *
 * Composite gadget exposes two virtual ALSA capture cards via u_audio:
 *   - UAC2 function   (usbaudio2.sys in Windows → WASAPI)
 *   - vendor raw      (bulk OUT, PureCoreRaw_Gadget; WinUSB/ASIO)
 * Both appear as /sys/class/u_audio/uac_cardN.  When the host selects a
 * streaming alternate setting, u_audio emits a uevent with
 * STREAM_STATE=ON on that uac_cardN; the router automatically switches
 * the I2S path to the active source.  STREAM_STATE=OFF closes playback.
 *
 * PCM up to 768 kHz and native DSD64–DSD512 are supported exactly as in
 * the original single-function UAC2 router.
 *
 * Arbitration: the vendor Raw/ASIO stream has priority over WASAPI/UAC2.
 * While an ASIO stream is active, short UAC2 system-sound sessions are
 * acknowledged but do not switch the I2S path; UAC2 is selected only when no
 * Raw stream is active (or after the Raw stream stops).
 *
 * Architecture: single thread, netlink uevents + non-blocking ALSA
 * capture polled together, blocking I2S playback writes.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <alsa/asoundlib.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <linux/netlink.h>
#include <errno.h>
#include <stdint.h>
#include <sched.h>
#include <sys/mman.h>
#include <poll.h>
#include <time.h>

/* ── Device constants ─────────────────────────────────────────────── */

#define I2S_CARD        "hw:0,0"
#define SYSFS_UAC2_PATH "/sys/class/u_audio"
#define SYSFS_RATE_FILE      "rate"
#define SYSFS_FORMAT_FILE    "format"
#define SYSFS_CHANNELS_FILE  "channels"

#define I2S_FORMAT_PCM  SND_PCM_FORMAT_S32_LE
#define I2S_FORMAT_DSD  SND_PCM_FORMAT_DSD_U32_LE
#define I2S_MIN_CHANNELS 2
#define I2S_MAX_CHANNELS 8
#define I2S_MULTICH_MAX_RATE 192000

#define UEVENT_BUFFER_SIZE  4096
#define MAX_CONSECUTIVE_ERRORS 50
#define PERIOD_FRAMES   512
#define PREBUF_PERIODS  16

/* ── DSD rate tables ──────────────────────────────────────────────── */

#define DSD64_RATE       2822400
#define DSD128_RATE      5644800
#define DSD256_RATE     11289600
#define DSD512_RATE     22579200
#define DSD64_RATE_48    3072000
#define DSD128_RATE_48   6144000
#define DSD256_RATE_48  12288000
#define DSD512_RATE_48  24576000

/* Byte-swap macro for DSD 32-bit words.
 * USB RAW_DATA sends DSD bytes oldest-first: [B0(oldest) B1 B2 B3(newest)]
 * ALSA DSD_U32_LE stores oldest at MSB:      [B3(oldest) B2 B1 B0(newest)]
 * Without bswap → violet noise on I2S. */
#define BSWAP32(x) __builtin_bswap32(x)

/* Optional ALSA mmap transport for controlled A/B listening tests.
 * Default 0 keeps the reference batch readi/writei path unchanged.
 * Build with -DUAC2_ROUTER_MMAP=1 for the direct-mmap capture/playback path.
 * Falls back per PCM device to RW access when mmap is not exposed (e.g. the
 * I2S DSD playback path forces copy_user in the kernel). */
#ifndef UAC2_ROUTER_MMAP
#define UAC2_ROUTER_MMAP 0
#endif
#if defined(__arm__) || defined(__aarch64__)
#define ROUTER_DSB() __asm__ __volatile__("dsb sy" ::: "memory")
#else
#define ROUTER_DSB() do { __sync_synchronize(); } while (0)
#endif
static int capture_mmap = 0;
static int playback_mmap = 0;

/* ── Globals ──────────────────────────────────────────────────────── */

static volatile int running = 1;
static int diag = 0;
static snd_pcm_t *pcm_capture  = NULL;
static snd_pcm_t *pcm_playback = NULL;
static int  active_card = -1;
#define MAX_STREAM_CARDS 32
static int  card_streaming[MAX_STREAM_CARDS];
static unsigned long card_seq[MAX_STREAM_CARDS];
static unsigned long next_stream_seq = 1;
static int  is_current_dsd = 0;
static unsigned int current_rate = 0;
static int  current_format = 4;
static int  current_channels = 2;
static unsigned int stream_channels = 2;
static size_t stream_frame_bytes = 8;
static snd_pcm_uframes_t playback_period = 1024;
static snd_pcm_uframes_t capture_batch_frames = 512;
static snd_pcm_uframes_t write_batch_frames = 1024;
static snd_pcm_uframes_t prebuffer_target_frames = 16384;
static snd_pcm_uframes_t fb_target_current = 0;
static snd_pcm_uframes_t fb_target_written = 0;
static double next_fb_update = 0.0;

static void sighandler(int sig) { (void)sig; running = 0; }

static double monotonic_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

/* ── DSD helpers ──────────────────────────────────────────────────── */

static int is_dsd_rate(unsigned int rate) {
    return (rate == DSD64_RATE    || rate == DSD128_RATE    ||
            rate == DSD256_RATE   || rate == DSD512_RATE    ||
            rate == DSD64_RATE_48 || rate == DSD128_RATE_48 ||
            rate == DSD256_RATE_48|| rate == DSD512_RATE_48);
}

static const char *get_dsd_name(unsigned int rate) {
    switch (rate) {
        case DSD64_RATE:     return "DSD64/44.1";
        case DSD128_RATE:    return "DSD128/44.1";
        case DSD256_RATE:    return "DSD256/44.1";
        case DSD512_RATE:    return "DSD512/44.1";
        case DSD64_RATE_48:  return "DSD64/48";
        case DSD128_RATE_48: return "DSD128/48";
        case DSD256_RATE_48: return "DSD256/48";
        case DSD512_RATE_48: return "DSD512/48";
        default: return "Unknown";
    }
}

/* ── Sysfs helpers ───────────────────────────────────────────────── */

static int read_sysfs_card_int(int card, const char *filename) {
    char path[256];
    snprintf(path, sizeof(path), "%s/uac_card%d/%s",
             SYSFS_UAC2_PATH, card, filename);
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    int value = 0;
    if (fscanf(fp, "%d", &value) != 1) { fclose(fp); return -1; }
    fclose(fp);
    return value;
}

static int write_sysfs_card_int(int card, const char *filename, int value) {
    char path[256];
    snprintf(path, sizeof(path), "%s/uac_card%d/%s",
             SYSFS_UAC2_PATH, card, filename);
    FILE *fp = fopen(path, "w");
    if (!fp) return -1;
    int rc = fprintf(fp, "%d\n", value) < 0 ? -1 : 0;
    if (fclose(fp) != 0) rc = -1;
    return rc;
}

static int read_card_config(int card, unsigned int *rate, int *format,
                            int *channels) {
    int r = read_sysfs_card_int(card, SYSFS_RATE_FILE);
    int f = read_sysfs_card_int(card, SYSFS_FORMAT_FILE);
    int c = read_sysfs_card_int(card, SYSFS_CHANNELS_FILE);
    if (r <= 0 || f <= 0 || c <= 0)
        return -1;
    *rate = (unsigned int)r;
    *format = f;
    *channels = c;
    return 0;
}

/* ── Netlink uevent socket ────────────────────────────────────────── */

static int create_uevent_socket(void) {
    int sock = socket(PF_NETLINK, SOCK_DGRAM, NETLINK_KOBJECT_UEVENT);
    if (sock < 0) {
        fprintf(stderr, "Cannot create netlink socket: %s\n", strerror(errno));
        return -1;
    }
    struct sockaddr_nl addr = {
        .nl_family = AF_NETLINK,
        .nl_groups = 1,
        .nl_pid    = (unsigned int)getpid(),
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        fprintf(stderr, "Cannot bind netlink socket: %s\n", strerror(errno));
        close(sock);
        return -1;
    }
    return sock;
}

struct uevent_info {
    int card;
    int stream_on;      /* 1=ON, -1=OFF, 0=not a stream event */
    int out_dir;        /* STREAM_DIRECTION=OUT seen */
    char usb_state[64]; /* USB_STATE value for diagnostics */
};

static size_t bounded_strlen(const char *s, size_t max) {
    size_t n = 0;
    while (n < max && s[n]) n++;
    return n;
}

/* Parse a netlink uevent: first token is action@devpath, following tokens
 * are NUL-separated KEY=VALUE strings. */
static int parse_uevent(const char *buf, size_t len, struct uevent_info *info) {
    memset(info, 0, sizeof(*info));
    info->card = -1;

    /* First token: change@/devices/.../u_audio/uac_cardN */
    size_t first = bounded_strlen(buf, len);
    const char *p = strstr(buf, "uac_card");
    if (!p || p >= buf + first)
        return -1;
    if (sscanf(p, "uac_card%d", &info->card) != 1 || info->card < 0)
        return -1;

    size_t off = first + 1;
    while (off < len) {
        const char *tok = buf + off;
        size_t l = bounded_strlen(tok, len - off);
        if (l == 0)
            break;
        if (strcmp(tok, "STREAM_DIRECTION=OUT") == 0)
            info->out_dir = 1;
        else if (strcmp(tok, "STREAM_STATE=ON") == 0)
            info->stream_on = 1;
        else if (strcmp(tok, "STREAM_STATE=OFF") == 0)
            info->stream_on = -1;
        else if (strncmp(tok, "USB_STATE=", 10) == 0)
            snprintf(info->usb_state, sizeof(info->usb_state), "%s", tok + 10);
        off += l + 1;
    }
    return 0;
}

/* Track which u_audio cards currently have an active host stream.
 * An OFF event on the active card must fall back to another card that is
 * still streaming (e.g. ASIO DSD continues while a brief WASAPI/UAC2
 * session starts and stops). */
static void mark_card_streaming(int card, int on) {
    if (card < 0 || card >= MAX_STREAM_CARDS)
        return;
    if (on) {
        card_streaming[card] = 1;
        card_seq[card] = next_stream_seq++;
    } else {
        card_streaming[card] = 0;
    }
}

/* Identify the vendor Raw/ASIO ALSA card by its /proc/asound/cards name.
 * The UAC2 card name contains "UAC2"; the vendor card contains "Raw". */
static int card_is_raw(int card) {
    FILE *fp = fopen("/proc/asound/cards", "r");
    if (!fp)
        return 0;
    char line[256];
    int result = 0;
    while (fgets(line, sizeof(line), fp)) {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p < '0' || *p > '9')
            continue;
        char *end = NULL;
        long n = strtol(p, &end, 10);
        if (end == p || n != card)
            continue;
        if (strstr(line, "Raw") || strstr(line, "PureCoreRaw"))
            result = 1;
        break;
    }
    fclose(fp);
    return result;
}

static int pick_streaming_fallback(void) {
    int raw_best = -1;
    unsigned long raw_seq = 0;
    int any_best = -1;
    unsigned long any_seq = 0;
    for (int i = 0; i < MAX_STREAM_CARDS; ++i) {
        if (!card_streaming[i])
            continue;
        if (card_is_raw(i)) {
            if (raw_best < 0 || card_seq[i] > raw_seq) {
                raw_best = i;
                raw_seq = card_seq[i];
            }
        }
        if (any_best < 0 || card_seq[i] > any_seq) {
            any_best = i;
            any_seq = card_seq[i];
        }
    }
    return raw_best >= 0 ? raw_best : any_best;
}

/* Closed-loop feedback target: keep the I2S playback ring in its upper
 * band.  The kernel PI still adapts pitch automatically to each host's
 * clock; the router only moves the capture-fill setpoint (feedback_target)
 * based on the actual playback ALSA delay. */
static void update_feedback_target(void) {
    if (active_card < 0 || card_is_raw(active_card) ||
        !pcm_playback || prebuffer_target_frames == 0)
        return;
    double now = monotonic_seconds();
    if (now < next_fb_update)
        return;
    next_fb_update = now + 0.1;
    if (snd_pcm_state(pcm_playback) != SND_PCM_STATE_RUNNING)
        return;
    snd_pcm_sframes_t delay = 0;
    if (snd_pcm_delay(pcm_playback, &delay) < 0 || delay < 0)
        return;
    snd_pcm_uframes_t pb = prebuffer_target_frames;
    snd_pcm_uframes_t floor_t = capture_batch_frames * 2;
    if (floor_t < 512)
        floor_t = 512;
    snd_pcm_uframes_t max_t = 32768;
    if (max_t < floor_t)
        max_t = floor_t;
    if (fb_target_current < floor_t)
        fb_target_current = floor_t;
    if ((snd_pcm_uframes_t)delay < pb / 2) {
        fb_target_current += 1024;
        if (fb_target_current > max_t)
            fb_target_current = max_t;
    } else if ((snd_pcm_uframes_t)delay > pb * 7 / 8) {
        if (fb_target_current > floor_t + 512)
            fb_target_current -= 512;
        else
            fb_target_current = floor_t;
    }
    if (fb_target_current != fb_target_written) {
        if (write_sysfs_card_int(active_card, "fb_target",
                                 (int)fb_target_current) == 0)
            fb_target_written = fb_target_current;
    }
}

/* ── PCM setup ────────────────────────────────────────────────────── */

static int setup_pcm(snd_pcm_t **pcm, const char *device, snd_pcm_stream_t stream,
                     unsigned int rate, snd_pcm_format_t format, unsigned int channels,
                     int is_dsd, int *use_mmap_out)
{
    snd_pcm_hw_params_t *hw_params;
    snd_pcm_sw_params_t *sw_params;
    int err;
    snd_pcm_uframes_t period_size, buffer_size;

    if (is_dsd) {
        period_size = 512;
        buffer_size = (stream == SND_PCM_STREAM_CAPTURE) ? 65536 : 32768;
    } else {
        period_size = PERIOD_FRAMES;
        if (stream == SND_PCM_STREAM_CAPTURE) {
            period_size = 512;
            if (rate > 192000) period_size = 1024;
        }
        buffer_size = period_size * 16;
        if (stream == SND_PCM_STREAM_CAPTURE)
            buffer_size = 65536;
    }

    const size_t frame_bytes = (size_t)channels * 4;
    if (stream == SND_PCM_STREAM_CAPTURE) {
        /* u_audio uses BUFF_SIZE_MAX = 2 MiB; keep the capture ring within it. */
        buffer_size = (frame_bytes > 8) ? 32768 : 65536;
    }
    if (stream == SND_PCM_STREAM_PLAYBACK) {
        /* Keep ~300 ms of playback slack; latency is not critical for this
         * bridge.  The RK I2S DMA limit is 1 MiB: cap the frame count so
         * frame_bytes * buffer_size stays below 960 KiB (same stereo cap
         * 122880 frames; 30720 frames for 8-channel 32-bit PCM). */
        const snd_pcm_uframes_t max_play_frames =
            (snd_pcm_uframes_t)(983040 / frame_bytes);
        snd_pcm_uframes_t slack = (snd_pcm_uframes_t)rate * 3 / 10;
        if (slack > max_play_frames)
            slack = max_play_frames;
        if (buffer_size < slack)
            buffer_size = slack;
        if (buffer_size > max_play_frames)
            buffer_size = max_play_frames;
    }

    if ((err = snd_pcm_open(pcm, device, stream, 0)) < 0) {
        fprintf(stderr, "Cannot open %s: %s\n", device, snd_strerror(err));
        return err;
    }

    snd_pcm_hw_params_alloca(&hw_params);
    snd_pcm_hw_params_any(*pcm, hw_params);

    snd_pcm_access_t access = SND_PCM_ACCESS_RW_INTERLEAVED;
    int use_mmap = 0;
#if UAC2_ROUTER_MMAP
    if (snd_pcm_hw_params_test_access(*pcm, hw_params,
                                      SND_PCM_ACCESS_MMAP_INTERLEAVED) == 0) {
        access = SND_PCM_ACCESS_MMAP_INTERLEAVED;
        use_mmap = 1;
    }
#endif
    if ((err = snd_pcm_hw_params_set_access(*pcm, hw_params, access)) < 0) {
        if (use_mmap) {
            access = SND_PCM_ACCESS_RW_INTERLEAVED;
            use_mmap = 0;
            err = snd_pcm_hw_params_set_access(*pcm, hw_params, access);
        }
        if (err < 0) {
            fprintf(stderr, "Cannot set access for %s: %s\n", device, snd_strerror(err));
            snd_pcm_close(*pcm);
            *pcm = NULL;
            return err;
        }
    }
    if (use_mmap_out) *use_mmap_out = use_mmap;
    snd_pcm_hw_params_set_format(*pcm, hw_params, format);
    snd_pcm_hw_params_set_channels(*pcm, hw_params, channels);
    snd_pcm_hw_params_set_rate_near(*pcm, hw_params, &rate, 0);

    if (is_dsd && stream == SND_PCM_STREAM_PLAYBACK) {
        snd_pcm_uframes_t pmax = period_size;
        snd_pcm_hw_params_set_period_size_max(*pcm, hw_params, &pmax, 0);
    }
    snd_pcm_hw_params_set_period_size_near(*pcm, hw_params, &period_size, 0);
    snd_pcm_hw_params_set_buffer_size_near(*pcm, hw_params, &buffer_size);

    if ((err = snd_pcm_hw_params(*pcm, hw_params)) < 0) {
        fprintf(stderr, "Cannot set hw params for %s: %s\n", device, snd_strerror(err));
        snd_pcm_close(*pcm);
        *pcm = NULL;
        return err;
    }

    snd_pcm_hw_params_get_period_size(hw_params, &period_size, 0);
    snd_pcm_hw_params_get_buffer_size(hw_params, &buffer_size);

    snd_pcm_uframes_t avail_min = period_size;
    if (stream == SND_PCM_STREAM_CAPTURE) {
        /* Wake and read in larger batches at high LRCK to keep the little
         * CPU out of 3k ALSA syscalls/s; 512-frame periods stay the hw
         * granularity and the host feedback target remains well above. */
        if (rate >= 600000)
            avail_min = 2048;
        else if (rate >= 280000)
            avail_min = 1024;
        capture_batch_frames = (avail_min > period_size) ? avail_min : period_size;
    }

    snd_pcm_sw_params_alloca(&sw_params);
    snd_pcm_sw_params_current(*pcm, sw_params);
    snd_pcm_sw_params_set_start_threshold(*pcm, sw_params,
        (stream == SND_PCM_STREAM_PLAYBACK) ? buffer_size : buffer_size / 2);
    snd_pcm_sw_params_set_avail_min(*pcm, sw_params, avail_min);
    snd_pcm_sw_params(*pcm, sw_params);

    printf("  %s: %u Hz, %s, %u ch, period %lu, buffer %lu\n",
           device, rate, snd_pcm_format_name(format), channels,
           (unsigned long)period_size, (unsigned long)buffer_size);
    fflush(stdout);
    return 0;
}

#if UAC2_ROUTER_MMAP
/* Direct ALSA mmap transport: ring buffer <-> user buffer without kernel
 * copy_to_user/copy_from_user. Interleaved stereo 32-bit frames only. */
static snd_pcm_sframes_t mmap_read_frames(snd_pcm_t *pcm, void *dst,
                                          snd_pcm_uframes_t frames)
{
    const snd_pcm_channel_area_t *areas;
    snd_pcm_uframes_t offset = 0;
    snd_pcm_uframes_t contig = frames;

    snd_pcm_sframes_t avail = snd_pcm_avail_update(pcm);
    if (avail < 0)
        return avail;
    if (avail == 0)
        return -EAGAIN;

    int err = snd_pcm_mmap_begin(pcm, &areas, &offset, &contig);
    if (err < 0)
        return err;
    snd_pcm_uframes_t n = frames;
    if (n > contig)
        n = contig;
    if (n > 0) {
        const char *src = (const char *)areas[0].addr +
                          (areas[0].first + offset * areas[0].step) / 8;
        memcpy(dst, src, n * stream_frame_bytes);
    }
    ROUTER_DSB();
    snd_pcm_sframes_t committed = snd_pcm_mmap_commit(pcm, offset, n);
    if (committed < 0)
        return committed;
    return committed;
}

static snd_pcm_sframes_t mmap_write_frames(snd_pcm_t *pcm, const void *src,
                                           snd_pcm_uframes_t frames)
{
    snd_pcm_uframes_t done = 0;
    while (done < frames) {
        const snd_pcm_channel_area_t *areas;
        snd_pcm_uframes_t offset = 0;
        snd_pcm_uframes_t contig = frames - done;

        snd_pcm_sframes_t avail = snd_pcm_avail_update(pcm);
        if (avail < 0)
            return avail;
        if (avail == 0) {
            int w = snd_pcm_wait(pcm, 50);
            if (w < 0)
                return w;
            continue;
        }

        int err = snd_pcm_mmap_begin(pcm, &areas, &offset, &contig);
        if (err < 0) {
            if (err == -EAGAIN) {
                int w = snd_pcm_wait(pcm, 50);
                if (w < 0)
                    return w;
                continue;
            }
            return err;
        }
        snd_pcm_uframes_t n = frames - done;
        if (n > contig)
            n = contig;
        if (n == 0) {
            snd_pcm_mmap_commit(pcm, offset, 0);
            int w = snd_pcm_wait(pcm, 50);
            if (w < 0)
                return w;
            usleep(500);
            continue;
        }
        char *dst = (char *)areas[0].addr +
                    (areas[0].first + offset * areas[0].step) / 8;
        memcpy(dst, (const char *)src + done * stream_frame_bytes,
               n * stream_frame_bytes);
        ROUTER_DSB();
        snd_pcm_sframes_t committed = snd_pcm_mmap_commit(pcm, offset, n);
        if (committed < 0)
            return committed;
        if (committed == 0) {
            int w = snd_pcm_wait(pcm, 50);
            if (w < 0)
                return w;
            usleep(500);
            continue;
        }
        done += (snd_pcm_uframes_t)committed;
    }
    return (snd_pcm_sframes_t)done;
}
#endif

static snd_pcm_sframes_t router_readi(void *buffer, snd_pcm_uframes_t frames)
{
#if UAC2_ROUTER_MMAP
    if (capture_mmap)
        return mmap_read_frames(pcm_capture, buffer, frames);
#endif
    return snd_pcm_readi(pcm_capture, buffer, frames);
}

static snd_pcm_sframes_t router_writei(const void *buffer, snd_pcm_uframes_t frames)
{
#if UAC2_ROUTER_MMAP
    if (playback_mmap)
        return mmap_write_frames(pcm_playback, buffer, frames);
#endif
    return snd_pcm_writei(pcm_playback, buffer, frames);
}

static void close_pcms(void) {
    if (pcm_capture)  { snd_pcm_drop(pcm_capture);  snd_pcm_close(pcm_capture);  pcm_capture  = NULL; }
    if (pcm_playback) { snd_pcm_drop(pcm_playback); snd_pcm_close(pcm_playback); pcm_playback = NULL; }
}

/* ── Audio configuration ──────────────────────────────────────────── */

static int configure_audio(unsigned int rate, int card, unsigned int channels_in,
                           char **buffer, size_t *buf_size,
                           snd_pcm_uframes_t *period_size_out) {
    int is_dsd = is_dsd_rate(rate);
    snd_pcm_format_t i2s_format = is_dsd ? I2S_FORMAT_DSD : I2S_FORMAT_PCM;
    unsigned int lrck_rate = is_dsd ? rate / 32 : rate;
    unsigned int channels = is_dsd ? I2S_MIN_CHANNELS : channels_in;

    if (channels != 2 && channels != 4 && channels != 6 && channels != 8) {
        fprintf(stderr, "\n[CONFIG] unsupported channel count %u\n", channels);
        return -1;
    }
    if (!is_dsd && channels > 2 && lrck_rate > I2S_MULTICH_MAX_RATE) {
        fprintf(stderr, "\n[CONFIG] %u-channel PCM limited to %u Hz (requested %u)\n",
                channels, I2S_MULTICH_MAX_RATE, lrck_rate);
        return -1;
    }

    is_current_dsd = is_dsd;

    if (is_dsd)
        printf("\n[CONFIG] card %d DSD: %s (%u Hz, LRCK %u, stereo)\n",
               card, get_dsd_name(rate), rate, lrck_rate);
    else
        printf("\n[CONFIG] card %d PCM: %u Hz, 32-bit, %u ch\n",
               card, rate, channels);

    close_pcms();

    char uac_device[32];
    snprintf(uac_device, sizeof(uac_device), "hw:%d,0", card);
    if (setup_pcm(&pcm_capture, uac_device, SND_PCM_STREAM_CAPTURE,
                  lrck_rate, I2S_FORMAT_PCM, channels, is_dsd,
                  &capture_mmap) < 0)
        return -1;

    if (setup_pcm(&pcm_playback, I2S_CARD, SND_PCM_STREAM_PLAYBACK,
                  lrck_rate, i2s_format, channels, is_dsd,
                  &playback_mmap) < 0) {
        close_pcms();
        return -1;
    }

    /* Capture is polled with non-blocking reads so uevents are processed
     * even when the active source is idle. */
    snd_pcm_nonblock(pcm_capture, 1);

    snd_pcm_hw_params_t *hw;
    snd_pcm_hw_params_alloca(&hw);

    snd_pcm_hw_params_current(pcm_capture, hw);
    snd_pcm_uframes_t cap_period;
    snd_pcm_hw_params_get_period_size(hw, &cap_period, 0);

    snd_pcm_hw_params_current(pcm_playback, hw);
    snd_pcm_uframes_t pb_period, pb_buffer;
    snd_pcm_hw_params_get_period_size(hw, &pb_period, 0);
    snd_pcm_hw_params_get_buffer_size(hw, &pb_buffer);

    *period_size_out = capture_batch_frames;
    playback_period = pb_period;
    prebuffer_target_frames = pb_buffer;
    fb_target_current = 0;
    fb_target_written = 0;
    next_fb_update = 0.0;
    write_batch_frames = pb_period;
    if (lrck_rate >= 600000)
        write_batch_frames = 4096;
    else if (lrck_rate >= 280000)
        write_batch_frames = 2048;
    if (write_batch_frames > pb_period * 8)
        write_batch_frames = pb_period * 8;

    snd_pcm_uframes_t max_period = capture_batch_frames;
    if (pb_period > max_period) max_period = pb_period;
    stream_channels = channels;
    stream_frame_bytes = (size_t)channels * 4;
    size_t frame_bytes = stream_frame_bytes;
    *buf_size = max_period * frame_bytes;
    char *nb = realloc(*buffer, *buf_size);
    if (!nb) { fprintf(stderr, "Cannot allocate buffer\n"); close_pcms(); return -1; }
    *buffer = nb;

    snd_pcm_prepare(pcm_capture);
    snd_pcm_prepare(pcm_playback);
    snd_pcm_start(pcm_capture);

    printf("[CONFIG] OK, capture period=%lu read=%lu, playback period=%lu write=%lu prebuf=%lu\n",
           (unsigned long)cap_period, (unsigned long)capture_batch_frames,
           (unsigned long)pb_period, (unsigned long)write_batch_frames,
           (unsigned long)prebuffer_target_frames);
    fflush(stdout);
    return 0;
}

/* ── Main ─────────────────────────────────────────────────────────── */

int main(void) {
    char *buffer = NULL;
    size_t buffer_size = 0;
    snd_pcm_uframes_t period_size = PERIOD_FRAMES;
    int uevent_sock = -1;
    char uevent_buf[UEVENT_BUFFER_SIZE];

    snd_pcm_uframes_t pb_period = playback_period;

    char *accum_buf = NULL;
    snd_pcm_uframes_t accum_pos = 0;
    char *prebuf = NULL;
    size_t prebuf_max = 0;
    snd_pcm_uframes_t prebuf_collected = 0;

    int need_prebuffer = 1;
    int consecutive_errors = 0;
    unsigned long write_count = 0;
    unsigned long xrun_count = 0;
    unsigned long cap_xrun_count = 0;
    int pending_switch = -1;
    int need_reconfigure = 0;
    double next_diag = 0.0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IOLBF, 0);
    {
        const char *diag_env = getenv("PURECORE_ROUTER_DIAG");
        if (diag_env && diag_env[0] && diag_env[0] != '0')
            diag = 1;
    }

    signal(SIGINT, sighandler);
    signal(SIGTERM, sighandler);

    /* Real-time scheduling — maximum priority */
    {
        struct sched_param sp = { .sched_priority = 99 };
        if (sched_setscheduler(0, SCHED_FIFO, &sp) == 0)
            printf("[RT] SCHED_FIFO priority %d\n", sp.sched_priority);
        else
            fprintf(stderr, "[RT] WARNING: Cannot set SCHED_FIFO: %s\n", strerror(errno));
    }
    if (mlockall(MCL_CURRENT | MCL_FUTURE) == 0)
        printf("[RT] Memory locked\n");

    printf("═══════════════════════════════════════════\n");
    printf("  PureCore Auto Router (UAC2 / Raw → I2S)\n");
    printf("═══════════════════════════════════════════\n\n");
    fflush(stdout);

    uevent_sock = create_uevent_socket();
    if (uevent_sock < 0) return 1;

    printf("Waiting for USB stream ON events...\n\n");
    fflush(stdout);

    while (running) {
        if (diag) {
            double now = monotonic_seconds();
            if (now >= next_diag) {
                int cs = pcm_capture ? (int)snd_pcm_state(pcm_capture) : -1;
                int ps = pcm_playback ? (int)snd_pcm_state(pcm_playback) : -1;
                int fb = active_card >= 0 ? read_sysfs_card_int(active_card, "feedback") : -1;
                fprintf(stderr,
                        "[DIAG] t=%.3f active=%d rate=%u fmt=%d dsd=%d need=%d pre=%lu w=%lu x=%lu capx=%lu err=%d cst=%d pst=%d fb=%d fbt=%lu\n",
                        now, active_card, current_rate, current_format,
                        is_current_dsd, need_prebuffer,
                        (unsigned long)prebuf_collected, write_count,
                        xrun_count, cap_xrun_count, consecutive_errors, cs, ps, fb,
                        (unsigned long)fb_target_current);
                next_diag = now + 5.0;
            }
        }
        update_feedback_target();
        /* ── No active source: wait for STREAM_STATE=ON ──────────── */
        if (active_card < 0) {
            struct pollfd pfd = { .fd = uevent_sock, .events = POLLIN };
            int pr = poll(&pfd, 1, 500);
            if (pr > 0) {
                ssize_t len;
                while ((len = recv(uevent_sock, uevent_buf,
                                   sizeof(uevent_buf) - 1, MSG_DONTWAIT)) > 0) {
                    uevent_buf[len] = '\0';
                    struct uevent_info ev;
                    if (parse_uevent(uevent_buf, (size_t)len, &ev) == 0 &&
                        ev.out_dir) {
                        if (ev.stream_on == 1) {
                            mark_card_streaming(ev.card, 1);
                            pending_switch = ev.card;
                        } else if (ev.stream_on == -1) {
                            mark_card_streaming(ev.card, 0);
                            if (pending_switch == ev.card)
                                pending_switch = -1;
                        }
                    }
                }
            }
            if (pending_switch >= 0) {
                int card = pick_streaming_fallback();
                pending_switch = -1;
                if (card < 0)
                    continue;
                unsigned int rate;
                int fmt, ch;
                if (read_card_config(card, &rate, &fmt, &ch) == 0) {
                    printf("[ACTIVE] card %d STREAM ON: rate=%u fmt=%d ch=%d\n",
                           card, rate, fmt, ch);
                    if (configure_audio(rate, card, (unsigned int)ch, &buffer, &buffer_size, &period_size) == 0) {
                        active_card = card;
                        current_rate = rate;
                        current_format = fmt;
                        current_channels = ch;
                        pb_period = playback_period;
                        free(accum_buf);
                        accum_buf = malloc(write_batch_frames * stream_frame_bytes);
                        accum_pos = 0;
                        prebuf_max = prebuffer_target_frames;
                        free(prebuf);
                        prebuf = malloc(prebuf_max * stream_frame_bytes);
                        prebuf_collected = 0;
                        need_prebuffer = 1;
                        consecutive_errors = 0;
                        write_count = 0;
                        xrun_count = 0;
                        cap_xrun_count = 0;
                        if (!accum_buf || !prebuf) {
                            fprintf(stderr, "Cannot allocate stream buffers\n");
                            close_pcms();
                            active_card = -1;
                        }
                    } else {
                        fprintf(stderr, "[ACTIVE] card %d configure failed\n", card);
                    }
                } else {
                    fprintf(stderr, "[ACTIVE] card %d sysfs read failed\n", card);
                }
            }
            continue;
        }

        /* ── Active source: poll uevents + capture PCM ───────────── */
        {
            struct pollfd pfds[1 + 8];
            unsigned int ncap = 0;
            int nfds = 1;

            pfds[0].fd = uevent_sock;
            pfds[0].events = POLLIN;
            pfds[0].revents = 0;

            if (pcm_capture) {
                unsigned int cnt = snd_pcm_poll_descriptors_count(pcm_capture);
                if (cnt > 8) cnt = 8;
                if (cnt > 0) {
                    snd_pcm_poll_descriptors(pcm_capture, &pfds[1], (int)cnt);
                    ncap = cnt;
                    nfds += (int)cnt;
                }
            }
            (void)ncap;

            int pr = poll(pfds, (nfds_t)nfds, 50);
            if (pr < 0 && errno != EINTR) {
                /* keep looping; error will be retried */
            }

            /* 1. Process uevents first. */
            if (pfds[0].revents & POLLIN) {
                ssize_t len;
                while ((len = recv(uevent_sock, uevent_buf,
                                   sizeof(uevent_buf) - 1, MSG_DONTWAIT)) > 0) {
                    uevent_buf[len] = '\0';
                    struct uevent_info ev;
                    if (parse_uevent(uevent_buf, (size_t)len, &ev) != 0)
                        continue;

                    if (ev.stream_on == 1 && ev.out_dir) {
                        mark_card_streaming(ev.card, 1);
                        if (ev.card != active_card) {
                            if (active_card >= 0 && card_is_raw(active_card) &&
                                !card_is_raw(ev.card)) {
                                printf("\n[ROUTE] card %d ON ignored (ASIO priority, active %d)\n",
                                       ev.card, active_card);
                                if (pending_switch == ev.card)
                                    pending_switch = -1;
                            } else {
                                printf("\n[ROUTE] card %d ON (was %d) -> switching\n",
                                       ev.card, active_card);
                                pending_switch = ev.card;
                            }
                        } else {
                            need_reconfigure = 1;
                        }
                    } else if (ev.stream_on == -1 && ev.out_dir) {
                        mark_card_streaming(ev.card, 0);
                        if (ev.card == active_card) {
                            printf("\n[ROUTE] card %d STREAM OFF -> stop playback\n",
                                   ev.card);
                            close_pcms();
                            active_card = -1;
                            accum_pos = 0;
                            prebuf_collected = 0;
                            need_prebuffer = 1;
                            int fb = pick_streaming_fallback();
                            if (fb >= 0) {
                                printf("[ROUTE] card %d still streaming -> resume\n", fb);
                                pending_switch = fb;
                            }
                        } else if (pending_switch == ev.card) {
                            pending_switch = -1;
                        }
                    } else if (ev.card == active_card) {
                        /* Rate/format update on the active card. */
                        if (diag)
                            fprintf(stderr,
                                    "[DIAG] active uevent card %d state=%s stream=%d out=%d\n",
                                    ev.card, ev.usb_state, ev.stream_on, ev.out_dir);
                        need_reconfigure = 1;
                    }
                }
            }

            /* 2. Handle source switch requested by event. */
            if (pending_switch >= 0) {
                int card = pending_switch;
                pending_switch = -1;
                if (card < 0 || card >= MAX_STREAM_CARDS || !card_streaming[card]) {
                    /* Requested source went away before the switch completed. */
                    if (active_card >= 0 && card_streaming[active_card])
                        continue;
                    close_pcms();
                    active_card = -1;
                    continue;
                }
                unsigned int rate;
                int fmt, ch;
                close_pcms();
                active_card = -1;
                if (read_card_config(card, &rate, &fmt, &ch) == 0 &&
                    configure_audio(rate, card, (unsigned int)ch, &buffer, &buffer_size, &period_size) == 0) {
                    active_card = card;
                    current_rate = rate;
                    current_format = fmt;
                    current_channels = ch;
                    pb_period = playback_period;
                    free(accum_buf);
                    accum_buf = malloc(write_batch_frames * stream_frame_bytes);
                    accum_pos = 0;
                    prebuf_max = prebuffer_target_frames;
                    free(prebuf);
                    prebuf = malloc(prebuf_max * stream_frame_bytes);
                    prebuf_collected = 0;
                    need_prebuffer = 1;
                    consecutive_errors = 0;
                    write_count = 0;
                    xrun_count = 0;
                    cap_xrun_count = 0;
                    if (!accum_buf || !prebuf) {
                        fprintf(stderr, "Cannot allocate stream buffers\n");
                        close_pcms();
                        active_card = -1;
                    }
                } else {
                    fprintf(stderr, "[ROUTE] card %d configure failed\n", card);
                }
                continue;
            }

            /* 3. Re-read config for active card if rate/format changed. */
            if (need_reconfigure && active_card >= 0) {
                need_reconfigure = 0;
                unsigned int rate;
                int fmt, ch;
                if (read_card_config(active_card, &rate, &fmt, &ch) == 0) {
                    if (diag)
                        fprintf(stderr,
                                "[DIAG] reconfig check card %d current=%u/%d/%d sysfs=%u/%d/%d\n",
                                active_card, current_rate, current_format, current_channels,
                                rate, fmt, ch);
                    if (rate != current_rate || fmt != current_format ||
                        ch != current_channels) {
                        printf("\n[CHANGE] card %d: %u/%d/%d -> %u/%d/%d\n",
                               active_card, current_rate, current_format, current_channels,
                               rate, fmt, ch);
                        if (configure_audio(rate, active_card, (unsigned int)ch, &buffer, &buffer_size,
                                            &period_size) == 0) {
                            current_rate = rate;
                            current_format = fmt;
                            current_channels = ch;
                            pb_period = playback_period;
                            free(accum_buf);
                            accum_buf = malloc(write_batch_frames * stream_frame_bytes);
                            accum_pos = 0;
                            prebuf_max = prebuffer_target_frames;
                            free(prebuf);
                            prebuf = malloc(prebuf_max * stream_frame_bytes);
                            prebuf_collected = 0;
                            need_prebuffer = 1;
                            consecutive_errors = 0;
                            if (!accum_buf || !prebuf) {
                                fprintf(stderr, "Cannot allocate stream buffers\n");
                                close_pcms();
                                active_card = -1;
                            }
                        } else {
                            fprintf(stderr, "[CHANGE] reconfigure failed\n");
                            close_pcms();
                            active_card = -1;
                        }
                        continue;
                    }
                }
                /* Unchanged / non-rate uevent: do not skip an audio read. */
            }

            if (!pcm_capture || !pcm_playback || active_card < 0) {
                close_pcms();
                active_card = -1;
                continue;
            }

            /* 4. Read available frames (non-blocking). */
            snd_pcm_sframes_t frames = router_readi(buffer, period_size);
            if (frames == -EAGAIN || frames == 0)
                continue;

            if (frames < 0) {
                if (frames == -EPIPE) {
                    cap_xrun_count++;
                    fprintf(stderr, "[XRUN] Capture overrun #%lu\n", cap_xrun_count);
                    accum_pos = 0;
                    snd_pcm_prepare(pcm_capture);
                    snd_pcm_start(pcm_capture);
                } else if (frames == -ENODEV || frames == -EBADF) {
                    close_pcms();
                    active_card = -1;
                    accum_pos = 0;
                    prebuf_collected = 0;
                    need_prebuffer = 1;
                    usleep(200000);
                } else {
                    if (diag)
                        fprintf(stderr, "[DIAG] capture error %ld (%s)\n",
                                (long)frames, snd_strerror((int)frames));
                    if (++consecutive_errors >= MAX_CONSECUTIVE_ERRORS) {
                        fprintf(stderr, "[ERROR] Too many capture errors (last=%ld), reopening\n",
                                (long)frames);
                        close_pcms();
                        active_card = -1;
                        consecutive_errors = 0;
                        accum_pos = 0;
                        prebuf_collected = 0;
                        need_prebuffer = 1;
                    }
                }
                continue;
            }

            consecutive_errors = 0;

            /* DSD byte-swap: USB RAW_DATA → ALSA DSD_U32_LE. */
            if (is_current_dsd) {
                uint32_t *w = (uint32_t *)buffer;
                size_t nwords = (size_t)frames * stream_channels;
                for (size_t i = 0; i < nwords; i++)
                    w[i] = BSWAP32(w[i]);
            }

            /* ── Pre-buffer phase ─────────────────────────────────── */
            if (need_prebuffer) {
                snd_pcm_uframes_t room = prebuf_max - prebuf_collected;
                snd_pcm_uframes_t to_copy = (snd_pcm_uframes_t)frames;
                if (to_copy > room) to_copy = room;
                memcpy(prebuf + prebuf_collected * stream_frame_bytes,
                       buffer, to_copy * stream_frame_bytes);
                prebuf_collected += to_copy;

                if (prebuf_collected >= prebuffer_target_frames) {
                    snd_pcm_uframes_t written = 0;
                    while (written + pb_period <= prebuf_collected) {
                        snd_pcm_sframes_t wr = router_writei(
                            prebuf + written * stream_frame_bytes, pb_period);
                        if (wr < 0) {
                            if (wr == -EPIPE) {
                                xrun_count++;
                                fprintf(stderr, "[XRUN] Playback underrun #%lu\n", xrun_count);
                                snd_pcm_prepare(pcm_playback);
                            }
                            break;
                        }
                        written += (snd_pcm_uframes_t)wr;
                    }
                    if (written >= prebuffer_target_frames) {
                        /* mmap_commit() only advances appl_ptr; unlike
                         * snd_pcm_writei() it never starts a PREPARED
                         * playback stream. Start explicitly after prefill. */
                        if (snd_pcm_state(pcm_playback) == SND_PCM_STATE_PREPARED) {
                            int sr = snd_pcm_start(pcm_playback);
                            if (sr < 0)
                                fprintf(stderr, "[ERROR] playback start failed: %s\n",
                                        snd_strerror(sr));
                        }
                        prebuf_collected = 0;
                        accum_pos = 0;
                        need_prebuffer = 0;
                    } else {
                        prebuf_collected = 0;
                        accum_pos = 0;
                        need_prebuffer = 1;
                    }
                }
                continue;
            }

            /* ── Steady state: accumulate to playback period ──────── */
            {
                snd_pcm_uframes_t src_off = 0;
                snd_pcm_uframes_t remaining = (snd_pcm_uframes_t)frames;

                while (remaining > 0) {
                    snd_pcm_uframes_t to_copy = remaining;
                    if (accum_pos + to_copy > write_batch_frames)
                        to_copy = write_batch_frames - accum_pos;
                    memcpy(accum_buf + accum_pos * stream_frame_bytes,
                           buffer + src_off * stream_frame_bytes, to_copy * stream_frame_bytes);
                    accum_pos += to_copy;
                    src_off += to_copy;
                    remaining -= to_copy;

                    if (accum_pos >= write_batch_frames) {
                        snd_pcm_sframes_t wr = router_writei(
                            accum_buf, write_batch_frames);
                        accum_pos = 0;
                        if (wr > 0) {
                            write_count++;
                        } else if (wr == -EPIPE) {
                            xrun_count++;
                            fprintf(stderr, "[XRUN] Playback underrun #%lu at w=%lu\n",
                                    xrun_count, write_count);
                            snd_pcm_prepare(pcm_playback);
                            need_prebuffer = 1;
                            prebuf_collected = 0;
                            break;
                        } else if (wr == -ENODEV || wr == -EBADF) {
                            close_pcms();
                            active_card = -1;
                            accum_pos = 0;
                            prebuf_collected = 0;
                            need_prebuffer = 1;
                            break;
                        }
                    }
                }
            }
        }
    }

    /* ── Cleanup ──────────────────────────────────────────────────── */
    free(accum_buf);
    free(prebuf);
    free(buffer);
    if (uevent_sock >= 0) close(uevent_sock);
    close_pcms();

    printf("\nStopped (w=%lu x=%lu)\n", write_count, xrun_count);
    return 0;
}
