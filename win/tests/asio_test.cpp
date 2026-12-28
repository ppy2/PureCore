// SPDX-License-Identifier: GPL-3.0-or-later
#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>

#ifndef interface
#define interface struct
#endif
#include "asiosys.h"
#include "asio.h"
#include "iasiodrv.h"
#include "purecore_abi.h"

// {8F4E1B62-3D77-4A90-A1C2-5B6D8E0F4A27}
static const GUID CLSID_TEST = {0x8f4e1b62, 0x3d77, 0x4a90,
                                {0xa1, 0xc2, 0x5b, 0x6d, 0x8e, 0x0f, 0x4a, 0x27}};

static ASIOBufferInfo *g_infos = nullptr;
static long g_numChannels = 0;
static long g_bufferSize = 0;
static bool g_dsd = false;
static volatile LONG g_callbacks = 0;

static void fillBuffer(long index)
{
    for (long ch = 0; ch < g_numChannels; ++ch) {
        auto *p = static_cast<unsigned char *>(g_infos[ch].buffers[index]);
        if (g_dsd) {
            const long bytes = g_bufferSize / 8;
            for (long i = 0; i < bytes; ++i) p[i] = (unsigned char)((i * 7 + ch * 13) & 0xff);
        } else {
            auto *s = reinterpret_cast<int32_t *>(p);
            for (long i = 0; i < g_bufferSize; ++i) {
                s[i] = (int32_t)((i * 3 + ch * 1000) & 0x7fffffff);
            }
        }
    }
    InterlockedIncrement(&g_callbacks);
}

static void bufferSwitch(ASIOInt32 index, ASIOBool) { fillBuffer(index); }
static void sampleRateDidChange(ASIOSampleRate) {}
static ASIOInt32 asioMessage(ASIOInt32, ASIOInt32, void *, double *) { return 0; }
static ASIOTime *bufferSwitchTimeInfo(ASIOTime *, ASIOInt32 index, ASIOBool)
{
    fillBuffer(index);
    return nullptr;
}

int main(int argc, char **argv)
{
    const char *dllPath = argc > 1 ? argv[1] : "build/PureCoreASIO_mock.dll";
    const bool dsd = argc > 2 && std::strcmp(argv[2], "dsd") == 0;
    const int seconds = argc > 3 ? atoi(argv[3]) : 1;
    const double rateArg = argc > 4 ? atof(argv[4]) : (dsd ? 2822400.0 : 44100.0);
    const long bufferArg = argc > 5 ? atol(argv[5]) : (dsd ? 8192 : 512);
    const ASIOInt32 channelsArg = argc > 6 ? atoi(argv[6]) : 2;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HMODULE dll = LoadLibraryA(dllPath);
    if (!dll) {
        std::printf("LoadLibrary failed: %lu\n", GetLastError());
        return 1;
    }
    using GetClassObjectFn = HRESULT(STDAPICALLTYPE *)(REFCLSID, REFIID, LPVOID *);
    auto getClassObject = reinterpret_cast<GetClassObjectFn>(GetProcAddress(dll, "DllGetClassObject"));
    if (!getClassObject) {
        std::printf("DllGetClassObject missing\n");
        return 1;
    }
    IClassFactory *factory = nullptr;
    HRESULT hr = getClassObject(CLSID_TEST, IID_IClassFactory, (void **)&factory);
    if (FAILED(hr) || !factory) {
        std::printf("DllGetClassObject failed: 0x%08lx\n", hr);
        return 1;
    }
    IASIO *asio = nullptr;
    hr = factory->CreateInstance(nullptr, CLSID_TEST, (void **)&asio);
    factory->Release();
    if (FAILED(hr) || !asio) {
        std::printf("CreateInstance failed: 0x%08lx\n", hr);
        return 1;
    }

    char name[64] = {};
    asio->getDriverName(name);
    std::printf("driver=%s version=0x%lx\n", name, asio->getDriverVersion());
    if (!asio->init(nullptr)) {
        char err[256] = {};
        asio->getErrorMessage(err);
        std::printf("init failed: %s\n", err);
        return 1;
    }

    ASIOInt32 in = 0, out = 0;
    asio->getChannels(&in, &out);
    std::printf("channels in=%ld out=%ld\n", in, out);

    const ASIOSampleRate rate = rateArg;
    std::printf("canSampleRate(44100)=%ld canSampleRate(2822400)=%ld canSampleRate(48000)=%ld\n",
                asio->canSampleRate(44100.0), asio->canSampleRate(2822400.0),
                asio->canSampleRate(48000.0));
    std::printf("setSampleRate(%.0f)=%ld\n", rate, asio->setSampleRate(rate));
    if (dsd) {
        ASIOIoFormat fmt{};
        fmt.FormatType = kASIODSDFormat;
        std::printf("future(SetIoFormat DSD)=0x%lx\n", asio->future(kAsioSetIoFormat, &fmt));
    }

    ASIOInt32 mn = 0, mx = 0, pref = 0, gran = 0;
    asio->getBufferSize(&mn, &mx, &pref, &gran);
    std::printf("buffer min=%ld max=%ld preferred=%ld gran=%ld\n", mn, mx, pref, gran);

    ASIOChannelInfo info{};
    info.channel = 0;
    info.isInput = ASIOFalse;
    asio->getChannelInfo(&info);
    std::printf("channel0 type=%ld name=%s\n", info.type, info.name);

    const long bufferSize = bufferArg;
    if (channelsArg < 1 || channelsArg > PURECORE_MAX_CHANNELS) {
        std::printf("invalid channels=%d\n", channelsArg);
        return 1;
    }
    ASIOBufferInfo infos[PURECORE_MAX_CHANNELS] = {};
    for (ASIOInt32 i = 0; i < channelsArg; ++i) {
        infos[i].isInput = ASIOFalse;
        infos[i].channelNum = i;
    }
    ASIOCallbacks cb{};
    cb.bufferSwitch = bufferSwitch;
    cb.sampleRateDidChange = sampleRateDidChange;
    cb.asioMessage = asioMessage;
    cb.bufferSwitchTimeInfo = bufferSwitchTimeInfo;
    g_infos = infos;
    g_numChannels = channelsArg;
    g_bufferSize = bufferSize;
    g_dsd = dsd;
    ASIOError rc = asio->createBuffers(infos, channelsArg, bufferSize, &cb);
    std::printf("createBuffers=%ld\n", rc);
    if (rc != ASE_OK) return 1;

    rc = asio->start();
    if (rc != ASE_OK) {
        char err[256] = {};
        asio->getErrorMessage(err);
        std::printf("start failed: %ld (%s)\n", rc, err);
        return 1;
    }
    std::printf("started, rate=%.0f buffer=%ld channels=%d, streaming %ds...\n",
                rate, bufferSize, channelsArg, seconds);
    Sleep((DWORD)seconds * 1000);

    ASIOSamples pos{};
    ASIOTimeStamp ts{};
    asio->getSamplePosition(&pos, &ts);
    const uint64_t sp = ((uint64_t)pos.hi << 32) | pos.lo;
    asio->stop();
    std::printf("callbacks=%ld samplePos=%llu\n", g_callbacks,
                (unsigned long long)sp);

    const long expectMin = (long)(seconds * rate / bufferSize);
    bool ok = g_callbacks >= expectMin / 2 && sp > 0;
    if (dsd && info.type != ASIOSTDSDInt8LSB1) {
        std::printf("FAIL: DSD channel type is %ld, expected %ld (LSB1)\n", info.type,
                    (long)ASIOSTDSDInt8LSB1);
        ok = false;
    }
    if (!dsd && info.type != ASIOSTInt32LSB) {
        std::printf("FAIL: PCM channel type is %ld, expected %ld\n", info.type,
                    (long)ASIOSTInt32LSB);
        ok = false;
    }
    asio->disposeBuffers();
    asio->Release();
    std::printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 2;
}
