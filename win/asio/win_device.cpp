// SPDX-License-Identifier: GPL-3.0-or-later
#include "device.h"
#include <winusb.h>
#include <setupapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <mmsystem.h>
#include <vector>

namespace {

const ULONG kPcmRates[] = {44100, 48000, 88200, 96000, 176400,
                           192000, 352800, 384000, 705600, 768000};
const ULONG kDsdRates[] = {2822400, 5644800, 11289600, 22579200,
                           3072000, 6144000, 12288000, 24576000};

void setErr(char *err, size_t errLen, const char *fmt, ...)
{
    if (!err || !errLen) return;
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(err, errLen - 1, fmt, ap);
    err[errLen - 1] = 0;
    va_end(ap);
}

int findRateIndex(ULONG rate, const ULONG *list, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (list[i] == rate) return (int)i;
    }
    return -1;
}

double qpcSeconds()
{
    static LONGLONG freq = 0;
    if (!freq) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        freq = f.QuadPart ? f.QuadPart : 1;
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)freq;
}

#pragma pack(push, 1)
struct VendorStatusRaw {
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
#pragma pack(pop)
static_assert(sizeof(VendorStatusRaw) == 32, "vendor status ABI");

class WinUsbPcDevice : public PcDevice {
public:
    WinUsbPcDevice() = default;
    ~WinUsbPcDevice() override { Close(); }

    bool Open(char *err, size_t errLen) override
    {
        if (winusb_) return true;
        openDiag_.clear();

        if (openByGuid(PURECORE_WINUSB_GUID, false))
            return true;

        /* Fallback: some Windows builds register the WinUSB child under the
         * generic USB device interface class instead of the OS descriptor GUID. */
        static const GUID usbDeviceGuid = {
            0xa5dcbf10, 0x6530, 0x11d2,
            {0x90, 0x1f, 0x00, 0xc0, 0x4f, 0xb9, 0x51, 0xed}};
        if (openByGuid(usbDeviceGuid, true))
            return true;

        setErr(err, errLen,
               "PureCore WinUSB interface not found (%ls); check device / reconnect (%s)",
               PURECORE_WINUSB_GUID_STR,
               openDiag_.empty() ? "no details" : openDiag_.c_str());
        return false;
    }

    void Close() override
    {
        stopFeedback();
        if (timePeriodActive_) {
            timeEndPeriod(1);
            timePeriodActive_ = false;
        }
        if (winusb_) {
            if (streaming_) WinUsb_SetCurrentAlternateSetting(winusb_, 0);
            WinUsb_Free(winusb_);
            winusb_ = nullptr;
        }
        if (file_ != INVALID_HANDLE_VALUE) {
            CloseHandle(file_);
            file_ = INVALID_HANDLE_VALUE;
        }
        streaming_ = false;
        outPipe_ = 0;
        inPipe_ = 0;
        path_.clear();
    }

    bool GetCaps(PURECORE_CAPS *caps, char *err, size_t errLen) override
    {
        (void)err;
        (void)errLen;
        if (!caps) return false;
        std::memset(caps, 0, sizeof(*caps));
        caps->abi_version = PURECORE_ABI_VERSION;
        caps->flags = PURECORE_CAP_DSD | PURECORE_CAP_MULTICHANNEL;
        caps->channels = PURECORE_MAX_CHANNELS;
        caps->bytes_per_frame = PURECORE_MAX_CHANNELS * PURECORE_BYTES_PER_SAMPLE;
        caps->num_pcm_rates = (ULONG)(sizeof(kPcmRates) / sizeof(kPcmRates[0]));
        for (ULONG i = 0; i < caps->num_pcm_rates; ++i) caps->pcm_rates[i] = kPcmRates[i];
        caps->num_dsd_rates = (ULONG)(sizeof(kDsdRates) / sizeof(kDsdRates[0]));
        for (ULONG i = 0; i < caps->num_dsd_rates; ++i) caps->dsd_rates[i] = kDsdRates[i];
        caps->max_write_bytes = 4096;
        return true;
    }

    bool OpenStream(const PURECORE_OPEN &open, char *err, size_t errLen) override
    {
        if (!winusb_) {
            setErr(err, errLen, "WinUSB device is not open");
            return false;
        }
        if (streaming_) {
            setErr(err, errLen, "PureCore device is busy with another stream");
            return false;
        }

        int idx;
        ULONG wireRate;
        UCHAR fmt;
        ULONG channels = open.channels ? open.channels : 2;
        if (open.dsd) {
            if (channels != 2) {
                setErr(err, errLen, "DSD supports stereo only (%lu channels requested)",
                       (unsigned long)channels);
                return false;
            }
            idx = findRateIndex(open.sample_rate, kDsdRates,
                                sizeof(kDsdRates) / sizeof(kDsdRates[0]));
            if (idx < 0) {
                setErr(err, errLen, "invalid DSD rate %lu", (unsigned long)open.sample_rate);
                return false;
            }
            wireRate = open.sample_rate / 32;
            fmt = PURECORE_FMT_DSD;
        } else {
            if (channels != 2 && channels != 4 && channels != 6 && channels != 8) {
                setErr(err, errLen, "unsupported PCM channel count %lu",
                       (unsigned long)channels);
                return false;
            }
            if (channels > 2 && open.sample_rate > PURECORE_MULTICH_MAX_RATE) {
                setErr(err, errLen,
                       "%lu-channel PCM is limited to %lu Hz (requested %lu)",
                       (unsigned long)channels,
                       (unsigned long)PURECORE_MULTICH_MAX_RATE,
                       (unsigned long)open.sample_rate);
                return false;
            }
            idx = findRateIndex(open.sample_rate, kPcmRates,
                                sizeof(kPcmRates) / sizeof(kPcmRates[0]));
            if (idx < 0) {
                setErr(err, errLen, "invalid PCM rate %lu", (unsigned long)open.sample_rate);
                return false;
            }
            wireRate = open.sample_rate;
            fmt = PURECORE_FMT_PCM;
        }

        if (channels != 2) {
            WINUSB_SETUP_PACKET chSetup{};
            chSetup.RequestType = 0x41; /* OUT | VENDOR | INTERFACE */
            chSetup.Request = PURECORE_REQ_SET_CHANNELS;
            chSetup.Value = (USHORT)channels;
            chSetup.Index = interfaceNumber_;
            chSetup.Length = 0;
            ULONG chTransferred = 0;
            if (!WinUsb_ControlTransfer(winusb_, chSetup, nullptr, 0,
                                        &chTransferred, nullptr)) {
                setErr(err, errLen,
                       "SET_CHANNELS(%lu) failed (error %lu)",
                       (unsigned long)channels,
                       (unsigned long)GetLastError());
                return false;
            }
        }

        WINUSB_SETUP_PACKET setup{};
        setup.RequestType = 0x41; /* OUT | VENDOR | INTERFACE */
        setup.Request = PURECORE_REQ_SET_FORMAT;
        setup.Value = (USHORT)(((USHORT)fmt << 8) | (USHORT)idx);
        setup.Index = interfaceNumber_;
        setup.Length = 0;
        ULONG transferred = 0;
        if (!WinUsb_ControlTransfer(winusb_, setup, nullptr, 0, &transferred, nullptr)) {
            setErr(err, errLen, "SET_FORMAT control transfer failed (error %lu)",
                   (unsigned long)GetLastError());
            return false;
        }

        if (!WinUsb_SetCurrentAlternateSetting(winusb_, PURECORE_VENDOR_ALT_STREAM)) {
            setErr(err, errLen, "cannot select vendor alt setting 1 (error %lu)",
                   (unsigned long)GetLastError());
            return false;
        }

        outPipe_ = 0;
        inPipe_ = 0;
        for (UCHAR i = 0; i < 8; ++i) {
            WINUSB_PIPE_INFORMATION pipe{};
            if (!WinUsb_QueryPipe(winusb_, PURECORE_VENDOR_ALT_STREAM, i, &pipe)) break;
            if (pipe.PipeType == UsbdPipeTypeBulk) {
                if (pipe.PipeId & 0x80) inPipe_ = pipe.PipeId;
                else outPipe_ = pipe.PipeId;
            }
        }
        if (!outPipe_) {
            setErr(err, errLen, "vendor bulk OUT pipe not found");
            WinUsb_SetCurrentAlternateSetting(winusb_, 0);
            return false;
        }

        /* Keep blocking writes bounded if the gadget stops consuming. */
        ULONG timeout = 500;
        WinUsb_SetPipePolicy(winusb_, outPipe_, PIPE_TRANSFER_TIMEOUT, sizeof(timeout),
                             &timeout);

        deviceRate_ = wireRate;
        dsd_ = open.dsd != 0;
        channels_ = channels;
        bytesPerFrame_ = channels_ * PURECORE_BYTES_PER_SAMPLE;
        framesWritten_ = 0;
        underruns_ = 0;
        overruns_ = 0;
        usbErrors_ = 0;
        startTime_ = qpcSeconds();
        clockFrames_ = 0.0;
        lastClockTime_ = startTime_;
        trimPpm_.store(0);
        phaseNudgeFrames_.store(0);
        queuedFrames_.store(0);
        captureActive_.store(0);
        if (targetFillFrames_.load() == 0)
            targetFillFrames_.store((ULONG)std::max(1024.0, (double)wireRate * 0.005));
        streaming_ = true;
        fbStop_.store(false);
        timeBeginPeriod(1);
        timePeriodActive_ = true;
        fbThread_ = std::thread(&WinUsbPcDevice::feedbackLoop, this);
        return true;
    }

    void SetTargetFill(ULONG frames) override
    {
        if (frames < 512) frames = 512;
        if (frames > 32768) frames = 32768;
        targetFillFrames_.store(frames);
    }

    bool Write(const void *data, ULONG bytes, PURECORE_WRITE_RESULT &result,
               char *err, size_t errLen) override
    {
        result.accepted_bytes = 0;
        result.queued_frames = 0;
        if (!winusb_ || !streaming_ || !outPipe_) {
            setErr(err, errLen, "ASIO stream is not open");
            return false;
        }
        if (!data || (bytes % bytesPerFrame_) != 0) {
            setErr(err, errLen, "invalid write block (%lu bytes, frame=%lu)",
                   (unsigned long)bytes, (unsigned long)bytesPerFrame_);
            return false;
        }
        DWORD written = 0;
        if (!WinUsb_WritePipe(winusb_, outPipe_, const_cast<PUCHAR>(
                                  static_cast<const UCHAR *>(data)),
                              bytes, &written, nullptr)) {
            usbErrors_++;
            setErr(err, errLen, "WinUsb_WritePipe failed (error %lu)",
                   (unsigned long)GetLastError());
            return false;
        }
        if ((written % bytesPerFrame_) != 0) {
            setErr(err, errLen, "short/misaligned bulk write (%lu bytes, frame=%lu)",
                   (unsigned long)written, (unsigned long)bytesPerFrame_);
            return false;
        }
        result.accepted_bytes = written;
        framesWritten_ += written / bytesPerFrame_;
        uint64_t played = playedNow();
        result.queued_frames = captureActive_.load() ? queuedFrames_.load()
            : (ULONG)(framesWritten_ > played ? framesWritten_ - played : 0);
        return true;
    }

    void StopStream() override
    {
        stopFeedback();
        if (timePeriodActive_) {
            timeEndPeriod(1);
            timePeriodActive_ = false;
        }
        if (!winusb_) return;
        if (streaming_) {
            WinUsb_SetCurrentAlternateSetting(winusb_, 0);
            streaming_ = false;
        }
    }

    bool GetStatus(PURECORE_STATUS &status) override
    {
        if (!winusb_) return false;
        status = buildStatus(playedNow());
        return true;
    }

    bool WaitPlayed(ULONG64 target, ULONG timeoutMs, PURECORE_STATUS &status) override
    {
        if (!winusb_ || !streaming_) return false;
        const double deadline = qpcSeconds() + (double)timeoutMs / 1000.0;
        uint64_t played = playedNow();
        while (played < target && streaming_) {
            double now = qpcSeconds();
            if (now >= deadline) break;
            double scale = 1.0 + (double)trimPpm_.load() * 1e-6;
            if (scale < 0.5) scale = 0.5;
            double remainSec = ((double)target - clockFrames_) /
                               ((double)deviceRate_ * scale);
            if (remainSec > 0.002) {
                Sleep(1);
            } else if (remainSec > 0.00015) {
                Sleep(0);
            } else {
                for (int i = 0; i < 32; ++i) YieldProcessor();
            }
            played = playedNow();
        }
        status = buildStatus(played);
        return true;
    }

private:
    static bool containsMi02(const std::wstring &path)
    {
        std::wstring lower = path;
        for (auto &c : lower) {
            if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
        }
        return lower.find(L"vid_1209") != std::wstring::npos &&
               lower.find(L"pid_2468") != std::wstring::npos &&
               lower.find(L"mi_02") != std::wstring::npos;
    }

    bool tryOpenPath(const wchar_t *devicePath)
    {
        HANDLE handle = CreateFileW(devicePath, GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            appendDiag("CreateFile", GetLastError());
            return false;
        }
        WINUSB_INTERFACE_HANDLE wh = nullptr;
        if (!WinUsb_Initialize(handle, &wh) || !wh) {
            appendDiag("WinUsb_Initialize", GetLastError());
            CloseHandle(handle);
            return false;
        }
        USB_INTERFACE_DESCRIPTOR desc{};
        if (!WinUsb_QueryInterfaceSettings(wh, 0, &desc)) {
            appendDiag("WinUsb_QueryInterfaceSettings", GetLastError());
            WinUsb_Free(wh);
            CloseHandle(handle);
            return false;
        }
        file_ = handle;
        winusb_ = wh;
        interfaceNumber_ = desc.bInterfaceNumber;
        path_ = devicePath;
        return true;
    }

    void appendDiag(const char *what, DWORD e)
    {
        if (!openDiag_.empty()) openDiag_ += "; ";
        char buf[160];
        _snprintf(buf, sizeof(buf), "%s err=%lu", what, (unsigned long)e);
        buf[sizeof(buf) - 1] = 0;
        openDiag_ += buf;
    }

    bool openByGuid(const GUID &guid, bool filterMi02)
    {
        DWORD e0 = GetLastError();
        HDEVINFO devs = SetupDiGetClassDevsW(&guid, nullptr, nullptr,
                                             DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (devs == INVALID_HANDLE_VALUE) {
            appendDiag("GetClassDevs", GetLastError());
            return false;
        }
        bool found = false;
        DWORD count = 0;
        for (DWORD index = 0;; ++index) {
            SP_DEVICE_INTERFACE_DATA ifdata{};
            ifdata.cbSize = sizeof(ifdata);
            if (!SetupDiEnumDeviceInterfaces(devs, nullptr, &guid, index, &ifdata)) {
                DWORD e = GetLastError();
                if (e != ERROR_NO_MORE_ITEMS) appendDiag("EnumDeviceInterfaces", e);
                break;
            }
            count++;
            DWORD needed = 0;
            SetupDiGetDeviceInterfaceDetailW(devs, &ifdata, nullptr, 0, &needed, nullptr);
            if (needed == 0) continue;
            std::vector<BYTE> buffer(needed);
            auto *detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA_W>(buffer.data());
            detail->cbSize = sizeof(*detail);
            if (!SetupDiGetDeviceInterfaceDetailW(devs, &ifdata, detail, needed, nullptr,
                                                  nullptr)) {
                appendDiag("GetDeviceInterfaceDetail", GetLastError());
                continue;
            }
            if (filterMi02 && !containsMi02(detail->DevicePath)) continue;
            if (tryOpenPath(detail->DevicePath)) {
                found = true;
                break;
            }
        }
        if (!found) {
            char b[64];
            _snprintf(b, sizeof(b), "interfaces=%lu", (unsigned long)count);
            b[sizeof(b) - 1] = 0;
            if (!openDiag_.empty()) openDiag_ += "; ";
            openDiag_ += b;
        }
        SetupDiDestroyDeviceInfoList(devs);
        (void)e0;
        return found;
    }

    double updateClock(double now)
    {
        double dt = now - lastClockTime_;
        if (dt > 0) {
            lastClockTime_ = now;
            double scale = 1.0 + (double)trimPpm_.load() * 1e-6;
            if (scale < 0.5) scale = 0.5;
            clockFrames_ += dt * (double)deviceRate_ * scale;
        }
        int nudge = phaseNudgeFrames_.exchange(0);
        if (nudge != 0) clockFrames_ += (double)nudge;
        if (clockFrames_ < 0) clockFrames_ = 0;
        return clockFrames_;
    }

    uint64_t playedNow()
    {
        if (!streaming_) return framesWritten_;
        double f = std::floor(updateClock(qpcSeconds()));
        if (f < 0) f = 0;
        uint64_t played = (uint64_t)f;
        if (played > framesWritten_) played = framesWritten_;
        return played;
    }

    void stopFeedback()
    {
        fbStop_.store(true);
        if (fbThread_.joinable()) fbThread_.join();
    }

    bool readVendorStatus(VendorStatusRaw &raw)
    {
        if (!winusb_) return false;
        WINUSB_SETUP_PACKET setup{};
        setup.RequestType = 0xC1; /* IN | VENDOR | INTERFACE */
        setup.Request = PURECORE_REQ_GET_STATUS;
        setup.Value = 0;
        setup.Index = interfaceNumber_;
        setup.Length = (USHORT)sizeof(VendorStatusRaw);
        ULONG transferred = 0;
        std::memset(&raw, 0, sizeof(raw));
        if (!WinUsb_ControlTransfer(winusb_, setup, (PUCHAR)&raw,
                                    (ULONG)sizeof(raw), &transferred, nullptr))
            return false;
        if (transferred < sizeof(raw)) return false;
        return raw.magic == 0x50555245u;
    }

    void feedbackLoop()
    {
        bool haveConsumed = false;
        uint32_t lastRaw = 0;
        double lastTime = qpcSeconds();
        double fillAvg = 0.0;
        bool fillInit = false;
        double rateEst = (double)deviceRate_;
        double phaseRem = 0.0;

        while (!fbStop_.load()) {
            VendorStatusRaw raw{};
            double now = qpcSeconds();
            bool ok = readVendorStatus(raw);
            if (ok) {
                bool active = (raw.state & 2) != 0;
                captureActive_.store(active ? 1 : 0);
                if (active) {
                    double fill = (double)raw.queued_frames;
                    if (!fillInit) {
                        fillAvg = fill;
                        fillInit = true;
                    } else {
                        fillAvg += (fill - fillAvg) * 0.15;
                    }

                    double dt = now - lastTime;
                    if (dt > 0.001) {
                        if (!haveConsumed) {
                            haveConsumed = true;
                            lastRaw = raw.frames_consumed;
                        } else {
                            uint32_t d = raw.frames_consumed - lastRaw;
                            if (d < 0x80000000u) {
                                /* Don't learn the clock rate while the queue is
                                 * starved: consumption is then limited by the
                                 * host, not by the device clock. */
                                if (d > 0 && dt > 0.004 && fillAvg > 256.0) {
                                    double inst = (double)d / dt;
                                    if (inst > (double)deviceRate_ * 0.95 &&
                                        inst < (double)deviceRate_ * 1.05) {
                                        double alpha = dt / 2.0;
                                        if (alpha > 0.25) alpha = 0.25;
                                        rateEst += (inst - rateEst) * alpha;
                                        double ppm = (rateEst / (double)deviceRate_ - 1.0) * 1e6;
                                        if (ppm > 1500.0) ppm = 1500.0;
                                        if (ppm < -1500.0) ppm = -1500.0;
                                        trimPpm_.store((int)std::llround(ppm));
                                    }
                                }
                                lastRaw = raw.frames_consumed;
                            } else {
                                /* ALSA substream reopened/reconfigured */
                                haveConsumed = true;
                                lastRaw = raw.frames_consumed;
                                fillInit = false;
                                rateEst = (double)deviceRate_;
                                trimPpm_.store(0);
                            }
                        }
                    }

                    double target = (double)targetFillFrames_.load();
                    double err = target - fillAvg;
                    double dead = std::max((double)deviceRate_ * 0.0005, 128.0);
                    double nudge = 0.0;
                    if (err > dead) nudge = (err - dead) * 0.15;
                    else if (err < -dead) nudge = (err + dead) * 0.15;
                    double lim = std::max((double)deviceRate_ * 0.001, 512.0);
                    if (nudge > lim) nudge = lim;
                    if (nudge < -lim) nudge = -lim;
                    phaseRem += nudge;
                    int pi = (int)phaseRem;
                    if (pi != 0) {
                        phaseNudgeFrames_.fetch_add(pi);
                        phaseRem -= (double)pi;
                    }
                    queuedFrames_.store((ULONG)(fillAvg < 0 ? 0 : fillAvg));
                } else {
                    captureActive_.store(0);
                    fillInit = false;
                    haveConsumed = false;
                    trimPpm_.store(0);
                    queuedFrames_.store(0);
                    phaseNudgeFrames_.store(0);
                    phaseRem = 0.0;
                    rateEst = (double)deviceRate_;
                }
            }
            lastTime = now;
            Sleep(20);
        }
        trimPpm_.store(0);
        phaseNudgeFrames_.store(0);
    }

    PURECORE_STATUS buildStatus(uint64_t played) const
    {
        PURECORE_STATUS st{};
        st.abi_version = PURECORE_ABI_VERSION;
        st.state = streaming_ ? PURECORE_STATE_RUNNING : PURECORE_STATE_STOPPED;
        st.active_mode = streaming_ ? PURECORE_MODE_ASIO : PURECORE_MODE_NONE;
        st.device_rate = deviceRate_;
        st.dsd = dsd_ ? 1 : 0;
        st.underruns = underruns_;
        st.overruns = overruns_;
        st.usb_errors = usbErrors_;
        st.queued_blocks = 0;
        st.queued_frames = captureActive_.load()
            ? queuedFrames_.load()
            : (ULONG)(framesWritten_ > played ? framesWritten_ - played : 0);
        st.frames_played = played;
        st.frames_submitted = framesWritten_;
        st.driver_version = 0x57494E55ULL; /* 'WINU' */
        return st;
    }

    HANDLE file_ = INVALID_HANDLE_VALUE;
    WINUSB_INTERFACE_HANDLE winusb_ = nullptr;
    UCHAR interfaceNumber_ = 0;
    UCHAR outPipe_ = 0;
    UCHAR inPipe_ = 0;
    bool streaming_ = false;
    bool dsd_ = false;
    ULONG deviceRate_ = 44100;
    ULONG channels_ = 2;
    ULONG bytesPerFrame_ = 2 * PURECORE_BYTES_PER_SAMPLE;
    uint64_t framesWritten_ = 0;
    double startTime_ = 0;
    double clockFrames_ = 0;
    double lastClockTime_ = 0;
    ULONG underruns_ = 0;
    ULONG overruns_ = 0;
    ULONG usbErrors_ = 0;
    std::wstring path_;
    std::string openDiag_;
    std::thread fbThread_;
    std::atomic<bool> fbStop_{false};
    std::atomic<ULONG> targetFillFrames_{0};
    std::atomic<int> trimPpm_{0};
    std::atomic<int> phaseNudgeFrames_{0};
    std::atomic<ULONG> queuedFrames_{0};
    std::atomic<int> captureActive_{0};
    bool timePeriodActive_ = false;
};

} // namespace

PcDevice *CreatePcDevice()
{
    return new WinUsbPcDevice();
}
