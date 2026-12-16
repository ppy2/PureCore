// SPDX-License-Identifier: GPL-3.0-or-later
#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <iterator>
#include <new>
#include <string>

#include "purecore_asio.h"

HINSTANCE g_hModule = nullptr;

// {8F4E1B62-3D77-4A90-A1C2-5B6D8E0F4A27}
extern const GUID CLSID_PureCoreAsio = {0x8f4e1b62,
                                        0x3d77,
                                        0x4a90,
                                        {0xa1, 0xc2, 0x5b, 0x6d, 0x8e, 0x0f, 0x4a, 0x27}};

static const wchar_t *kAsioKey = L"PureCore ASIO";
static const wchar_t *kClsidText = L"{8F4E1B62-3D77-4A90-A1C2-5B6D8E0F4A27}";

static LONG g_cComponents = 0;
static LONG g_cServerLocks = 0;

class PureCoreClassFactory : public IClassFactory {
public:
    PureCoreClassFactory() : ref_(1) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG)InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        LONG n = InterlockedDecrement(&ref_);
        if (n == 0) delete this;
        return (ULONG)n;
    }

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *outer, REFIID riid, void **ppv) override
    {
        if (outer) return CLASS_E_NOAGGREGATION;
        if (!ppv) return E_POINTER;
        auto *drv = new (std::nothrow) PureCoreAsio();
        if (!drv) return E_OUTOFMEMORY;
        HRESULT hr = drv->QueryInterface(riid, ppv);
        drv->Release();
        if (SUCCEEDED(hr)) InterlockedIncrement(&g_cComponents);
        return hr;
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override
    {
        if (lock) InterlockedIncrement(&g_cServerLocks);
        else InterlockedDecrement(&g_cServerLocks);
        return S_OK;
    }

private:
    LONG ref_;
};

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_hModule = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv)
{
    if (!ppv) return E_POINTER;
    if (!IsEqualCLSID(rclsid, CLSID_PureCoreAsio)) return CLASS_E_CLASSNOTAVAILABLE;
    auto *factory = new (std::nothrow) PureCoreClassFactory();
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

STDAPI DllCanUnloadNow()
{
    return (g_cComponents == 0 && g_cServerLocks == 0) ? S_OK : S_FALSE;
}

static bool setString(HKEY key, const wchar_t *name, const std::wstring &value)
{
    const DWORD bytes = (DWORD)((value.size() + 1) * sizeof(wchar_t));
    return RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value.c_str(), bytes) ==
           ERROR_SUCCESS;
}

static void logRegisterFailure(const wchar_t *step, LONG code)
{
    wchar_t path[MAX_PATH] = {};
    if (!GetModuleFileNameW(g_hModule, path, (DWORD)std::size(path))) return;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash) return;
    wcscpy_s(slash + 1, (size_t)(path + std::size(path) - slash - 1),
             L"PureCoreAsio-register.log");
    FILE *f = _wfopen(path, L"a, ccs=UTF-8");
    if (!f) return;
    fwprintf(f, L"%s failed, Win32 error %ld (0x%08lx)\n", step, code,
             (unsigned long)code);
    fclose(f);
}

static HRESULT regFailure(const wchar_t *step, LONG code)
{
    logRegisterFailure(step, code);
    return HRESULT_FROM_WIN32((DWORD)code);
}

STDAPI DllRegisterServer()
{
    wchar_t module[MAX_PATH] = {};
    if (!GetModuleFileNameW(g_hModule, module, (DWORD)std::size(module))) {
        return regFailure(L"GetModuleFileNameW", GetLastError());
    }

    std::wstring clsidPath = L"CLSID\\";
    clsidPath += kClsidText;
    HKEY key = nullptr;
    LONG rc = RegCreateKeyExW(HKEY_CLASSES_ROOT, clsidPath.c_str(), 0, nullptr, 0, KEY_WRITE,
                              nullptr, &key, nullptr);
    if (rc != ERROR_SUCCESS) return regFailure(L"HKCR\\CLSID", rc);
    if (!setString(key, nullptr, L"PureCore ASIO")) {
        rc = GetLastError();
        RegCloseKey(key);
        return regFailure(L"HKCR\\CLSID default value", rc);
    }
    RegCloseKey(key);

    std::wstring inproc = clsidPath + L"\\InprocServer32";
    rc = RegCreateKeyExW(HKEY_CLASSES_ROOT, inproc.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr,
                         &key, nullptr);
    if (rc != ERROR_SUCCESS) return regFailure(L"HKCR\\CLSID\\InprocServer32", rc);
    if (!setString(key, nullptr, module) || !setString(key, L"ThreadingModel", L"Both")) {
        rc = GetLastError();
        RegCloseKey(key);
        return regFailure(L"InprocServer32 values", rc);
    }
    RegCloseKey(key);

    std::wstring asioPath = L"SOFTWARE\\ASIO\\";
    asioPath += kAsioKey;
    rc = RegCreateKeyExW(HKEY_LOCAL_MACHINE, asioPath.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr,
                         &key, nullptr);
    if (rc != ERROR_SUCCESS) return regFailure(L"HKLM\\SOFTWARE\\ASIO", rc);
    if (!setString(key, L"Description", L"PureCore USB Hi-Resolution Audio ASIO") ||
        !setString(key, L"CLSID", kClsidText)) {
        rc = GetLastError();
        RegCloseKey(key);
        return regFailure(L"ASIO values", rc);
    }
    RegCloseKey(key);
    return S_OK;
}

STDAPI DllUnregisterServer()
{
    std::wstring clsidPath = L"CLSID\\";
    clsidPath += kClsidText;
    RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidPath.c_str());
    std::wstring asioPath = L"SOFTWARE\\ASIO\\";
    asioPath += kAsioKey;
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, asioPath.c_str());
    return S_OK;
}
