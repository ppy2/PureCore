// SPDX-License-Identifier: MIT
/*
 * PureCoreCPL.exe - small control panel / tray monitor for PureCore ASIO.
 *
 * Reads the shared-memory telemetry snapshot published by PureCoreASIO.dll.
 * Never opens WinUSB: the ASIO host process owns the USB interface.
 *
 * Modes:
 *   PureCoreCPL.exe --tray   hidden tray icon while ASIO stream is active
 *   PureCoreCPL.exe --panel  show the control panel window
 *
 * UI language: English by default; Russian when the Windows user UI language
 * is Russian. Optional --lang=en / --lang=ru overrides it for diagnostics.
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <shellapi.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "purecore_monitor.h"
#include "purecore_abi.h"

namespace {

const wchar_t *kClassName = L"PureCoreCplWindow";
const wchar_t *kTitle = L"PureCore ASIO";
const wchar_t *kMutexName = L"Local\\PureCoreCPL.Instance";
const UINT kTrayId = 1;
const UINT kWmShowPanel = WM_APP + 1;
const UINT kWmTray = WM_APP + 2;
const UINT_PTR kPollTimer = 1;
const UINT kIconId = 101;

enum {
    IDC_INFO = 1001,
    IDC_COPY = 1002,
    IDC_LOG = 1003,
    IDC_REFRESH = 1004,
    IDC_CLOSE = 1005,
    IDM_SHOW = 2001,
    IDM_LOG = 2002,
    IDM_COPY = 2003,
    IDM_EXIT = 2004,
};

struct UiStrings {
    const wchar_t *ratePcm;
    const wchar_t *rateDsdMultiple;
    const wchar_t *rateDsd;
    const wchar_t *logMissing;
    const wchar_t *logReadFail;
    const wchar_t *logEmpty;
    const wchar_t *logDecodeFail;
    const wchar_t *inactive;
    const wchar_t *inactiveHint;
    const wchar_t *logPrefix;
    const wchar_t *statePrefix;
    const wchar_t *stateActive;
    const wchar_t *stateIdle;
    const wchar_t *driverPrefix;
    const wchar_t *streamPrefix;
    const wchar_t *channelsFmt;
    const wchar_t *bufferFmt;
    const wchar_t *queueFmt;
    const wchar_t *countersFmt;
    const wchar_t *framesFmt;
    const wchar_t *lastErrorPrefix;
    const wchar_t *none;
    const wchar_t *logMissingMsg;
    const wchar_t *logTailHeader;
    const wchar_t *menuOpenPanel;
    const wchar_t *menuOpenLog;
    const wchar_t *menuCopy;
    const wchar_t *menuExit;
    const wchar_t *btnCopy;
    const wchar_t *btnLog;
    const wchar_t *btnRefresh;
    const wchar_t *btnClose;
};

const UiStrings kEn = {
    L"PCM %lu Hz",
    L"DSD%lu (%.4f MHz)",
    L"DSD (%.4f MHz)",
    L"(log not created yet)",
    L"(cannot read log)",
    L"(log is empty)",
    L"(cannot decode log)",
    L"PureCore ASIO driver is not active (no fresh telemetry).",
    L"Start playback through an ASIO host (Roon, foobar2000, REAPER...).",
    L"Log: ",
    L"Status: %ls\r\n",
    L"ACTIVE — stream running",
    L"stopped / idle",
    L"Driver: %ls %u.%u (PID %lu)\r\n",
    L"Stream: %ls\r\n",
    L"Channels: %lu (playback only)\r\n",
    L"ASIO buffer: %lu frames (%.2f ms), range %lu..%lu, step %lu\r\n",
    L"Device queue: %lu / %lu frames (%.2f ms), target %lu\r\n",
    L"Counters: underruns %lu, overruns %lu, queue drops %lu, USB errors %lu\r\n",
    L"Frames: submitted %llu, played %llu, blocks %llu\r\n",
    L"Last error: %ls\r\n",
    L"none",
    L"The log file has not been created yet.",
    L"\r\n--- PureCoreAsio.log (last lines) ---\r\n",
    L"Open panel",
    L"Open log",
    L"Copy diagnostics",
    L"Exit",
    L"Copy diagnostics",
    L"Open log",
    L"Refresh",
    L"Close",
};

const UiStrings kRu = {
    L"PCM %lu Гц",
    L"DSD%lu (%.4f МГц)",
    L"DSD (%.4f МГц)",
    L"(лог ещё не создан)",
    L"(не удалось прочитать лог)",
    L"(лог пуст)",
    L"(не удалось декодировать лог)",
    L"Драйвер ASIO не активен (нет свежей телеметрии).",
    L"Запустите воспроизведение через ASIO-хост (Roon, foobar2000, REAPER...).",
    L"Лог: ",
    L"Состояние: %ls\r\n",
    L"АКТИВЕН — поток идёт",
    L"остановлен / ожидание",
    L"Драйвер: %ls %u.%u (PID %lu)\r\n",
    L"Поток: %ls\r\n",
    L"Каналы: %lu (только воспроизведение)\r\n",
    L"ASIO-буфер: %lu фреймов (%.2f мс), диапазон %lu..%lu, шаг %lu\r\n",
    L"Очередь устройства: %lu / %lu фреймов (%.2f мс), цель %lu\r\n",
    L"Счётчики: underruns %lu, overruns %lu, queue drops %lu, USB errors %lu\r\n",
    L"Кадров: отправлено %llu, воспроизведено %llu, блоков %llu\r\n",
    L"Последняя ошибка: %ls\r\n",
    L"нет",
    L"Файл лога ещё не создан.",
    L"\r\n--- PureCoreAsio.log (последние строки) ---\r\n",
    L"Открыть панель",
    L"Открыть лог",
    L"Копировать диагностику",
    L"Выход",
    L"Копировать диагностику",
    L"Открыть лог",
    L"Обновить",
    L"Закрыть",
};

const UiStrings *g_s = &kEn;

HINSTANCE g_hInst = nullptr;
HWND g_hwnd = nullptr;
HWND g_hwndInfo = nullptr;
HICON g_hIcon = nullptr;
HFONT g_uiFont = nullptr;
HFONT g_monoFont = nullptr;
HANDLE g_instanceMutex = nullptr;
NOTIFYICONDATAW g_nid{};
bool g_trayAdded = false;
bool g_trayMode = false;
bool g_exiting = false;
bool g_everActive = false;
ULONGLONG g_inactiveSince = 0;
ULONGLONG g_startTick = 0;
std::wstring g_lastText;

void InitLanguage(const wchar_t *cmd)
{
    if (cmd && wcsstr(cmd, L"--lang=ru")) {
        g_s = &kRu;
        return;
    }
    if (cmd && wcsstr(cmd, L"--lang=en")) {
        g_s = &kEn;
        return;
    }
    const LANGID lang = GetUserDefaultUILanguage();
    g_s = (PRIMARYLANGID(lang) == LANG_RUSSIAN) ? &kRu : &kEn;
}

std::wstring RateLabel(const PURECORE_MONITOR_SNAPSHOT &s)
{
    wchar_t buf[128] = {};
    if (!s.format) {
        swprintf(buf, 128, g_s->ratePcm, (unsigned long)s.asio_rate);
        return buf;
    }
    const double rate = (double)s.asio_rate;
    unsigned long mult = 0;
    if (s.asio_rate && (s.asio_rate % 44100u) == 0) mult = s.asio_rate / 44100u;
    else if (s.asio_rate && (s.asio_rate % 48000u) == 0) mult = s.asio_rate / 48000u;
    if (mult) {
        swprintf(buf, 128, g_s->rateDsdMultiple, mult, rate / 1000000.0);
    } else {
        swprintf(buf, 128, g_s->rateDsd, rate / 1000000.0);
    }
    return buf;
}

std::wstring LogPath()
{
    wchar_t appdata[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) > 0) {
        return std::wstring(appdata) + L"\\PureCore\\PureCoreAsio.log";
    }
    return L"PureCoreAsio.log";
}

bool ReadSnapshot(PURECORE_MONITOR_SNAPSHOT &out)
{
    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, PURECORE_MONITOR_MAP_NAME);
    if (!mapping) return false;
    const void *view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0,
                                     sizeof(PURECORE_MONITOR_SNAPSHOT));
    if (!view) {
        CloseHandle(mapping);
        return false;
    }
    const volatile PURECORE_MONITOR_SNAPSHOT *src =
        static_cast<const volatile PURECORE_MONITOR_SNAPSHOT *>(view);
    bool ok = false;
    for (int tries = 0; tries < 30; ++tries) {
        const uint32_t s1 = src->seq;
        if (s1 & 1u) {
            Sleep(1);
            continue;
        }
        std::memcpy(&out, const_cast<const void *>(static_cast<const void *>(view)),
                    sizeof(out));
        MemoryBarrier();
        const uint32_t s2 = src->seq;
        if (s1 == s2 && !(s2 & 1u)) {
            ok = (out.magic == PURECORE_MONITOR_MAGIC &&
                  out.version == PURECORE_MONITOR_VERSION);
            break;
        }
    }
    UnmapViewOfFile(view);
    CloseHandle(mapping);
    return ok;
}

std::wstring WidenText(const char *text, int codepage)
{
    if (!text || !*text) return std::wstring();
    const int len = (int)std::strlen(text);
    int wlen = MultiByteToWideChar(codepage, 0, text, len, nullptr, 0);
    if (wlen <= 0) return std::wstring();
    std::wstring wide((size_t)wlen, L'\0');
    MultiByteToWideChar(codepage, 0, text, len, &wide[0], wlen);
    return wide;
}

std::wstring ReadLogTail()
{
    const std::wstring path = LogPath();
    FILE *f = _wfopen(path.c_str(), L"rb");
    if (!f) return g_s->logMissing;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return g_s->logReadFail;
    }
    const long size = ftell(f);
    if (size <= 0) {
        fclose(f);
        return g_s->logEmpty;
    }
    const long want = size > 12000 ? 12000 : size;
    fseek(f, size - want, SEEK_SET);
    std::string bytes((size_t)want, '\0');
    const size_t got = fread(&bytes[0], 1, (size_t)want, f);
    fclose(f);
    bytes.resize(got);
    if (bytes.empty()) return g_s->logEmpty;
    std::wstring text = WidenText(bytes.c_str(), CP_UTF8);
    if (text.empty()) text = WidenText(bytes.c_str(), CP_ACP);
    if (text.empty()) return g_s->logDecodeFail;
    const size_t firstNl = text.find(L'\n');
    if (want < size && firstNl != std::wstring::npos && firstNl + 1 < text.size()) {
        text.erase(0, firstNl + 1);
    }
    std::wstring crlf;
    crlf.reserve(text.size() + 64);
    for (size_t i = 0; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
            crlf += L"\r\n";
        } else if (c == L'\n') {
            crlf += L"\r\n";
        } else {
            crlf += c;
        }
    }
    return crlf;
}

std::wstring BuildText(const PURECORE_MONITOR_SNAPSHOT *s, bool fresh)
{
    std::wstring out;
    wchar_t line[512] = {};
    if (!s || !fresh) {
        out = L"PureCore ASIO\r\n\r\n";
        out += g_s->inactive;
        out += L"\r\n";
        out += g_s->inactiveHint;
        out += L"\r\n\r\n";
        out += g_s->logPrefix + LogPath() + L"\r\n";
        out += L"\r\nASIO is a trademark and software of Steinberg Media Technologies GmbH.\r\n";
        return out;
    }

    const bool active = (s->state == PURECORE_STATE_RUNNING);
    swprintf(line, 512, g_s->statePrefix, active ? g_s->stateActive : g_s->stateIdle);
    out += line;
    swprintf(line, 512, g_s->driverPrefix, L"PureCore ASIO",
             (unsigned)((s->driver_version >> 16) & 0xffffu),
             (unsigned)(s->driver_version & 0xffffu), (unsigned long)s->pid);
    out += line;
    const std::wstring rateLabel = RateLabel(*s);
    swprintf(line, 512, g_s->streamPrefix, rateLabel.c_str());
    out += line;
    swprintf(line, 512, g_s->channelsFmt, (unsigned long)s->channels);
    out += line;
    const double msPerBuffer = s->asio_rate ? (double)s->buffer_frames * 1000.0 /
                                                   (double)s->asio_rate : 0.0;
    swprintf(line, 512, g_s->bufferFmt, (unsigned long)s->buffer_frames, msPerBuffer,
             (unsigned long)s->min_buffer, (unsigned long)s->max_buffer,
             (unsigned long)s->buffer_granularity);
    out += line;
    const double fillMs = s->device_rate ? (double)s->queued_frames * 1000.0 /
                                                  (double)s->device_rate : 0.0;
    swprintf(line, 512, g_s->queueFmt, (unsigned long)s->queued_frames,
             (unsigned long)s->target_fill_frames, fillMs,
             (unsigned long)s->target_fill_frames);
    out += line;
    swprintf(line, 512, g_s->countersFmt, (unsigned long)s->device_underruns,
             (unsigned long)s->device_overruns, (unsigned long)s->queue_overruns,
             (unsigned long)s->usb_errors);
    out += line;
    swprintf(line, 512, g_s->framesFmt, (unsigned long long)s->frames_submitted,
             (unsigned long long)s->frames_played, (unsigned long long)s->blocks_sent);
    out += line;
    std::wstring lastError = s->last_error[0] ? WidenText(s->last_error, CP_UTF8)
                                              : std::wstring();
    if (lastError.empty() && s->last_error[0]) lastError = WidenText(s->last_error, CP_ACP);
    if (lastError.empty()) lastError = g_s->none;
    swprintf(line, 512, g_s->lastErrorPrefix, lastError.c_str());
    out += line;
    out += g_s->logPrefix + LogPath() + L"\r\n";
    out += L"\r\nASIO is a trademark and software of Steinberg Media Technologies GmbH.\r\n";
    return out;
}

void ShowTray(bool show)
{
    if (show) {
        g_nid.cbSize = sizeof(g_nid);
        g_nid.hWnd = g_hwnd;
        g_nid.uID = kTrayId;
        g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        g_nid.uCallbackMessage = kWmTray;
        g_nid.hIcon = g_hIcon;
        if (!g_trayAdded) {
            Shell_NotifyIconW(NIM_ADD, &g_nid);
            g_trayAdded = true;
        } else {
            Shell_NotifyIconW(NIM_MODIFY, &g_nid);
        }
    } else if (g_trayAdded) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_trayAdded = false;
    }
}

void SetTrayTip(const std::wstring &tip)
{
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    wcsncpy(g_nid.szTip, tip.c_str(), (sizeof(g_nid.szTip) / sizeof(g_nid.szTip[0])) - 1);
    g_nid.szTip[(sizeof(g_nid.szTip) / sizeof(g_nid.szTip[0])) - 1] = 0;
    if (g_trayAdded) Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void CopyTextToClipboard(const std::wstring &text)
{
    if (!OpenClipboard(g_hwnd)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        void *dst = GlobalLock(mem);
        if (dst) {
            std::memcpy(dst, text.c_str(), bytes);
            GlobalUnlock(mem);
            if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
        } else {
            GlobalFree(mem);
        }
    }
    CloseClipboard();
}

void OpenLog()
{
    const std::wstring path = LogPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(g_hwnd, g_s->logMissingMsg, kTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }
    ShellExecuteW(g_hwnd, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void RefreshUi()
{
    PURECORE_MONITOR_SNAPSHOT snap{};
    const bool have = ReadSnapshot(snap);
    const ULONGLONG now = GetTickCount64();
    const bool fresh = have && snap.updated_tick_ms <= now &&
                       (now - snap.updated_tick_ms) < 2000ULL;
    const bool active = fresh && snap.state == PURECORE_STATE_RUNNING;

    if (g_hwndInfo) {
        const std::wstring text = BuildText(fresh ? &snap : nullptr, fresh);
        if (text != g_lastText) {
            g_lastText = text;
            SetWindowTextW(g_hwndInfo, text.c_str());
        }
    }

    if (active) {
        g_everActive = true;
        g_inactiveSince = 0;
        ShowTray(true);
        SetTrayTip(L"PureCore ASIO — " + RateLabel(snap));
    } else {
        if (g_trayAdded) ShowTray(false);
        if (g_trayMode && !g_exiting) {
            if (g_everActive) {
                if (g_inactiveSince == 0) g_inactiveSince = now;
                if (!IsWindowVisible(g_hwnd) && now - g_inactiveSince > 4000ULL) {
                    PostMessageW(g_hwnd, WM_COMMAND, IDM_EXIT, 0);
                }
            } else if (now - g_startTick > 15000ULL) {
                PostMessageW(g_hwnd, WM_COMMAND, IDM_EXIT, 0);
            }
        }
    }
}

void ShowPanel()
{
    ShowWindow(g_hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(g_hwnd);
    RefreshUi();
}

void CopyDiagnostics()
{
    RefreshUi();
    std::wstring text = g_lastText;
    text += g_s->logTailHeader;
    text += ReadLogTail();
    CopyTextToClipboard(text);
}

void ShowTrayMenu()
{
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, IDM_SHOW, g_s->menuOpenPanel);
    AppendMenuW(menu, MF_STRING, IDM_LOG, g_s->menuOpenLog);
    AppendMenuW(menu, MF_STRING, IDM_COPY, g_s->menuCopy);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, g_s->menuExit);
    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                    pt.x, pt.y, 0, g_hwnd, nullptr);
    DestroyMenu(menu);
    if (cmd) PostMessageW(g_hwnd, WM_COMMAND, cmd, 0);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        g_hIcon = LoadIconW(g_hInst, MAKEINTRESOURCEW(kIconId));
        if (!g_hIcon) g_hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        HICON icon = g_hIcon;
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon);

        g_uiFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        g_monoFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

        g_hwndInfo = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                     WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY |
                                         WS_VSCROLL | ES_AUTOVSCROLL,
                                     16, 16, 666, 300, hwnd, (HMENU)IDC_INFO, g_hInst, nullptr);
        if (g_hwndInfo && g_monoFont) SendMessageW(g_hwndInfo, WM_SETFONT, (WPARAM)g_monoFont, TRUE);

        struct ButtonDef { const wchar_t *text; int id; int x; int w; };
        const ButtonDef buttons[] = {
            {g_s->btnCopy, IDC_COPY, 16, 190},
            {g_s->btnLog, IDC_LOG, 216, 130},
            {g_s->btnRefresh, IDC_REFRESH, 356, 100},
            {g_s->btnClose, IDC_CLOSE, 582, 100},
        };
        for (const auto &b : buttons) {
            HWND h = CreateWindowExW(0, L"BUTTON", b.text,
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     b.x, 330, b.w, 30, hwnd, (HMENU)(INT_PTR)b.id,
                                     g_hInst, nullptr);
            if (h && g_uiFont) SendMessageW(h, WM_SETFONT, (WPARAM)g_uiFont, TRUE);
        }
        SetTimer(hwnd, kPollTimer, 300, nullptr);
        return 0;
    }
    case WM_TIMER:
        if (wParam == kPollTimer) RefreshUi();
        return 0;
    case kWmShowPanel:
        ShowPanel();
        return 0;
    case kWmTray:
        if (lParam == WM_LBUTTONDBLCLK || lParam == WM_LBUTTONUP) {
            ShowPanel();
        } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            ShowTrayMenu();
        }
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        switch (id) {
        case IDC_COPY:
        case IDM_COPY:
            CopyDiagnostics();
            return 0;
        case IDC_LOG:
        case IDM_LOG:
            OpenLog();
            return 0;
        case IDC_REFRESH:
            RefreshUi();
            return 0;
        case IDC_CLOSE:
        case IDM_SHOW:
            if (id == IDM_SHOW) ShowPanel();
            else if (g_trayMode) ShowWindow(hwnd, SW_HIDE);
            else DestroyWindow(hwnd);
            return 0;
        case IDM_EXIT:
            g_exiting = true;
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
        }
        break;
    }
    case WM_CLOSE:
        if (g_trayMode && !g_exiting) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, kPollTimer);
        ShowTray(false);
        if (g_uiFont) { DeleteObject(g_uiFont); g_uiFont = nullptr; }
        if (g_monoFont) { DeleteObject(g_monoFont); g_monoFont = nullptr; }
        g_hwnd = nullptr;
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int)
{
    g_hInst = hInst;
    g_startTick = GetTickCount64();
    SetProcessDPIAware();

    const wchar_t *cmd = GetCommandLineW();
    InitLanguage(cmd);
    const bool wantPanel = cmd && wcsstr(cmd, L"--panel") != nullptr;
    const bool wantTray = cmd && wcsstr(cmd, L"--tray") != nullptr;
    g_trayMode = wantTray && !wantPanel;

    g_instanceMutex = CreateMutexW(nullptr, FALSE, kMutexName);
    if (g_instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(kClassName, nullptr);
        if (existing && wantPanel) PostMessageW(existing, kWmShowPanel, 0, 0);
        if (g_instanceMutex) CloseHandle(g_instanceMutex);
        return 0;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(kIconId));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, kClassName, kTitle,
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                CW_USEDEFAULT, CW_USEDEFAULT, 720, 420, nullptr, nullptr,
                                hInst, nullptr);
    if (!hwnd) {
        if (g_instanceMutex) CloseHandle(g_instanceMutex);
        return 1;
    }
    g_hwnd = hwnd;
    if (!g_trayMode) {
        ShowWindow(hwnd, SW_SHOWNORMAL);
        UpdateWindow(hwnd);
    }
    RefreshUi();

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_instanceMutex) CloseHandle(g_instanceMutex);
    return (int)msg.wParam;
}
