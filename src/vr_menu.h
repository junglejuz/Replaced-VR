#pragma once
#include <windows.h>
#include <d3d11.h>
#include <functional>
#include <string>

#include "config.h"
#include "xr_host.h"

struct VrMenuCallbacks {
    std::function<void(const VrConfig&)> onConfigChanged;
    std::function<void()> onRecenter;
    std::function<void()> onSaveConfig;
    std::function<void()> onRunEyeCheck;
    std::function<void()> onSaveStereoShot;
    std::function<void(bool)> onMenuOpenChanged;
};

struct VrLiveMetrics {
    float fps = 0.0f;
    float eyeCpuMs = 0.0f;
    float gameSpeed = 1.0f;
    float focusDist = 0.0f;
    int stageW = 0, stageH = 0;
};

class VrMenu {
public:
    void Init(const VrConfig& cfg, VrMenuCallbacks cbs);
    void Shutdown();
    void SetRawXInputFn(void* fn);

    // Poll XInput (all 4 slots) + keyboard (Insert, Arrows, Enter, Esc, PgUp/PgDn)
    // Returns true if the menu is currently open.
    bool PollInput(bool forceToggle = false);
    bool IsOpen() const;
    void SetOpen(bool open);
    void SetTab(int tab);
    void UpdateConfig(const VrConfig& cfg);
    void UpdateMetrics(const VrLiveMetrics& metrics, const XrHostStats& xrStats);

    // Called from XrHost's D3D11 worker thread to draw the menu into its offscreen texture
    void DrawD3D11(ID3D11Device* dev, ID3D11DeviceContext* ctx, int w, int h, bool& outVisible);

private:
    struct Impl;
    Impl* m_impl = nullptr;
};
