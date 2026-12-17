// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <windows.h>
#include <objbase.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef interface
#define interface struct
#endif

#include "asiosys.h"
#include "asio.h"
#include "iasiodrv.h"
#include "device.h"
#include "monitor_publisher.h"

class PureCoreAsio : public IASIO {
public:
    PureCoreAsio();
    ~PureCoreAsio();

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IASIO
    ASIOBool init(void *sysRef) override;
    void getDriverName(char *name) override;
    long getDriverVersion() override;
    void getErrorMessage(char *string) override;
    ASIOError start() override;
    ASIOError stop() override;
    ASIOError getChannels(long *numInputChannels, long *numOutputChannels) override;
    ASIOError getLatencies(long *inputLatency, long *outputLatency) override;
    ASIOError getBufferSize(long *minSize, long *maxSize, long *preferredSize,
                            long *granularity) override;
    ASIOError canSampleRate(ASIOSampleRate sampleRate) override;
    ASIOError getSampleRate(ASIOSampleRate *sampleRate) override;
    ASIOError setSampleRate(ASIOSampleRate sampleRate) override;
    ASIOError getClockSources(ASIOClockSource *clocks, long *numSources) override;
    ASIOError setClockSource(long reference) override;
    ASIOError getSamplePosition(ASIOSamples *sPos, ASIOTimeStamp *tStamp) override;
    ASIOError getChannelInfo(ASIOChannelInfo *info) override;
    ASIOError createBuffers(ASIOBufferInfo *bufferInfos, long numChannels, long bufferSize,
                            ASIOCallbacks *callbacks) override;
    ASIOError disposeBuffers() override;
    ASIOError controlPanel() override;
    ASIOError future(long selector, void *opt) override;
    ASIOError outputReady() override;

private:
    struct OutChannel {
        long channelNum = 0;
        std::vector<uint8_t> buffer[2];
    };

    void timerLoop();
    void publishTelemetry(const PURECORE_STATUS *status = nullptr);
    bool launchUtility(const wchar_t *arg);
    void setError(const std::string &text);
    void log(const std::string &text);
    bool allocateBuffers(ASIOBufferInfo *bufferInfos, long numChannels, long bufferSize,
                         ASIOCallbacks *callbacks);
    std::wstring moduleDir() const;
    bool isDsdRate(ASIOSampleRate rate) const;
    bool dsdMode() const;
    ASIOSampleRate effectiveBitRate() const;
    ASIOSampleType sampleTypeForRate(ASIOSampleRate rate) const;
    size_t bytesPerChannel() const;
    void interleave(const int index, std::vector<uint8_t> &out) const;

    LONG refCount_ = 1;
    bool initialized_ = false;
    bool prepared_ = false;
    std::atomic<bool> running_{false};
    std::atomic<bool> runFlag_{false};
    ASIOCallbacks *callbacks_ = nullptr;
    std::vector<OutChannel> outputs_;
    long bufferSize_ = 0;
    long allocatedBufferSize_ = 0;
    bool allocatedDsd_ = false;
    ASIOBufferInfo *hostBufferInfos_ = nullptr;
    long hostNumChannels_ = 0;
    ASIOSampleRate sampleRate_ = 44100.0;
    ASIOIoFormatType ioFormat_ = kASIOPCMFormat;
    std::atomic<uint64_t> samplePosition_{0};
    std::atomic<uint64_t> queueOverruns_{0};
    std::atomic<uint64_t> blocksSent_{0};
    std::atomic<ULONG> targetFillFrames_{0};
    MonitorPublisher monitorPublisher_;
    std::mutex monitorMutex_;
    std::thread timerThread_;
    PcDevice *device_ = nullptr;
    PURECORE_CAPS caps_{};
    bool haveCaps_ = false;
    mutable std::mutex stateMutex_;
    std::string lastError_;
    std::wstring dllPath_;
};
