// SPDX-License-Identifier: GPL-3.0-or-later
// Simulated PureCore device for PureCoreASIO tests (Wine/Linux or Windows).
// Compile instead of win_device.cpp with -DPURECORE_MOCK into the test DLL.

#include "device.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {
const ULONG kPcm[] = {44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000, 705600, 768000};
const ULONG kDsd[] = {2822400, 5644800, 11289600, 22579200};

void setErr(char *err, size_t n, const char *fmt, ...)
{
    if (!err || !n) return;
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(err, n - 1, fmt, ap);
    err[n - 1] = 0;
    va_end(ap);
}

double nowSeconds()
{
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)f.QuadPart;
}

class MockPcDevice : public PcDevice {
public:
    MockPcDevice() { Reset(); }
    ~MockPcDevice() override {}

    bool Open(char *, size_t) override { return true; }
    void Close() override {}

    bool GetCaps(PURECORE_CAPS *caps, char *, size_t) override
    {
        if (!caps) return false;
        std::memset(caps, 0, sizeof(*caps));
        caps->abi_version = PURECORE_ABI_VERSION;
        caps->flags = PURECORE_CAP_DSD | PURECORE_CAP_MULTICHANNEL;
        caps->channels = PURECORE_MAX_CHANNELS;
        caps->bytes_per_frame = PURECORE_MAX_CHANNELS * PURECORE_BYTES_PER_SAMPLE;
        caps->num_pcm_rates = sizeof(kPcm) / sizeof(kPcm[0]);
        for (size_t i = 0; i < caps->num_pcm_rates; ++i) caps->pcm_rates[i] = kPcm[i];
        caps->num_dsd_rates = sizeof(kDsd) / sizeof(kDsd[0]);
        for (size_t i = 0; i < caps->num_dsd_rates; ++i) caps->dsd_rates[i] = kDsd[i];
        caps->max_write_bytes = 65536;
        return true;
    }

    bool OpenStream(const PURECORE_OPEN &open, char *err, size_t errLen) override
    {
        if (streaming_) {
            setErr(err, errLen, "PureCore device is busy with another stream");
            return false;
        }
        ULONG rate;
        ULONG channels = open.channels ? open.channels : 2;
        if (open.dsd) {
            if (channels != 2) {
                setErr(err, errLen, "DSD supports stereo only");
                return false;
            }
            if (!inList(open.sample_rate, kDsd, sizeof(kDsd) / sizeof(kDsd[0]))) {
                setErr(err, errLen, "invalid DSD rate %lu", (unsigned long)open.sample_rate);
                return false;
            }
            rate = open.sample_rate / 32;
        } else {
            if (channels != 2 && channels != 4 && channels != 6 && channels != 8) {
                setErr(err, errLen, "unsupported PCM channel count %lu",
                       (unsigned long)channels);
                return false;
            }
            if (channels > 2 && open.sample_rate > PURECORE_MULTICH_MAX_RATE) {
                setErr(err, errLen, "multichannel PCM limited to %lu Hz",
                       (unsigned long)PURECORE_MULTICH_MAX_RATE);
                return false;
            }
            if (!inList(open.sample_rate, kPcm, sizeof(kPcm) / sizeof(kPcm[0]))) {
                setErr(err, errLen, "invalid PCM rate %lu", (unsigned long)open.sample_rate);
                return false;
            }
            rate = open.sample_rate;
        }
        Reset();
        deviceRate_ = rate;
        dsd_ = open.dsd != 0;
        channels_ = channels;
        bytesPerFrame_ = channels_ * PURECORE_BYTES_PER_SAMPLE;
        streaming_ = true;
        startTime_ = nowSeconds();
        return true;
    }

    bool Write(const void *data, ULONG bytes, PURECORE_WRITE_RESULT &result,
               char *, size_t) override
    {
        result.accepted_bytes = 0;
        result.queued_frames = 0;
        Advance();
        if (!streaming_ || !data || bytes == 0 || (bytes % bytesPerFrame_) != 0) return false;
        if (queuedBytes_ + bytes > 512 * 1024) {
            status_.overruns++;
            return true;
        }
        queuedBytes_ += bytes;
        submittedFrames_ += bytes / bytesPerFrame_;
        result.accepted_bytes = bytes;
        result.queued_frames = (ULONG)(submittedFrames_ - consumedFrames_);
        return true;
    }

    void StopStream() override
    {
        streaming_ = false;
        Advance();
    }

    bool GetStatus(PURECORE_STATUS &status) override
    {
        Advance();
        status = BuildStatus();
        return true;
    }

    bool WaitPlayed(ULONG64 target, ULONG timeoutMs, PURECORE_STATUS &status) override
    {
        double end = nowSeconds() + timeoutMs / 1000.0;
        for (;;) {
            Advance();
            if (consumedFrames_ >= (double)target || !streaming_) break;
            if (nowSeconds() >= end) break;
            Sleep(1);
        }
        status = BuildStatus();
        return true;
    }

private:
    static bool inList(ULONG v, const ULONG *list, size_t n)
    {
        for (size_t i = 0; i < n; ++i) if (list[i] == v) return true;
        return false;
    }

    void Reset()
    {
        status_ = {};
        status_.abi_version = PURECORE_ABI_VERSION;
        queueBytes_ = 0;
        queuedBytes_ = 0;
        submittedFrames_ = 0;
        consumedFrames_ = 0;
        deviceRate_ = 44100;
        dsd_ = false;
        channels_ = 2;
        bytesPerFrame_ = 2 * PURECORE_BYTES_PER_SAMPLE;
        startTime_ = nowSeconds();
        lastWall_ = startTime_;
    }

    void Advance()
    {
        if (!streaming_) return;
        double now = nowSeconds();
        double dt = now - lastWall_;
        if (dt < 0) dt = 0;
        lastWall_ = now;
        double want = dt * (double)deviceRate_;
        double allowed = submittedFrames_ - consumedFrames_;
        if (allowed < 0) allowed = 0;
        double step = want < allowed ? want : allowed;
        consumedFrames_ += step;
        if (step + 0.5 < want) {
            // device would have starved; count per ~ms of deficit
            status_.underruns += (ULONG)((want - step) / (deviceRate_ / 1000.0 + 1.0)) + 1;
        }
        queuedBytes_ = (ULONG)((submittedFrames_ - consumedFrames_) *
                               (double)bytesPerFrame_);
    }

    PURECORE_STATUS BuildStatus()
    {
        PURECORE_STATUS st = status_;
        st.state = streaming_ ? PURECORE_STATE_RUNNING : PURECORE_STATE_STOPPED;
        st.active_mode = streaming_ ? PURECORE_MODE_ASIO : PURECORE_MODE_NONE;
        st.device_rate = deviceRate_;
        st.dsd = dsd_ ? 1 : 0;
        st.queued_blocks = 0;
        st.queued_frames = (ULONG)(submittedFrames_ - consumedFrames_);
        st.frames_played = (ULONG64)consumedFrames_;
        st.frames_submitted = (ULONG64)submittedFrames_;
        st.driver_version = 0x4D4F434BULL; // 'MOCK'
        return st;
    }

    PURECORE_STATUS status_{};
    bool streaming_ = false;
    bool dsd_ = false;
    ULONG deviceRate_ = 44100;
    ULONG channels_ = 2;
    ULONG bytesPerFrame_ = 2 * PURECORE_BYTES_PER_SAMPLE;
    ULONG queueBytes_ = 0;
    ULONG queuedBytes_ = 0;
    double submittedFrames_ = 0;
    double consumedFrames_ = 0;
    double startTime_ = 0;
    double lastWall_ = 0;
};
} // namespace

PcDevice *CreatePcDevice()
{
    return new MockPcDevice();
}
