// SPDX-License-Identifier: GPL-3.0-or-later
#include "purecore_asio.h"
#include "dsd_pack.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <objbase.h>
#include <shellapi.h>

extern HINSTANCE g_hModule;
extern const GUID CLSID_PureCoreAsio;

namespace {
const ULONG kPcmRates[] = {44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000, 705600, 768000};
const ULONG kDsdRates[] = {2822400, 5644800, 11289600, 22579200,
                           3072000, 6144000, 12288000, 24576000};



bool rateInList(ULONG r, const ULONG *list, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (list[i] == r) return true;
    }
    return false;
}
} // namespace

PureCoreAsio::PureCoreAsio()
{
    wchar_t path[MAX_PATH] = {};
    if (g_hModule && GetModuleFileNameW(g_hModule, path, (DWORD)(sizeof(path) / sizeof(path[0]))) > 0) {
        dllPath_ = path;
    }
    lastError_ = "PureCore ASIO ready";
}

PureCoreAsio::~PureCoreAsio()
{
    stop();
    publishTelemetry();
    disposeBuffers();
    if (device_) {
        device_->Close();
        delete device_;
        device_ = nullptr;
    }
}

HRESULT STDMETHODCALLTYPE PureCoreAsio::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, CLSID_PureCoreAsio)) {
        *ppv = static_cast<IASIO *>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE PureCoreAsio::AddRef()
{
    return (ULONG)InterlockedIncrement(&refCount_);
}

ULONG STDMETHODCALLTYPE PureCoreAsio::Release()
{
    LONG n = InterlockedDecrement(&refCount_);
    if (n == 0) delete this;
    return (ULONG)n;
}

void PureCoreAsio::setError(const std::string &text)
{
    std::lock_guard<std::mutex> lock(stateMutex_);
    lastError_ = text;
    log(text);
}

void PureCoreAsio::log(const std::string &text)
{
    wchar_t appdata[MAX_PATH] = {};
    std::wstring dir = moduleDir();
    if (GetEnvironmentVariableW(L"APPDATA", appdata, (DWORD)(sizeof(appdata) / sizeof(appdata[0]))) > 0) {
        dir = std::wstring(appdata) + L"\\PureCore";
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    const std::wstring path = dir + L"\\PureCoreAsio.log";
    FILE *f = _wfopen(path.c_str(), L"a");
    if (!f) return;
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    tm local{};
    localtime_s(&local, &t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d  %s\n", local.tm_year + 1900,
            local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec,
            text.c_str());
    fclose(f);
}

ASIOBool PureCoreAsio::init(void *sysRef)
{
    UNREFERENCED_PARAMETER(sysRef);
    if (initialized_) return ASIOTrue;
    initialized_ = true;
    if (!device_) device_ = CreatePcDevice();
    if (!device_) {
        setError("Cannot create PureCore device transport");
        return ASIOFalse;
    }
    setError("PureCore ASIO initialized");
    publishTelemetry();
    return ASIOTrue;
}

void PureCoreAsio::getDriverName(char *name)
{
    if (!name) return;
    std::strncpy(name, "PureCore ASIO", 32);
    name[31] = 0;
}

ASIOInt32 PureCoreAsio::getDriverVersion()
{
    return 0x00010000L;
}

void PureCoreAsio::getErrorMessage(char *string)
{
    if (!string) return;
    std::lock_guard<std::mutex> lock(stateMutex_);
    std::strncpy(string, lastError_.c_str(), 124);
    string[124] = 0;
}

ASIOError PureCoreAsio::getChannels(ASIOInt32 *numInputChannels, ASIOInt32 *numOutputChannels)
{
    if (numInputChannels) *numInputChannels = 0;
    if (numOutputChannels) *numOutputChannels = PURECORE_MAX_CHANNELS;
    return ASE_OK;
}

ASIOError PureCoreAsio::getLatencies(ASIOInt32 *inputLatency, ASIOInt32 *outputLatency)
{
    if (inputLatency) *inputLatency = 0;
    if (outputLatency) *outputLatency = bufferSize_ > 0 ? bufferSize_ : 512;
    return ASE_OK;
}

ASIOError PureCoreAsio::getBufferSize(ASIOInt32 *minSize, ASIOInt32 *maxSize, ASIOInt32 *preferredSize,
                                      ASIOInt32 *granularity)
{
    if (!minSize || !maxSize || !preferredSize || !granularity) return ASE_InvalidParameter;
    const bool dsd = dsdMode();
    *minSize = 64;
    *maxSize = dsd ? 131072 : 8192;
    *granularity = dsd ? 32 : 8;

    double rate = sampleRate_ > 0 ? sampleRate_ : 44100.0;
    double target;
    if (dsd) {
        const double bitRate = isDsdRate(rate) ? rate : rate * 64.0;
        target = bitRate / 1000.0; // 1 ms of DSD bits
    } else {
        target = rate * 0.010; // 10 ms of PCM frames
    }
    long pref = (long)std::llround(target);
    if (dsd) {
        pref = (pref + 31) & ~31L;
        pref = std::clamp(pref, 1024L, 65536L);
    } else {
        pref = (pref + 7) & ~7L;
        pref = std::clamp(pref, 256L, 2048L);
    }
    *preferredSize = pref;
    log("getBufferSize: rate=" + std::to_string((long long)std::llround(rate)) +
        " dsd=" + (dsd ? "1" : "0") +
        " min=" + std::to_string(*minSize) +
        " max=" + std::to_string(*maxSize) +
        " preferred=" + std::to_string(pref) +
        " gran=" + std::to_string(*granularity));
    return ASE_OK;
}

ASIOError PureCoreAsio::canSampleRate(ASIOSampleRate sampleRate)
{
    const ULONG r = (ULONG)std::llround(sampleRate);
    if (rateInList(r, kPcmRates, sizeof(kPcmRates) / sizeof(kPcmRates[0])) ||
        rateInList(r, kDsdRates, sizeof(kDsdRates) / sizeof(kDsdRates[0]))) {
        return ASE_OK;
    }
    return ASE_NoClock;
}

ASIOError PureCoreAsio::getSampleRate(ASIOSampleRate *sampleRate)
{
    if (!sampleRate) return ASE_InvalidParameter;
    *sampleRate = sampleRate_;
    return ASE_OK;
}

ASIOError PureCoreAsio::setSampleRate(ASIOSampleRate sampleRate)
{
    if (canSampleRate(sampleRate) != ASE_OK) return ASE_NoClock;
    if (running_.load()) {
        log("setSampleRate while running: stopping old stream");
        stop();
    }
    sampleRate_ = sampleRate;
    ioFormat_ = isDsdRate(sampleRate) ? kASIODSDFormat : kASIOPCMFormat;
    log("setSampleRate: rate=" + std::to_string((long long)std::llround(sampleRate)) +
        " mode=" + (isDsdRate(sampleRate) ? "DSD" : "PCM"));
    publishTelemetry();
    return ASE_OK;
}

ASIOError PureCoreAsio::getClockSources(ASIOClockSource *clocks, ASIOInt32 *numSources)
{
    if (!numSources) return ASE_InvalidParameter;
    if (*numSources <= 0) {
        *numSources = 1;
        return ASE_OK;
    }
    if (!clocks) return ASE_InvalidParameter;
    clocks[0].index = 0;
    clocks[0].associatedChannel = -1;
    clocks[0].associatedGroup = -1;
    clocks[0].isCurrentSource = ASIOTrue;
    std::strncpy(clocks[0].name, "Internal", sizeof(clocks[0].name));
    clocks[0].name[sizeof(clocks[0].name) - 1] = 0;
    *numSources = 1;
    return ASE_OK;
}

ASIOError PureCoreAsio::setClockSource(ASIOInt32 reference)
{
    return reference == 0 ? ASE_OK : ASE_InvalidParameter;
}

ASIOError PureCoreAsio::getSamplePosition(ASIOSamples *sPos, ASIOTimeStamp *tStamp)
{
    if (!sPos) return ASE_InvalidParameter;
    const uint64_t pos = samplePosition_.load();
    sPos->hi = (unsigned long)(pos >> 32);
    sPos->lo = (unsigned long)(pos & 0xffffffffULL);
    if (tStamp) {
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
#if NATIVE_INT64
        *tStamp = (ASIOTimeStamp)ns;
#else
        tStamp->hi = (unsigned long)((uint64_t)ns >> 32);
        tStamp->lo = (unsigned long)((uint64_t)ns & 0xffffffffULL);
#endif
    }
    return ASE_OK;
}

ASIOError PureCoreAsio::getChannelInfo(ASIOChannelInfo *info)
{
    if (!info) return ASE_InvalidParameter;
    if (info->isInput) return ASE_NotPresent;
    if (info->channel < 0 || info->channel >= PURECORE_MAX_CHANNELS)
        return ASE_InvalidParameter;

    info->isActive = prepared_ ? ASIOTrue : ASIOFalse;
    info->channelGroup = 0;
    info->type = sampleTypeForRate(sampleRate_);
    if (info->channel == 0)
        std::strncpy(info->name, "PureCore Left", sizeof(info->name));
    else if (info->channel == 1)
        std::strncpy(info->name, "PureCore Right", sizeof(info->name));
    else
        std::snprintf(info->name, sizeof(info->name), "PureCore Out %d", info->channel + 1);
    info->name[sizeof(info->name) - 1] = 0;
    return ASE_OK;
}

ASIOError PureCoreAsio::createBuffers(ASIOBufferInfo *bufferInfos, ASIOInt32 numChannels, ASIOInt32 bufferSize,
                                      ASIOCallbacks *callbacks)
{
    log("createBuffers: request channels=" + std::to_string(numChannels) +
        " buffer=" + std::to_string(bufferSize) +
        " rate=" + std::to_string((long long)std::llround(sampleRate_)));
    if (!bufferInfos || !callbacks || numChannels <= 0) return ASE_InvalidParameter;
    if (running_.load() || prepared_) {
        log("createBuffers while active: stopping/disposing old stream");
        if (running_.load()) stop();
        if (prepared_) disposeBuffers();
    }
    if (numChannels > PURECORE_MAX_CHANNELS) {
        setError("too many ASIO output channels");
        return ASE_InvalidParameter;
    }
    const bool dsd = dsdMode();
    int maxChannel = -1;
    bool seen[PURECORE_MAX_CHANNELS] = {};
    for (long i = 0; i < numChannels; ++i) {
        if (bufferInfos[i].isInput) {
            setError("PureCore has no input channels");
            return ASE_InvalidParameter;
        }
        const long ch = bufferInfos[i].channelNum;
        if (ch < 0 || ch >= PURECORE_MAX_CHANNELS || seen[ch]) {
            setError("invalid or duplicate ASIO output channel");
            return ASE_InvalidParameter;
        }
        seen[ch] = true;
        if (ch > maxChannel) maxChannel = (int)ch;
    }
    int wire = 2;
    if (maxChannel >= 7) wire = 8;
    else if (maxChannel >= 5) wire = 6;
    else if (maxChannel >= 3) wire = 4;
    if (!dsd && wire > 2 && sampleRate_ > PURECORE_MULTICH_MAX_RATE) {
        /* Some hosts (Roon) open every ASIO channel the driver advertises even
         * for a 2.0 layout. Above 384 kHz the hardware/firmware path is
         * stereo-only, so keep all host buffers alive but transmit L/R only. */
        log("createBuffers: rate=" + std::to_string((long long)std::llround(sampleRate_)) +
            " > " + std::to_string((long long)PURECORE_MULTICH_MAX_RATE) +
            " kHz, host channels=" + std::to_string(numChannels) +
            " -> streaming stereo L/R only (extra channels ignored)");
        wire = 2;
    }
    const long maxSize = dsd ? 131072 : 8192;
    if (bufferSize < 64 || bufferSize > maxSize || (bufferSize % 8) != 0) {
        setError("invalid ASIO buffer size: " + std::to_string(bufferSize) +
                 " (range 64.." + std::to_string(maxSize) + ", granularity 8)");
        return ASE_InvalidMode;
    }
    if (dsd && (bufferSize % 32) != 0) {
        setError("DSD buffer size must be a multiple of 32 bits");
        return ASE_InvalidMode;
    }
    return allocateBuffers(bufferInfos, numChannels, bufferSize, callbacks) ? ASE_OK
                                                                           : ASE_InvalidParameter;
}

bool PureCoreAsio::allocateBuffers(ASIOBufferInfo *bufferInfos, ASIOInt32 numChannels, ASIOInt32 bufferSize,
                                   ASIOCallbacks *callbacks)
{
    if (!bufferInfos || !callbacks || numChannels <= 0 ||
        numChannels > PURECORE_MAX_CHANNELS)
        return false;
    const bool dsd = dsdMode();
    bool seen[PURECORE_MAX_CHANNELS] = {};
    int maxChannel = -1;
    for (long i = 0; i < numChannels; ++i) {
        if (bufferInfos[i].isInput) return false;
        const long ch = bufferInfos[i].channelNum;
        if (ch < 0 || ch >= PURECORE_MAX_CHANNELS || seen[ch]) return false;
        seen[ch] = true;
        if (ch > maxChannel) maxChannel = (int)ch;
    }
    int wire = 2;
    if (!dsd) {
        if (maxChannel >= 7) wire = 8;
        else if (maxChannel >= 5) wire = 6;
        else if (maxChannel >= 3) wire = 4;
        if (wire > 2 && sampleRate_ > PURECORE_MULTICH_MAX_RATE) {
            log("allocateBuffers: high-rate stereo-only path, ignoring extra host channels");
            wire = 2;
        }
    }

    outputs_.clear();
    for (long i = 0; i < numChannels; ++i) {
        OutChannel ch;
        ch.channelNum = bufferInfos[i].channelNum;
        const size_t bytes = dsd ? (size_t)bufferSize / 8 : (size_t)bufferSize * 4;
        ch.buffer[0].assign(bytes, 0);
        ch.buffer[1].assign(bytes, 0);
        bufferInfos[i].buffers[0] = ch.buffer[0].data();
        bufferInfos[i].buffers[1] = ch.buffer[1].data();
        outputs_.push_back(std::move(ch));
    }
    std::sort(outputs_.begin(), outputs_.end(),
              [](const OutChannel &a, const OutChannel &b) { return a.channelNum < b.channelNum; });
    if (outputs_.empty()) return false;
    if (dsd && (bufferSize % 32) != 0) return false;

    wireChannels_ = (unsigned int)wire;
    bufferSize_ = bufferSize;
    allocatedBufferSize_ = bufferSize;
    allocatedDsd_ = dsd;
    hostBufferInfos_ = bufferInfos;
    hostNumChannels_ = numChannels;
    callbacks_ = callbacks;
    prepared_ = true;
    return true;
}

ASIOError PureCoreAsio::disposeBuffers()
{
    if (running_.load()) stop();
    outputs_.clear();
    callbacks_ = nullptr;
    hostBufferInfos_ = nullptr;
    hostNumChannels_ = 0;
    bufferSize_ = 0;
    allocatedBufferSize_ = 0;
    allocatedDsd_ = false;
    wireChannels_ = 2;
    prepared_ = false;
    publishTelemetry();
    return ASE_OK;
}

ASIOError PureCoreAsio::start()
{
    if (!prepared_) return ASE_InvalidMode;
    if (running_.load()) return ASE_OK;
    if (outputs_.empty() || !device_) return ASE_NotPresent;

    const bool dsd = dsdMode();
    ASIOSampleRate rateForDevice = sampleRate_;
    if (dsd) {
        rateForDevice = isDsdRate(sampleRate_) ? sampleRate_ : sampleRate_ * 64.0;
        if (!rateInList((ULONG)std::llround(rateForDevice), kDsdRates,
                        sizeof(kDsdRates) / sizeof(kDsdRates[0]))) {
            setError("DSD mode requires a DSD sample rate (2.8224/5.6448/11.2896/22.5792 MHz)");
            return ASE_InvalidMode;
        }
    } else {
        if (!rateInList((ULONG)std::llround(rateForDevice), kPcmRates,
                        sizeof(kPcmRates) / sizeof(kPcmRates[0]))) {
            setError("Unsupported PCM sample rate");
            return ASE_InvalidMode;
        }
        if (wireChannels_ > 2 && rateForDevice > PURECORE_MULTICH_MAX_RATE) {
            setError("multichannel PCM is limited to 384 kHz");
            return ASE_InvalidMode;
        }
    }

    if (prepared_ && hostBufferInfos_ &&
        (allocatedDsd_ != dsd || allocatedBufferSize_ != bufferSize_)) {
        log("start: buffer layout changed, reallocating");
        if (!allocateBuffers(hostBufferInfos_, hostNumChannels_, bufferSize_, callbacks_)) {
            setError("start failed: cannot reallocate ASIO buffers");
            return ASE_InvalidMode;
        }
    }

    log("start: rate=" + std::to_string((long long)std::llround(rateForDevice)) +
        " asio_rate=" + std::to_string((long long)std::llround(sampleRate_)) +
        " buffer=" + std::to_string(bufferSize_) +
        " channels=" + std::to_string(wireChannels_) +
        " dsd=" + (dsd ? "1" : "0") +
        " mode=" + (dsd ? "DSD_LSB1->MSB1 WinUSB" : "PCM_S32LE WinUSB"));

    char err[256] = {};
    if (!device_->Open(err, sizeof(err))) {
        setError(std::string("start failed: ") + err);
        return ASE_NotPresent;
    }
    if (!device_->GetCaps(&caps_, err, sizeof(err))) {
        setError(std::string("start failed: ") + err);
        device_->Close();
        return ASE_HWMalfunction;
    }
    haveCaps_ = true;
    if (caps_.abi_version != PURECORE_ABI_VERSION) {
        setError("start failed: ABI version mismatch with PureCoreAudio.sys");
        device_->Close();
        return ASE_HWMalfunction;
    }

    PURECORE_OPEN open{};
    open.abi_version = PURECORE_ABI_VERSION;
    open.sample_rate = (ULONG)std::llround(rateForDevice);
    open.dsd = dsd ? 1 : 0;
    open.channels = dsd ? 2 : wireChannels_;
    if (!device_->OpenStream(open, err, sizeof(err))) {
        setError(std::string("start failed: ") + err);
        device_->Close();
        return ASE_HWMalfunction;
    }

    samplePosition_.store(0);
    queueOverruns_.store(0);
    blocksSent_.store(0);
    runFlag_.store(true);
    running_.store(true);
    publishTelemetry();
    launchUtility(L"--tray");
    timerThread_ = std::thread(&PureCoreAsio::timerLoop, this);
    log("start: stream opened");
    return ASE_OK;
}

ASIOError PureCoreAsio::stop()
{
    if (!running_.exchange(false)) {
        if (device_) device_->Close();
        return ASE_OK;
    }
    log("stop requested");
    runFlag_.store(false);
    if (timerThread_.joinable()) timerThread_.join();
    if (device_) {
        device_->StopStream();
        device_->Close();
    }
    publishTelemetry();
    return ASE_OK;
}

ASIOError PureCoreAsio::controlPanel()
{
    publishTelemetry();
    log("controlPanel: launching PureCoreCPL.exe");
    if (!launchUtility(L"--panel")) {
        log("controlPanel: PureCoreCPL.exe not found next to PureCoreASIO.dll");
        return ASE_NotPresent;
    }
    return ASE_OK;
}

ASIOError PureCoreAsio::future(ASIOInt32 selector, void *opt)
{
    switch (selector) {
        case kAsioSetIoFormat: {
            auto *fmt = static_cast<ASIOIoFormat *>(opt);
            if (!fmt) return ASE_InvalidParameter;
            if (fmt->FormatType == kASIOPCMFormat || fmt->FormatType == kASIODSDFormat) {
                if (running_.load()) {
                    log("SetIoFormat while running: stopping old stream");
                    stop();
                }
                ioFormat_ = fmt->FormatType;
                return ASE_SUCCESS;
            }
            fmt->FormatType = kASIOFormatInvalid;
            return ASE_InvalidParameter;
        }
        case kAsioGetIoFormat: {
            auto *fmt = static_cast<ASIOIoFormat *>(opt);
            if (!fmt) return ASE_InvalidParameter;
            fmt->FormatType = ioFormat_;
            return ASE_SUCCESS;
        }
        case kAsioCanDoIoFormat: {
            auto *fmt = static_cast<ASIOIoFormat *>(opt);
            if (!fmt) return ASE_InvalidParameter;
            if (fmt->FormatType == kASIOPCMFormat || fmt->FormatType == kASIODSDFormat) {
                return ASE_SUCCESS;
            }
            fmt->FormatType = kASIOFormatInvalid;
            return ASE_InvalidParameter;
        }
        case kAsioCanReportOverload:
            return ASE_SUCCESS;
        default:
            return ASE_InvalidParameter;
    }
}

ASIOError PureCoreAsio::outputReady()
{
    return ASE_NotPresent;
}

bool PureCoreAsio::isDsdRate(ASIOSampleRate rate) const
{
    const ULONG r = (ULONG)std::llround(rate);
    return rateInList(r, kDsdRates, sizeof(kDsdRates) / sizeof(kDsdRates[0]));
}

bool PureCoreAsio::dsdMode() const
{
    return isDsdRate(sampleRate_) || ioFormat_ == kASIODSDFormat;
}

ASIOSampleRate PureCoreAsio::effectiveBitRate() const
{
    return isDsdRate(sampleRate_) ? sampleRate_ : sampleRate_ * 64.0;
}

ASIOSampleType PureCoreAsio::sampleTypeForRate(ASIOSampleRate rate) const
{
    if (isDsdRate(rate) || ioFormat_ == kASIODSDFormat) return ASIOSTDSDInt8LSB1;
    return ASIOSTInt32LSB;
}

size_t PureCoreAsio::bytesPerChannel() const
{
    if (dsdMode()) return (size_t)bufferSize_ / 8;
    return (size_t)bufferSize_ * 4;
}

void PureCoreAsio::interleave(const int index, std::vector<uint8_t> &out) const
{
    if (dsdMode()) {
        const OutChannel *srcCh[2] = {nullptr, nullptr};
        for (const auto &o : outputs_) {
            if (o.channelNum == 0) srcCh[0] = &o;
            else if (o.channelNum == 1) srcCh[1] = &o;
        }
        const long bytesPerCh = bufferSize_ / 8;
        const long words = bufferSize_ / 32;
        out.resize((size_t)words * 8);
        const uint8_t zeros[4] = {0, 0, 0, 0};
        for (long w = 0; w < words; ++w) {
            const size_t off = (size_t)w * 4;
            const uint8_t *lp = (srcCh[0] && off + 4 <= (size_t)bytesPerCh)
                                    ? srcCh[0]->buffer[index].data() + off
                                    : zeros;
            const uint8_t *rp = (srcCh[1] && off + 4 <= (size_t)bytesPerCh)
                                    ? srcCh[1]->buffer[index].data() + off
                                    : zeros;
            PcPackDsdStereoWord(lp, rp, out.data() + (size_t)w * 8);
        }
        return;
    }

    const size_t wire = wireChannels_;
    out.assign((size_t)bufferSize_ * wire * 4, 0);
    for (const auto &o : outputs_) {
        if (o.channelNum < 0 || (size_t)o.channelNum >= wire) continue;
        for (long f = 0; f < bufferSize_; ++f) {
            uint8_t *dst = out.data() +
                           (((size_t)f * wire + (size_t)o.channelNum) * 4);
            std::memcpy(dst, o.buffer[index].data() + (size_t)f * 4, 4);
        }
    }
}

void PureCoreAsio::timerLoop()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    const bool dsd = dsdMode();
    const long wireFramesPerBlock = dsd ? bufferSize_ / 32 : bufferSize_;
    const double wireRate = dsd ? sampleRate_ / 32.0 : sampleRate_;
    ULONG maxWrite = (haveCaps_ && caps_.max_write_bytes) ? caps_.max_write_bytes : 65536;
    {
        const ULONG frameBytes = dsd ? 8u : wireChannels_ * 4u;
        if (maxWrite < frameBytes) maxWrite = frameBytes;
        maxWrite -= maxWrite % frameBytes;
        if (maxWrite < frameBytes) maxWrite = frameBytes;
    }
    uint64_t leadBlocks = 2;
    {
        /* Keep about 5 ms of audio buffered in the gadget capture ring; the
         * WinUSB transport trims/nudges its pacing from GET_STATUS telemetry. */
        double blocks = std::ceil(wireRate * 0.005 / (double)wireFramesPerBlock);
        if (blocks < 2) blocks = 2;
        if (blocks > 64) blocks = 64;
        leadBlocks = (uint64_t)blocks;
        const ULONG targetFill = (ULONG)(leadBlocks * (uint64_t)wireFramesPerBlock);
        targetFillFrames_.store(targetFill);
        if (device_) device_->SetTargetFill(targetFill);
        log("pacing: lead_blocks=" + std::to_string(leadBlocks) +
            " target_fill=" + std::to_string(leadBlocks * (uint64_t)wireFramesPerBlock));
    }
    int index = 0;
    uint64_t lastTelemetryTick = GetTickCount64();
    uint64_t nextSamplePos = 0;
    uint64_t blocksSubmitted = 0;
    uint64_t underrunLogs = 0;
    uint64_t waitTimeouts = 0;
    std::vector<uint8_t> block;

    auto sendOneBlock = [&]() -> bool {
        samplePosition_.store(nextSamplePos);
        if (callbacks_ && callbacks_->bufferSwitch) {
            callbacks_->bufferSwitch(index, ASIOFalse);
        }
        if (!runFlag_.load()) return false;
        interleave(index, block);

        size_t offset = 0;
        bool ok = true;
        while (offset < block.size() && runFlag_.load()) {
            size_t chunk = block.size() - offset;
            if (chunk > maxWrite) chunk = maxWrite;
            PURECORE_WRITE_RESULT result{};
            char err[256] = {};
            if (!device_->Write(block.data() + offset, (ULONG)chunk, result, err, sizeof(err))) {
                setError(std::string("write failed: ") + err);
                ok = false;
                break;
            }
            if (result.accepted_bytes == 0) {
                const uint64_t n = queueOverruns_.fetch_add(1) + 1;
                if (n == 1 || (n % 100) == 0) {
                    log("queue overrun: dropped ASIO block, total=" + std::to_string(n));
                }
                ok = false;
                break;
            }
            offset += result.accepted_bytes;
        }
        if (ok) blocksSent_.fetch_add(1);
        nextSamplePos += (uint64_t)bufferSize_;
        blocksSubmitted++;
        index ^= 1;
        return ok;
    };

    /* Prefill leadBlocks so the USB engine starts with the target buffer. */
    for (uint64_t i = 0; i < leadBlocks && runFlag_.load(); ++i) {
        sendOneBlock();
    }

    while (runFlag_.load()) {
        const uint64_t needBlocks = (blocksSubmitted + 1 > leadBlocks)
                                        ? (blocksSubmitted + 1 - leadBlocks)
                                        : 0;
        const uint64_t target = needBlocks * (uint64_t)wireFramesPerBlock;
        PURECORE_STATUS st{};
        if (!device_->WaitPlayed(target, 50, st)) {
            log("waitPlayed failed; stopping ASIO thread");
            break;
        }
        if (st.state == PURECORE_STATE_STOPPED) {
            log("driver reported stream stopped; leaving ASIO thread");
            break;
        }
        const uint64_t nowTick = GetTickCount64();
        if (nowTick - lastTelemetryTick >= 50) {
            lastTelemetryTick = nowTick;
            publishTelemetry(&st);
        }
        if (st.underruns > 0 && underrunLogs < 5) {
            log("device underruns=" + std::to_string(st.underruns) +
                " usb_errors=" + std::to_string(st.usb_errors));
            underrunLogs++;
        }
        if (!runFlag_.load()) break;
        if (st.frames_played < target) {
            const uint64_t n = ++waitTimeouts;
            if (n == 1 || (n % 200) == 0) {
                log("waitPlayed timeout: frames_played=" + std::to_string(st.frames_played) +
                    " target=" + std::to_string(target) + " queued=" +
                    std::to_string(st.queued_frames) + " usb_errors=" +
                    std::to_string(st.usb_errors));
            }
            Sleep(1);
            continue;
        }
        waitTimeouts = 0;
        sendOneBlock();
    }

    log("stop: blocks_sent=" + std::to_string(blocksSent_.load()) +
        " queue_overruns=" + std::to_string(queueOverruns_.load()));
}

void PureCoreAsio::publishTelemetry(const PURECORE_STATUS *status)
{
    PURECORE_MONITOR_SNAPSHOT snap{};
    snap.updated_tick_ms = GetTickCount64();
    snap.pid = GetCurrentProcessId();
    snap.driver_version = (uint32_t)getDriverVersion();
    snap.state = (running_.load() && runFlag_.load()) ? PURECORE_STATE_RUNNING
                                                       : PURECORE_STATE_STOPPED;
    snap.format = dsdMode() ? 1u : 0u;
    snap.asio_rate = (uint32_t)std::llround(sampleRate_);
    if (status && status->device_rate) {
        snap.device_rate = status->device_rate;
    } else if (snap.format) {
        snap.device_rate = (uint32_t)std::llround(sampleRate_ / 32.0);
    } else {
        snap.device_rate = snap.asio_rate;
    }
    snap.buffer_frames = (uint32_t)(bufferSize_ > 0 ? bufferSize_ : 0);
    ASIOInt32 minSize = 0, maxSize = 0, preferred = 0, granularity = 0;
    if (getBufferSize(&minSize, &maxSize, &preferred, &granularity) == ASE_OK) {
        snap.min_buffer = (uint32_t)minSize;
        snap.max_buffer = (uint32_t)maxSize;
        snap.buffer_granularity = (uint32_t)granularity;
    }
    snap.channels = wireChannels_ ? wireChannels_ : PURECORE_MAX_CHANNELS;
    snap.queued_frames = status ? status->queued_frames : 0;
    snap.target_fill_frames = targetFillFrames_.load();
    snap.device_underruns = status ? status->underruns : 0;
    snap.device_overruns = status ? status->overruns : 0;
    snap.queue_overruns = (uint32_t)queueOverruns_.load();
    snap.usb_errors = status ? status->usb_errors : 0;
    snap.frames_played = status ? status->frames_played : 0;
    snap.frames_submitted = status ? status->frames_submitted : 0;
    snap.blocks_sent = blocksSent_.load();
    std::strncpy(snap.driver_name, "PureCore ASIO", sizeof(snap.driver_name) - 1);
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        std::strncpy(snap.last_error, lastError_.c_str(), sizeof(snap.last_error) - 1);
    }
    std::lock_guard<std::mutex> lock(monitorMutex_);
    monitorPublisher_.Publish(snap);
}

bool PureCoreAsio::launchUtility(const wchar_t *arg)
{
    const std::wstring dir = moduleDir();
    const std::wstring exe = dir + L"\\PureCoreCPL.exe";
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    std::wstring command = L"\"" + exe + L"\"";
    if (arg && *arg) {
        command += L" ";
        command += arg;
    }
    STARTUPINFOW si{};
    si.cb = (DWORD)sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmdline(command.begin(), command.end());
    cmdline.push_back(0);
    const BOOL ok = CreateProcessW(exe.c_str(), cmdline.data(), nullptr, nullptr, FALSE, 0,
                                   nullptr, dir.c_str(), &si, &pi);
    if (ok) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
    }
    log("launchUtility: CreateProcessW failed, error=" + std::to_string(GetLastError()));
    return false;
}

std::wstring PureCoreAsio::moduleDir() const
{
    if (dllPath_.empty()) return L".";
    size_t pos = dllPath_.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : dllPath_.substr(0, pos);
}
