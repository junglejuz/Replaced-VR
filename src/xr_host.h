#pragma once
#include <windows.h>
#include <d3d11.h>
#include <cstdint>
#include <functional>
#include <string>

#include "config.h"

struct XrEyePose {
    float px, py, pz;
    float qx, qy, qz, qw;
    float left, right, up, down; // FOV angles in radians
};

struct XrFramePose {
    uint64_t frameSeq = 0;
    bool running = false;
    bool shouldRender = false;
    bool viewsValid = false;
    int sessionState = 0;
    float periodMs = 11.111f;
    XrEyePose eye[2]{};
    // Stage room pose (centre + yaw quaternion)
    float stageCx = 0.0f, stageCy = 0.0f, stageCz = -1.15f;
    float stageW = 2.20f, stageH = 0.928f;
    float stageQy = 0.0f, stageQw = 1.0f;
    float viewPx = 0.0f, viewPy = 0.0f, viewPz = 0.0f;
    float viewQy = 0.0f, viewQw = 1.0f;
};

struct XrHostStats {
    int state = 0; // 0=Off, 1=Starting, 2=Ready, 3=Failed
    int sessionState = 0;
    bool focused = false;
    bool isVirtualDesktop = false;
    bool isSteamVR = false;
    int activeLayerMode = 1; // 1=Steady projection, 0=Floating panels
    int recW = 0, recH = 0;
    float periodMs = 11.111f;
    float eyeTanSpan = 2.0f;
    uint64_t xrFrames = 0;
    uint64_t submittedPairs = 0;
    uint64_t repeatedPairs = 0;
    std::string runtimeName;
    std::string systemName;
    std::string statusText;
};

class XrHost {
public:
    using MenuDrawFn = std::function<void(ID3D11Device*, ID3D11DeviceContext*, int, int, bool&)>;

    bool Start(const std::string& modDir, const VrConfig& cfg, int stageTexW, int stageTexH, MenuDrawFn menuDraw);
    void Stop();

    // Update live settings (stage size/distance, sharpen, picture mode, surround, menu)
    void UpdateConfig(const VrConfig& cfg);
    void RequestRecenter();
    void RequestEyeDump(const std::string& basePath);

    // Called from game's main thread at the start of ScsRenderPipeline.Render:
    // Waits (bounded) for the next headset frame tick and returns the pose to render both eyes with.
    bool BeginGameFrame(XrFramePose& outPose, DWORD timeoutMs = 20);

    // Called from Unity's render thread (via CommandBuffer.IssuePluginEvent):
    // Copies Unity's eyeRT[0] and eyeRT[1] into the next free slot of the 4-slot shared ring
    // and attaches the exact XrFramePose they were rendered with.
    void CopyFromGameRenderThread(ID3D11Texture2D* gameEye0, ID3D11Texture2D* gameEye1, const XrFramePose& renderedPose);

    // Notify host if game's stage texture resolution changed (e.g. 16:9 splash -> 21:9 gameplay)
    void ResizeStageTextures(int newW, int newH);

    // Query status & recommended stage size
    XrHostStats GetStats() const;
    bool IsReady() const;
    int RecommendedStageWidth(float stageWidth, float stageDistance, float resScale) const;

private:
    struct Impl;
    Impl* m_impl = nullptr;
};
