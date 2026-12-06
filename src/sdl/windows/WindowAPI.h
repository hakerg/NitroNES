#pragma once
#include "../ISDLWindowAPI.h"
#include "d3dkmthk.h"
#include <commdlg.h>
#include <filesystem>
#include <string>
#include <vector>
#include <windows.h>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "comdlg32.lib")

class WindowAPI : public ISDLWindowAPI {
public:
    std::string openFileDialog(SDL_Window *sdlWindow) override {
        HWND hwnd = sdlWindow ? (HWND)SDL_GetPointerProperty(
                                    SDL_GetWindowProperties(sdlWindow),
                                    SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)
                              : nullptr;

        wchar_t buf[MAX_PATH] = {};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter =
            L"Pliki NES/NSF\0*.nes;*.nsf\0Wszystkie pliki\0*.*\0\0";
        ofn.lpstrFile = buf;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        ofn.lpstrTitle = L"Otwórz plik ROM";

        if (!GetOpenFileNameW(&ofn))
            return "";

        auto u8 = std::filesystem::path(buf).u8string();
        return std::string(u8.begin(), u8.end());
    }

    ~WindowAPI() override { closeAdapter(); }

    bool getScanLine(SDL_Window *window, int &line, int &totalLines) override {
        HMONITOR monitor = monitorOf(window);
        const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
        if (!monitor || !mode)
            return false;
        if ((monitor != adapterMonitor || !sameMode(*mode, adapterMode)) && !openAdapter(monitor, *mode))
            return false;

        D3DKMT_GETSCANLINE gs{};
        gs.hAdapter = adapter.hAdapter;
        gs.VidPnSourceId = adapter.VidPnSourceId;
        if (D3DKMTGetScanLine(&gs) != 0) {
            closeAdapter();
            return false;
        }
        line = (int)gs.ScanLine;
        totalLines = adapterTotalLines;
        return true;
    }

private:
    static HMONITOR monitorOf(SDL_Window *window) {
        if (!window)
            return nullptr;
        HWND hwnd = (HWND)SDL_GetPointerProperty(
            SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER,
            nullptr);
        return hwnd ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST) : nullptr;
    }

    static bool sameMode(const SDL_DisplayMode &a, const SDL_DisplayMode &b) {
        return a.w == b.w && a.h == b.h &&
               a.refresh_rate_numerator == b.refresh_rate_numerator &&
               a.refresh_rate_denominator == b.refresh_rate_denominator;
    }

    static int queryTotalLines(const wchar_t *gdiDeviceName) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
            return 0;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(),
                               &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
            return 0;

        for (UINT32 i = 0; i < pathCount; i++) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            source.header.size = sizeof(source);
            source.header.adapterId = paths[i].sourceInfo.adapterId;
            source.header.id = paths[i].sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
                wcscmp(source.viewGdiDeviceName, gdiDeviceName) != 0)
                continue;

            UINT32 modeIndex = paths[i].targetInfo.modeInfoIdx;
            if (modeIndex < modeCount && modes[modeIndex].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET)
                return (int)modes[modeIndex].targetMode.targetVideoSignalInfo.totalSize.cy;
        }
        return 0;
    }

    bool openAdapter(HMONITOR monitor, const SDL_DisplayMode &mode) {
        closeAdapter();

        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(monitor, &mi))
            return false;

        HDC hdc = CreateDCW(nullptr, mi.szDevice, nullptr, nullptr);
        if (!hdc)
            return false;

        adapter = {};
        adapter.hDc = hdc;
        bool opened = D3DKMTOpenAdapterFromHdc(&adapter) == 0;
        DeleteDC(hdc);
        if (!opened)
            return false;

        adapterMonitor = monitor;
        adapterMode = mode;
        adapterTotalLines = queryTotalLines(mi.szDevice);
        if (adapterTotalLines <= 0)
            adapterTotalLines = mi.rcMonitor.bottom - mi.rcMonitor.top;
        return true;
    }

    void closeAdapter() {
        if (!adapterMonitor)
            return;
        D3DKMT_CLOSEADAPTER ca{};
        ca.hAdapter = adapter.hAdapter;
        D3DKMTCloseAdapter(&ca);
        adapterMonitor = nullptr;
    }

    HMONITOR adapterMonitor = nullptr;
    SDL_DisplayMode adapterMode{};
    int adapterTotalLines = 0;
    D3DKMT_OPENADAPTERFROMHDC adapter{};
};