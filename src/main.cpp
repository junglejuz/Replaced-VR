// ReplacedVR — Native Same-Frame Stereoscopic Diorama VR Mod for REPLACED (Unity 6 IL2CPP, D3D11)
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <xinput.h>
#include <MinHook.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "config.h"
#include "il2cpp_api.h"
#include "log.h"
#include "vr_menu.h"
#include "xr_host.h"

namespace {

constexpr int kEventSubmitXr = 2001;
constexpr int kEventDumpEyes = 1001;

struct Vec3 { float x, y, z; };
struct Bounds { Vec3 center; Vec3 extents; };
struct Mat4 {
    float m[16];
    float& at(int row, int col) { return m[col * 4 + row]; }
    float at(int row, int col) const { return m[col * 4 + row]; }
};

static Mat4 MatMul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            float sum = 0.0f;
            for (int k = 0; k < 4; k++) sum += a.at(row, k) * b.at(k, col);
            r.at(row, col) = sum;
        }
    }
    return r;
}

static Mat4 MatTranslate(float tx, float ty, float tz) {
    Mat4 m{};
    m.at(0, 0) = 1.0f; m.at(1, 1) = 1.0f; m.at(2, 2) = 1.0f; m.at(3, 3) = 1.0f;
    m.at(0, 3) = tx;   m.at(1, 3) = ty;   m.at(2, 3) = tz;
    return m;
}

// Rotate a vector by the inverse of a yaw-only quaternion (0, qy, 0, qw)
static Vec3 RotateInvYaw(float qy, float qw, Vec3 v) {
    float y = -qy; // conjugate
    float tx = 2.0f * (y * v.z);
    float tz = 2.0f * (-y * v.x);
    return { v.x + qw * tx + y * tz, v.y, v.z + qw * tz - y * tx };
}

// Off-axis perspective projection through the flat camera's exact rectangle at focus distance `dist`.
// vertCropRatio corrects for 21:9 vertical cropping (e.g. 1080/1440 = 0.75) when Main Camera reports 16:9!
static Mat4 BuildOffAxisProjection(const Mat4& flatProj, float nearPlane,
                                   float dist, float eyeX, float eyeY, float eyeZ,
                                   float popOut, float vertCropRatio) {
    float p00Raw = flatProj.at(0, 0);
    float p11Raw = flatProj.at(1, 1);
    float p00 = fabsf(p00Raw);
    float p11 = fabsf(p11Raw);
    if (p00 < 1e-4f || p11 < 1e-4f) return flatProj;
    float sgnX = (p00Raw < 0.0f) ? -1.0f : 1.0f;
    float sgnY = (p11Raw < 0.0f) ? -1.0f : 1.0f;
    float dGlass = fmaxf(dist * (1.0f + popOut), nearPlane * 2.0f);
    float halfW = dGlass / p00;
    float halfH = (dGlass / p11) * vertCropRatio;
    float maxEx = halfW * 0.85f;
    float maxEy = halfH * 0.85f;
    if (eyeX >  maxEx) eyeX =  maxEx;
    if (eyeX < -maxEx) eyeX = -maxEx;
    if (eyeY >  maxEy) eyeY =  maxEy;
    if (eyeY < -maxEy) eyeY = -maxEy;
    float eyeDist = fmaxf(dGlass + eyeZ, dGlass * 0.25f);
    float scale = nearPlane / eyeDist;
    float l = (-halfW - eyeX) * scale;
    float r = ( halfW - eyeX) * scale;
    float b = (-halfH - eyeY) * scale;
    float t = ( halfH - eyeY) * scale;

    Mat4 p{};
    p.at(0, 0) = sgnX * (2.0f * nearPlane / (r - l));
    p.at(0, 2) = sgnX * ((r + l) / (r - l));
    p.at(1, 1) = sgnY * (2.0f * nearPlane / (t - b));
    p.at(1, 2) = sgnY * ((t + b) / (t - b));
    p.at(2, 2) = flatProj.at(2, 2);
    p.at(2, 3) = flatProj.at(2, 3);
    p.at(3, 2) = flatProj.at(3, 2);
    return p;
}

// Paths & Config
HMODULE g_self = nullptr;
std::string g_modDir;
std::string g_captureDir;
std::string g_cmdPath;
std::string g_iniPath;

VrConfig g_cfg;
std::mutex g_cfgMtx;
XrHost g_xr;
VrMenu g_menu;

il2cpp::Api g_il2cpp;
std::atomic<bool> g_il2cppReady{false};
std::atomic<bool> g_initStarted{false};
DWORD g_startTick = 0;

struct UnityRefs {
    Il2CppClass* cObject = nullptr;
    Il2CppClass* cGameObject = nullptr;
    Il2CppClass* cComponent = nullptr;
    Il2CppClass* cCamera = nullptr;
    Il2CppClass* cTransform = nullptr;
    Il2CppClass* cCanvas = nullptr;
    Il2CppClass* cRenderTexture = nullptr;
    Il2CppClass* cTime = nullptr;
    Il2CppClass* cQualitySettings = nullptr;
    Il2CppClass* cApplication = nullptr;
    Il2CppClass* cScreen = nullptr;
    Il2CppClass* cScriptableRenderContext = nullptr;
    Il2CppClass* cCommandBuffer = nullptr;
    Il2CppClass* cRenderTargetIdentifier = nullptr;

    Il2CppClass* cScsRenderPipeline = nullptr;
    Il2CppClass* cSceneFrameManager = nullptr;
    Il2CppClass* cFrameResultTextures = nullptr;
    Il2CppClass* cRenderTextureResource = nullptr;
    Il2CppClass* cPostProcessStage = nullptr;
    Il2CppClass* cPresentToCameraRTPass = nullptr;
    Il2CppClass* cCameraShakeOptions = nullptr;

    const MethodInfo* mObjGetName = nullptr;
    const MethodInfo* mObjSetHideFlags = nullptr;
    const MethodInfo* mObjDestroy = nullptr;
    const MethodInfo* mObjFindByType = nullptr;
    const MethodInfo* mObjFindOfType = nullptr;
    const MethodInfo* mCompGetTransform = nullptr;
    const MethodInfo* mCompGetGameObj = nullptr;
    const MethodInfo* mGoGetLayer = nullptr;
    const MethodInfo* mTransGetPosition = nullptr;
    const MethodInfo* mTransSetPosition = nullptr;
    const MethodInfo* mTransGetForward = nullptr;
    const MethodInfo* mTransGetRight = nullptr;
    const MethodInfo* mTransGetUp = nullptr;

    const MethodInfo* mCamGetWorldToCam = nullptr;
    const MethodInfo* mCamSetWorldToCam = nullptr;
    const MethodInfo* mCamGetProj = nullptr;
    const MethodInfo* mCamSetProj = nullptr;
    const MethodInfo* mCamResetWorldToCam = nullptr;
    const MethodInfo* mCamResetProj = nullptr;
    const MethodInfo* mCamGetPixelW = nullptr;
    const MethodInfo* mCamGetPixelH = nullptr;
    const MethodInfo* mCamGetFov = nullptr;
    const MethodInfo* mCamGetAspect = nullptr;
    const MethodInfo* mCamGetNear = nullptr;
    const MethodInfo* mCamGetFar = nullptr;
    const MethodInfo* mCamGetDepth = nullptr;
    const MethodInfo* mCamGetOrtho = nullptr;
    const MethodInfo* mCamGetCameraType = nullptr;
    const MethodInfo* mCamGetCullingMask = nullptr;
    const MethodInfo* mCamSetCullingMask = nullptr;
    const MethodInfo* mCamGetTargetTex = nullptr;

    const MethodInfo* mCanvasGetRenderMode = nullptr;
    const MethodInfo* mCanvasSetRenderMode = nullptr;
    const MethodInfo* mCanvasGetWorldCam = nullptr;
    const MethodInfo* mCanvasSetWorldCam = nullptr;
    const MethodInfo* mCanvasSetPlaneDist = nullptr;
    const MethodInfo* mCanvasGetIsRoot = nullptr;
    const MethodInfo* mCanvasGetSortOrder = nullptr;

    const MethodInfo* mRtCtor3 = nullptr;
    const MethodInfo* mRtCreate = nullptr;
    const MethodInfo* mRtRelease = nullptr;
    const MethodInfo* mRtIsCreated = nullptr;
    const MethodInfo* mRtGetWidth = nullptr;
    const MethodInfo* mRtGetHeight = nullptr;

    const MethodInfo* mCmdCtor = nullptr;
    const MethodInfo* mCmdClear = nullptr;
    const MethodInfo* mCmdBlitTex = nullptr;
    const MethodInfo* mCmdIssuePlugin = nullptr;
    const MethodInfo* mCtxExecCmd = nullptr;
    const MethodInfo* mRtidFromTex = nullptr;
    bool rtidFromTexIsCtor = false;
    int32_t rtidValSize = 0;

    const MethodInfo* mTimeGetFrameCount = nullptr;
    const MethodInfo* mTimeGetTime = nullptr;
    const MethodInfo* mTimeGetTimeScale = nullptr;
    const MethodInfo* mTimeSetTimeScale = nullptr;
    const MethodInfo* mTimeGetFixedDelta = nullptr;
    const MethodInfo* mQualGetVSync = nullptr;
    const MethodInfo* mQualSetVSync = nullptr;
    const MethodInfo* mAppGetTargetFps = nullptr;
    const MethodInfo* mAppSetTargetFps = nullptr;
    const MethodInfo* mScreenGetW = nullptr;
    const MethodInfo* mScreenGetH = nullptr;

    const MethodInfo* mScsRenderList = nullptr;
    const MethodInfo* mScsGetPlayerBounds = nullptr;
    const MethodInfo* mScsGetDofTarget = nullptr;
    FieldInfo* fScsFrameManager = nullptr;
    FieldInfo* fScsFrameResultTextures = nullptr;

    const MethodInfo* mSfmCtor1 = nullptr;
    FieldInfo* fSfmTaaJitterIdx = nullptr;
    FieldInfo* fSfmSceneFrames = nullptr;

    FieldInfo* fFrtTexColor = nullptr;
    FieldInfo* fRtrTexture = nullptr;
    FieldInfo* fRtrKind = nullptr;

    const MethodInfo* mPostDofOrMb = nullptr;
    const MethodInfo* mPresentEncode = nullptr;
    const MethodInfo* mShakeGenerate = nullptr;

    using fn_GetNativeTexPtrInjected = void* (*)(void* cachedPtr);
    fn_GetNativeTexPtrInjected icallGetNativeTexPtr = nullptr;
    FieldInfo* fObjCachedPtr = nullptr;
} g_u;

static Il2CppObject* GetRefField(Il2CppObject* obj, FieldInfo* field) {
    if (!obj || !field) return nullptr;
    return *reinterpret_cast<Il2CppObject**>(reinterpret_cast<uint8_t*>(obj) + g_il2cpp.field_get_offset(field));
}

static void SetRefField(Il2CppObject* obj, FieldInfo* field, Il2CppObject* val) {
    if (!obj || !field) return;
    *reinterpret_cast<Il2CppObject**>(reinterpret_cast<uint8_t*>(obj) + g_il2cpp.field_get_offset(field)) = val;
}

template <typename T>
static T GetValField(Il2CppObject* obj, FieldInfo* field) {
    T out{};
    if (!obj || !field) return out;
    memcpy(&out, reinterpret_cast<uint8_t*>(obj) + g_il2cpp.field_get_offset(field), sizeof(T));
    return out;
}

template <typename T>
static void SetValField(Il2CppObject* obj, FieldInfo* field, const T& val) {
    if (!obj || !field) return;
    memcpy(reinterpret_cast<uint8_t*>(obj) + g_il2cpp.field_get_offset(field), &val, sizeof(T));
}

// Runtime state & live switches
std::atomic<bool> g_vrEnabled{true};
std::atomic<bool> g_vrStarted{false};
std::atomic<bool> g_postOff{true};        // DoF/MotionBlur off by default in VR
std::atomic<bool> g_shakeOff{true};       // Screen shake off by default in VR
std::atomic<bool> g_camPosShift{true};    // True = move transform.position (fixes volumetric fog!); False = worldToCameraMatrix only (A/B switch)
std::atomic<bool> g_use21_9Fix{true};     // True = apply vertical crop ratio for 21:9 exact framing
std::atomic<bool> g_useAltFm{true};       // True = 2 per-eye SceneFrameManagers
std::atomic<bool> g_fixOverlay{true};     // True = redirect ScreenSpaceOverlay Canvases to UI/Main camera so logos & 2D text enter texColor
std::atomic<bool> g_wantProbe{false};
std::atomic<bool> g_wantDumpCanvases{false};
std::atomic<float> g_manualFocusDist{0.0f}; // >0 = manual focus distance override (0 = auto)
std::atomic<bool> g_menuBlocksGame{false};
std::atomic<bool> g_wantMenuPauseApply{false};
std::atomic<bool> g_menuPauseTarget{false};
float g_savedTimeScale = 1.0f;
bool g_timeScaleHeld = false;

// Active eye state inside Hook_PresentEncode
bool g_inMainScreenRender = false;
int g_activeEye = -1; // -1 = normal flat, 0 = Left, 1 = Right
bool g_mirrorOnEye0 = true;
bool g_submitXrOnEye1 = false;
bool g_dumpOnEye1 = false;
std::string g_dumpTag;
bool g_dumpMakeAnaglyph = false;
XrFramePose g_currentRenderPose{};
int g_lastTexColorW = 0, g_lastTexColorH = 0;

// Smoothed focus distance (camera -> player / DoF autofocus target)
float g_smoothFocusDist = 100.0f;
bool g_hasFocusDist = false;
bool g_lastFocusValid = false;
std::string g_lastFocusSrc = "none";
std::string g_lastCamSig;
std::string g_lastOffscreenSig;
int g_overlayCheckCounter = 0;

Il2CppObject* g_canvasSysType = nullptr;
uintptr_t g_canvasSysTypeGc = 0;

// One-shot diagnostic capture jobs (same-camera check or offline stereo pair)
enum class DiagJobKind { None, EyeCheck1, EyeCheck2, Stereo };
struct DiagJob {
    DiagJobKind kind = DiagJobKind::None;
    int warmupLeft = 0;
    float stereoSep = 0.064f;
    std::string tag;
};
std::mutex g_diagMtx;
DiagJob g_diagJob;

// Persistent Unity render resources (64-bit Il2CppGCHandle!)
Il2CppObject* g_eyeRT[2] = {nullptr, nullptr};
uintptr_t g_eyeRTGc[2] = {0, 0};
int g_eyeRTW = 0, g_eyeRTH = 0;
std::vector<uint8_t> g_eyeRtidBytes[2];
Il2CppObject* g_copyCmd = nullptr;
uintptr_t g_copyCmdGc = 0;
Il2CppObject* g_altFrameManager = nullptr;
uintptr_t g_altFrameManagerGc = 0;

// Render-thread handoff queues
struct PendingXrCopy {
    ID3D11Texture2D* tex[2] = {nullptr, nullptr};
    XrFramePose pose{};
};
std::mutex g_xrCopyMtx;
std::vector<PendingXrCopy> g_pendingXrCopies;

struct PendingDump {
    ID3D11Texture2D* tex[2] = {nullptr, nullptr};
    std::string tag;
    bool makeAnaglyph = false;
};
std::mutex g_dumpMtx;
std::vector<PendingDump> g_pendingDumps;

// Telemetry
uint64_t g_renderCalls = 0;
uint64_t g_vrPairs = 0;
DWORD g_lastStatTick = 0;
uint64_t g_lastStatPairs = 0;
float g_lastGameTime = 0.0f;
double g_accumEyeCpuMs = 0.0;
int g_accumEyeSamples = 0;
int g_frameCounter = 0;
bool g_loggedPresentOnce = false;
bool g_appliedPacingOnce = false;

// --- Safe IL2CPP invocation helpers ---
template <typename T>
static bool InvokeRetValue(const MethodInfo* m, void* obj, void** params, T& out) {
    if (!m) return false;
    Il2CppObject* exc = nullptr;
    Il2CppObject* res = g_il2cpp.runtime_invoke(m, obj, params, &exc);
    if (exc || !res) return false;
    void* unboxed = g_il2cpp.object_unbox(res);
    if (!unboxed) return false;
    memcpy(&out, unboxed, sizeof(T));
    return true;
}

static Il2CppObject* InvokeRetObj(const MethodInfo* m, void* obj, void** params) {
    if (!m) return nullptr;
    Il2CppObject* exc = nullptr;
    Il2CppObject* res = g_il2cpp.runtime_invoke(m, obj, params, &exc);
    if (exc) return nullptr;
    return res;
}

static bool InvokeVoid(const MethodInfo* m, void* obj, void** params) {
    if (!m) return false;
    Il2CppObject* exc = nullptr;
    g_il2cpp.runtime_invoke(m, obj, params, &exc);
    return exc == nullptr;
}

static std::string GetObjName(Il2CppObject* obj) {
    if (!obj || !g_u.mObjGetName) return "<null>";
    Il2CppObject* res = InvokeRetObj(g_u.mObjGetName, obj, nullptr);
    return res ? g_il2cpp.ToUtf8(reinterpret_cast<Il2CppString*>(res)) : "<err>";
}

static void* GetNativeTexPtr(Il2CppObject* rt) {
    if (!rt || !g_u.icallGetNativeTexPtr || !g_u.fObjCachedPtr) return nullptr;
    void* cached = GetValField<void*>(rt, g_u.fObjCachedPtr);
    return cached ? g_u.icallGetNativeTexPtr(cached) : nullptr;
}

// --- BMP dump helper on Unity render thread ---
static bool WriteBmp24(const std::string& path, int w, int h, const std::vector<uint8_t>& rgb) {
    CreateDirectoryA(g_captureDir.c_str(), nullptr);
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "wb") != 0 || !f) return false;
    int pad = (4 - (w * 3) % 4) % 4;
    int stride = w * 3 + pad;
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + stride * h;
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = -h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    fwrite(&fh, 1, sizeof(fh), f);
    fwrite(&ih, 1, sizeof(ih), f);
    std::vector<uint8_t> row(stride, 0);
    for (int y = 0; y < h; y++) {
        const uint8_t* src = &rgb[(size_t)y * w * 3];
        for (int x = 0; x < w; x++) {
            row[x * 3 + 0] = src[x * 3 + 2];
            row[x * 3 + 1] = src[x * 3 + 1];
            row[x * 3 + 2] = src[x * 3 + 0];
        }
        fwrite(row.data(), 1, stride, f);
    }
    fclose(f);
    return true;
}

static bool ReadbackD3D11(ID3D11Texture2D* tex, int& outW, int& outH, std::vector<uint8_t>& outRgb) {
    if (!tex) return false;
    ID3D11Device* dev = nullptr;
    tex->GetDevice(&dev);
    if (!dev) return false;
    ID3D11DeviceContext* ctx = nullptr;
    dev->GetImmediateContext(&ctx);
    if (!ctx) { dev->Release(); return false; }

    D3D11_TEXTURE2D_DESC td{};
    tex->GetDesc(&td);
    outW = (int)td.Width;
    outH = (int)td.Height;
    D3D11_TEXTURE2D_DESC sd = td;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    ID3D11Texture2D* stg = nullptr;
    bool ok = false;
    if (SUCCEEDED(dev->CreateTexture2D(&sd, nullptr, &stg)) && stg) {
        ctx->CopySubresourceRegion(stg, 0, 0, 0, 0, tex, 0, nullptr);
        D3D11_MAPPED_SUBRESOURCE map{};
        if (SUCCEEDED(ctx->Map(stg, 0, D3D11_MAP_READ, 0, &map)) && map.pData) {
            outRgb.resize((size_t)outW * outH * 3);
            for (int y = 0; y < outH; y++) {
                const uint8_t* s = (const uint8_t*)map.pData + (size_t)y * map.RowPitch;
                uint8_t* d = &outRgb[(size_t)y * outW * 3];
                for (int x = 0; x < outW; x++) {
                    d[x * 3 + 0] = s[x * 4 + 0];
                    d[x * 3 + 1] = s[x * 4 + 1];
                    d[x * 3 + 2] = s[x * 4 + 2];
                }
            }
            ctx->Unmap(stg, 0);
            ok = true;
        }
        stg->Release();
    }
    ctx->Release();
    dev->Release();
    return ok;
}

static void __stdcall RenderThreadCallback(int eventId) {
    if (eventId == kEventSubmitXr) {
        std::vector<PendingXrCopy> copies;
        {
            std::lock_guard<std::mutex> lk(g_xrCopyMtx);
            copies.swap(g_pendingXrCopies);
        }
        // Only copy the latest pair if multiple queued
        if (!copies.empty()) {
            auto& last = copies.back();
            g_xr.CopyFromGameRenderThread(last.tex[0], last.tex[1], last.pose);
        }
        for (auto& c : copies) {
            if (c.tex[0]) c.tex[0]->Release();
            if (c.tex[1]) c.tex[1]->Release();
        }
    } else if (eventId == kEventDumpEyes) {
        std::vector<PendingDump> jobs;
        {
            std::lock_guard<std::mutex> lk(g_dumpMtx);
            jobs.swap(g_pendingDumps);
        }
        for (auto& d : jobs) {
            int w0 = 0, h0 = 0, w1 = 0, h1 = 0;
            std::vector<uint8_t> rgb0, rgb1;
            bool ok0 = ReadbackD3D11(d.tex[0], w0, h0, rgb0);
            bool ok1 = ReadbackD3D11(d.tex[1], w1, h1, rgb1);
            if (d.tex[0]) d.tex[0]->Release();
            if (d.tex[1]) d.tex[1]->Release();
            if (!ok0 || !ok1 || w0 != w1 || h0 != h1) continue;

            WriteBmp24(g_captureDir + "\\" + d.tag + "_left.bmp", w0, h0, rgb0);
            WriteBmp24(g_captureDir + "\\" + d.tag + "_right.bmp", w0, h0, rgb1);

            size_t px = (size_t)w0 * h0, diffPx = 0;
            int maxDiff = 0;
            double sumDiff = 0.0, sumL = 0.0, sumR = 0.0;
            std::vector<uint8_t> diffImg(px * 3, 0), anaglyph(px * 3, 0);
            for (size_t i = 0; i < px; i++) {
                int lr = rgb0[i * 3 + 0], lg = rgb0[i * 3 + 1], lb = rgb0[i * 3 + 2];
                int rr = rgb1[i * 3 + 0], rg = rgb1[i * 3 + 1], rb = rgb1[i * 3 + 2];
                sumL += (lr + lg + lb) / 3.0;
                sumR += (rr + rg + rb) / 3.0;
                int dr = abs(lr - rr), dg = abs(lg - rg), db = abs(lb - rb);
                int m = (dr > dg ? dr : dg);
                if (db > m) m = db;
                if (m > 0) diffPx++;
                if (m > maxDiff) maxDiff = m;
                sumDiff += (dr + dg + db) / 3.0;
                int v = m * 8; if (v > 255) v = 255;
                diffImg[i * 3 + 0] = (uint8_t)v;
                diffImg[i * 3 + 1] = (uint8_t)(v / 2);
                if (d.makeAnaglyph) {
                    anaglyph[i * 3 + 0] = (uint8_t)lr;
                    anaglyph[i * 3 + 1] = (uint8_t)rg;
                    anaglyph[i * 3 + 2] = (uint8_t)rb;
                }
            }
            WriteBmp24(g_captureDir + "\\" + d.tag + "_diff8x.bmp", w0, h0, diffImg);
            if (d.makeAnaglyph) WriteBmp24(g_captureDir + "\\" + d.tag + "_anaglyph.bmp", w0, h0, anaglyph);
            rlog::Write("CAPTURE %s %dx%d: meanL=%.1f meanR=%.1f diffPx=%.2f%% meanAbs=%.3f maxAbs=%d",
                        d.tag.c_str(), w0, h0, sumL / (double)px, sumR / (double)px,
                        100.0 * (double)diffPx / (double)px, sumDiff / (double)px, maxDiff);
        }
    }
}

static bool MakeRtidFromTexture(Il2CppObject* tex, std::vector<uint8_t>& outBytes) {
    if (!tex || !g_u.cRenderTargetIdentifier || !g_u.mRtidFromTex || g_u.rtidValSize <= 0) return false;
    outBytes.assign((size_t)g_u.rtidValSize, 0);
    void* args[1] = { tex };
    if (!g_u.rtidFromTexIsCtor) {
        Il2CppObject* boxed = InvokeRetObj(g_u.mRtidFromTex, nullptr, args);
        if (!boxed) return false;
        void* unboxed = g_il2cpp.object_unbox(boxed);
        if (!unboxed) return false;
        memcpy(outBytes.data(), unboxed, (size_t)g_u.rtidValSize);
        return true;
    }
    return InvokeVoid(g_u.mRtidFromTex, outBytes.data(), args);
}

static bool IsUnityObjAlive(Il2CppObject* obj) {
    if (!obj) return false;
    if (!g_u.fObjCachedPtr) return true;
    return GetValField<void*>(obj, g_u.fObjCachedPtr) != nullptr;
}

static bool EnsureCopyResources(int w, int h) {
    if (!g_copyCmd && g_u.cCommandBuffer && g_u.mCmdCtor) {
        g_copyCmd = g_il2cpp.object_new(g_u.cCommandBuffer);
        if (g_copyCmd && InvokeVoid(g_u.mCmdCtor, g_copyCmd, nullptr)) {
            g_copyCmdGc = g_il2cpp.gchandle_new(g_copyCmd, false);
        } else {
            g_copyCmd = nullptr;
            return false;
        }
    }
    if (g_eyeRT[0] && g_eyeRT[1] && g_eyeRTW == w && g_eyeRTH == h) {
        bool alive0 = IsUnityObjAlive(g_eyeRT[0]);
        bool alive1 = IsUnityObjAlive(g_eyeRT[1]);
        if (alive0 && alive1) {
            bool c0 = false, c1 = false;
            InvokeRetValue(g_u.mRtIsCreated, g_eyeRT[0], nullptr, c0);
            InvokeRetValue(g_u.mRtIsCreated, g_eyeRT[1], nullptr, c1);
            if (!c0) {
                InvokeVoid(g_u.mRtCreate, g_eyeRT[0], nullptr);
                InvokeRetValue(g_u.mRtIsCreated, g_eyeRT[0], nullptr, c0);
            }
            if (!c1) {
                InvokeVoid(g_u.mRtCreate, g_eyeRT[1], nullptr);
                InvokeRetValue(g_u.mRtIsCreated, g_eyeRT[1], nullptr, c1);
            }
            void* p0 = GetNativeTexPtr(g_eyeRT[0]);
            void* p1 = GetNativeTexPtr(g_eyeRT[1]);
            if (c0 && c1 && p0 && p1) {
                return true;
            }
            rlog::Write("EYERT recreating %dx%d (created=%d/%d native=%d/%d)",
                        w, h, c0 ? 1 : 0, c1 ? 1 : 0, p0 ? 1 : 0, p1 ? 1 : 0);
        } else {
            rlog::Write("EYERT recreating %dx%d after Unity unload (alive=%d/%d)",
                        w, h, alive0 ? 1 : 0, alive1 ? 1 : 0);
        }
    }
    if (!g_u.cRenderTexture || !g_u.mRtCtor3 || !g_u.mRtCreate) return false;
    bool setFlagsOk = true;
    for (int i = 0; i < 2; i++) {
        if (g_eyeRT[i]) {
            if (IsUnityObjAlive(g_eyeRT[i])) {
                if (g_u.mRtRelease) InvokeVoid(g_u.mRtRelease, g_eyeRT[i], nullptr);
                if (g_u.mObjDestroy) {
                    void* dArgs[1] = { g_eyeRT[i] };
                    InvokeVoid(g_u.mObjDestroy, nullptr, dArgs);
                }
            }
            if (g_eyeRTGc[i]) { g_il2cpp.gchandle_free(g_eyeRTGc[i]); g_eyeRTGc[i] = 0; }
            g_eyeRT[i] = nullptr;
        }
        Il2CppObject* rt = g_il2cpp.object_new(g_u.cRenderTexture);
        if (!rt) return false;
        int depth = 0;
        void* args[3] = { &w, &h, &depth };
        if (!InvokeVoid(g_u.mRtCtor3, rt, args)) return false;
        // Mark HideAndDontSave (61 = HideInHierarchy | DontSaveInEditor | NotEditable | DontSaveInBuild | DontUnloadUnusedAsset)
        // so Unity's Resources.UnloadUnusedAssets() during level loads never destroys our eye capture RTs!
        if (g_u.mObjSetHideFlags) {
            int hideAndDontSave = 61;
            void* hfArgs[1] = { &hideAndDontSave };
            if (!InvokeVoid(g_u.mObjSetHideFlags, rt, hfArgs)) setFlagsOk = false;
        } else {
            setFlagsOk = false;
        }
        bool created = false;
        InvokeRetValue(g_u.mRtCreate, rt, nullptr, created);
        g_eyeRT[i] = rt;
        g_eyeRTGc[i] = g_il2cpp.gchandle_new(rt, false);
        if (!MakeRtidFromTexture(rt, g_eyeRtidBytes[i])) return false;
    }
    g_eyeRTW = w;
    g_eyeRTH = h;
    rlog::Write("EYERT allocated %dx%d x2 (hideFlags=%d)", w, h, setFlagsOk ? 61 : 0);
    g_xr.ResizeStageTextures(w, h);
    return true;
}

static bool EnsureAltFrameManager(Il2CppObject* scsPipeline) {
    if (g_altFrameManager) return true;
    if (!scsPipeline || !g_u.cSceneFrameManager || !g_u.mSfmCtor1) return false;
    int count = 2;
    if (g_u.fScsFrameManager && g_u.fSfmSceneFrames) {
        Il2CppObject* origFm = GetRefField(scsPipeline, g_u.fScsFrameManager);
        if (origFm) {
            auto* arr = reinterpret_cast<Il2CppArray*>(GetRefField(origFm, g_u.fSfmSceneFrames));
            if (arr && arr->max_length > 0 && arr->max_length <= 8) count = (int)arr->max_length;
        }
    }
    Il2CppObject* fm = g_il2cpp.object_new(g_u.cSceneFrameManager);
    if (!fm) return false;
    void* args[1] = { &count };
    if (!InvokeVoid(g_u.mSfmCtor1, fm, args)) return false;
    g_altFrameManager = fm;
    g_altFrameManagerGc = g_il2cpp.gchandle_new(fm, false);
    rlog::Write("ALTFM second SceneFrameManager ready (frameCount=%d)", count);
    return true;
}

static std::vector<Il2CppObject*> ExtractCameraList(Il2CppObject* listObj) {
    std::vector<Il2CppObject*> out;
    if (!listObj) return out;
    FieldInfo* fItems = g_il2cpp.class_get_field_from_name(listObj->klass, "_items");
    FieldInfo* fSize  = g_il2cpp.class_get_field_from_name(listObj->klass, "_size");
    if (!fItems || !fSize) return out;
    auto* items = reinterpret_cast<Il2CppArray*>(GetRefField(listObj, fItems));
    int32_t size = GetValField<int32_t>(listObj, fSize);
    if (!items || size <= 0) return out;
    if ((uintptr_t)size > items->max_length) size = (int32_t)items->max_length;
    auto** elems = reinterpret_cast<Il2CppObject**>(reinterpret_cast<uint8_t*>(items) + sizeof(Il2CppArray));
    for (int32_t i = 0; i < size && i < 64; i++) {
        if (elems[i]) out.push_back(elems[i]);
    }
    return out;
}

static bool CamHasTargetTexture(Il2CppObject* cam) {
    if (!cam || !g_u.mCamGetTargetTex) return false;
    Il2CppObject* rt = InvokeRetObj(g_u.mCamGetTargetTex, cam, nullptr);
    return IsUnityObjAlive(rt);
}

static Il2CppObject* PickSceneCamera(const std::vector<Il2CppObject*>& cams) {
    for (auto* c : cams) {
        if (!IsUnityObjAlive(c) || CamHasTargetTexture(c)) continue;
        bool ortho = false;
        int ctype = 0;
        InvokeRetValue(g_u.mCamGetOrtho, c, nullptr, ortho);
        InvokeRetValue(g_u.mCamGetCameraType, c, nullptr, ctype);
        std::string n = GetObjName(c);
        if (ctype != 1 || ortho) continue;
        if (n.find("UI") == std::string::npos && n.find("ui") == std::string::npos) return c;
    }
    return nullptr;
}

static Il2CppObject* PickOverlayUiCamera(const std::vector<Il2CppObject*>& screenCams) {
    Il2CppObject* clearUi = nullptr;
    Il2CppObject* anyUi = nullptr;
    Il2CppObject* firstCam = nullptr;
    for (auto* c : screenCams) {
        if (!IsUnityObjAlive(c)) continue;
        int ctype = 0;
        InvokeRetValue(g_u.mCamGetCameraType, c, nullptr, ctype);
        if (ctype != 1) continue;
        if (!firstCam) firstCam = c;
        std::string n = GetObjName(c);
        if (n.find("ClearUI") != std::string::npos) { clearUi = c; break; }
        if (!anyUi && (n.find("UI") != std::string::npos || n.find("ui") != std::string::npos)) anyUi = c;
    }
    if (clearUi) return clearUi;
    if (anyUi) return anyUi;
    return firstCam;
}

static void RedirectOverlayCanvases(const std::vector<Il2CppObject*>& screenCams, bool logAll) {
    if (!g_canvasSysType || (!g_u.mObjFindByType && !g_u.mObjFindOfType) || !g_u.mCanvasGetRenderMode) return;
    if (!g_fixOverlay.load() && !logAll) return;

    Il2CppObject* arrObj = nullptr;
    if (g_u.mObjFindByType) {
        int sortNone = 0; // FindObjectsSortMode.None
        void* args[2] = { g_canvasSysType, &sortNone };
        arrObj = InvokeRetObj(g_u.mObjFindByType, nullptr, args);
    } else if (g_u.mObjFindOfType) {
        void* args[1] = { g_canvasSysType };
        arrObj = InvokeRetObj(g_u.mObjFindOfType, nullptr, args);
    }
    if (!arrObj) return;

    auto* arr = reinterpret_cast<Il2CppArray*>(arrObj);
    uintptr_t count = arr->max_length;
    if (count == 0 || count > 256) return;
    auto** elems = reinterpret_cast<Il2CppObject**>(reinterpret_cast<uint8_t*>(arr) + sizeof(Il2CppArray));

    Il2CppObject* targetCam = PickOverlayUiCamera(screenCams);
    std::string targetCamName = targetCam ? GetObjName(targetCam) : "<none>";

    for (uintptr_t i = 0; i < count; i++) {
        Il2CppObject* cv = elems[i];
        if (!IsUnityObjAlive(cv)) continue;
        bool isRoot = true;
        if (g_u.mCanvasGetIsRoot) InvokeRetValue(g_u.mCanvasGetIsRoot, cv, nullptr, isRoot);
        if (!isRoot) continue;

        int mode = -1, order = 0, layer = 0;
        InvokeRetValue(g_u.mCanvasGetRenderMode, cv, nullptr, mode);
        if (g_u.mCanvasGetSortOrder) InvokeRetValue(g_u.mCanvasGetSortOrder, cv, nullptr, order);
        if (g_u.mCompGetGameObj && g_u.mGoGetLayer) {
            Il2CppObject* go = InvokeRetObj(g_u.mCompGetGameObj, cv, nullptr);
            if (IsUnityObjAlive(go)) InvokeRetValue(g_u.mGoGetLayer, go, nullptr, layer);
        }
        Il2CppObject* wcam = g_u.mCanvasGetWorldCam ? InvokeRetObj(g_u.mCanvasGetWorldCam, cv, nullptr) : nullptr;
        std::string cname = GetObjName(cv);
        std::string wcamName = IsUnityObjAlive(wcam) ? GetObjName(wcam) : "<null>";

        if (logAll) {
            rlog::Write("CANVAS '%s' mode=%d layer=%d order=%d worldCam='%s'",
                        cname.c_str(), mode, layer, order, wcamName.c_str());
        }

        if (g_fixOverlay.load() && mode == 0 && targetCam && g_u.mCanvasSetRenderMode && g_u.mCanvasSetWorldCam) {
            // Ensure targetCam renders this canvas's layer
            if (g_u.mCamGetCullingMask && g_u.mCamSetCullingMask && layer >= 0 && layer < 32) {
                int mask = 0;
                if (InvokeRetValue(g_u.mCamGetCullingMask, targetCam, nullptr, mask)) {
                    int bit = (1 << layer);
                    if ((mask & bit) == 0) {
                        int newMask = mask | bit;
                        void* mArg[1] = { &newMask };
                        InvokeVoid(g_u.mCamSetCullingMask, targetCam, mArg);
                        rlog::Write("OVERLAY mask added layer %d to '%s' (0x%x -> 0x%x)",
                                    layer, targetCamName.c_str(), mask, newMask);
                    }
                }
            }

            float nearP = 0.1f, farP = 100.0f;
            InvokeRetValue(g_u.mCamGetNear, targetCam, nullptr, nearP);
            InvokeRetValue(g_u.mCamGetFar, targetCam, nullptr, farP);
            float minD = fmaxf(nearP + 0.05f, 0.1f);
            float maxD = fmaxf(minD, farP - 0.1f);
            float planeDist = fminf(maxD, fmaxf(minD, nearP + 1.0f));

            int modeCam = 1; // RenderMode.ScreenSpaceCamera
            void* aMode[1] = { &modeCam };
            void* aCam[1]  = { targetCam };
            void* aDist[1] = { &planeDist };
            InvokeVoid(g_u.mCanvasSetRenderMode, cv, aMode);
            InvokeVoid(g_u.mCanvasSetWorldCam, cv, aCam);
            if (g_u.mCanvasSetPlaneDist) InvokeVoid(g_u.mCanvasSetPlaneDist, cv, aDist);

            rlog::Write("OVERLAY->CAM '%s' (layer=%d order=%d) -> '%s' (planeDist=%.2f near=%.2f far=%.1f)",
                        cname.c_str(), layer, order, targetCamName.c_str(), planeDist, nearP, farP);
        }
    }
}

static bool UpdateFocusDistance(Il2CppObject* scsPipeline, Il2CppObject* cam, float& outDist, std::string& outSrc) {
    float manual = g_manualFocusDist.load();
    if (manual > 0.5f) {
        g_smoothFocusDist = manual;
        g_hasFocusDist = true;
        outDist = manual;
        outSrc = "manual";
        return true;
    }
    if (!scsPipeline || !cam || !g_u.mCompGetTransform) {
        g_hasFocusDist = false;
        outDist = g_smoothFocusDist;
        outSrc = "none";
        return false;
    }
    Il2CppObject* tr = InvokeRetObj(g_u.mCompGetTransform, cam, nullptr);
    if (!IsUnityObjAlive(tr)) {
        g_hasFocusDist = false;
        outDist = g_smoothFocusDist;
        outSrc = "none";
        return false;
    }
    Vec3 camPos{}, camFwd{};
    if (!InvokeRetValue(g_u.mTransGetPosition, tr, nullptr, camPos) ||
        !InvokeRetValue(g_u.mTransGetForward, tr, nullptr, camFwd)) {
        g_hasFocusDist = false;
        outDist = g_smoothFocusDist;
        outSrc = "none";
        return false;
    }

    auto acceptProj = [&](float proj, const char* src) -> bool {
        if (proj > 1.0f && proj < 350.0f) {
            if (!g_hasFocusDist || fabsf(proj - g_smoothFocusDist) > g_smoothFocusDist * 0.20f) {
                g_smoothFocusDist = proj;
                g_hasFocusDist = true;
            } else {
                g_smoothFocusDist = g_smoothFocusDist * 0.85f + proj * 0.15f;
            }
            outDist = g_smoothFocusDist;
            outSrc = src;
            return true;
        }
        return false;
    };

    // 1. Live PlayerCharacterBounds — ONLY valid when bounding box is non-empty!
    if (g_u.mScsGetPlayerBounds) {
        Bounds pb{};
        if (InvokeRetValue(g_u.mScsGetPlayerBounds, scsPipeline, nullptr, pb)) {
            float extSum = fabsf(pb.extents.x) + fabsf(pb.extents.y) + fabsf(pb.extents.z);
            if (extSum > 0.05f) {
                float proj = (pb.center.x - camPos.x) * camFwd.x +
                             (pb.center.y - camPos.y) * camFwd.y +
                             (pb.center.z - camPos.z) * camFwd.z;
                if (acceptProj(proj, "player")) return true;
            }
        }
    }

    // 2. Fallback: live DofAutofocusTarget (Transform) used in cutscenes & focused shots
    if (g_u.mScsGetDofTarget) {
        Il2CppObject* dofTr = InvokeRetObj(g_u.mScsGetDofTarget, scsPipeline, nullptr);
        if (IsUnityObjAlive(dofTr)) {
            Vec3 dofPos{};
            if (InvokeRetValue(g_u.mTransGetPosition, dofTr, nullptr, dofPos)) {
                float proj = (dofPos.x - camPos.x) * camFwd.x +
                             (dofPos.y - camPos.y) * camFwd.y +
                             (dofPos.z - camPos.z) * camFwd.z;
                if (acceptProj(proj, "dof")) return true;
            }
        }
    }

    // Neither player nor DoF target active (Main Menu, logos, wide unanchored shots) -> flat clean stage!
    g_hasFocusDist = false;
    outDist = 0.0f;
    outSrc = "none";
    return false;
}

static void SyncConfigToRuntime() {
    VrConfig c;
    { std::lock_guard<std::mutex> lk(g_cfgMtx); c = g_cfg; }
    g_postOff.store(!c.depthOfField);
    g_shakeOff.store(!c.screenShake);
    g_xr.UpdateConfig(c);
    g_menu.UpdateConfig(c);
}

static void ApplyPacingSettings(bool vrActive) {
    if (!vrActive) return;
    if (g_u.mQualSetVSync) {
        int v = 0;
        void* args[1] = { &v };
        InvokeVoid(g_u.mQualSetVSync, nullptr, args);
    }
    if (g_u.mAppSetTargetFps) {
        int fps = -1;
        void* args[1] = { &fps };
        InvokeVoid(g_u.mAppSetTargetFps, nullptr, args);
    }
    if (!g_appliedPacingOnce) {
        g_appliedPacingOnce = true;
        rlog::Write("PACING forced Unity vSyncCount=0, targetFrameRate=-1 (headset owns pacing)");
    }
}

static void CheckCommands() {
    if (GetFileAttributesA(g_cmdPath.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    std::ifstream ifs(g_cmdPath);
    if (!ifs.is_open()) return;
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(ifs, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) lines.push_back(line);
    }
    ifs.close();
    DeleteFileA(g_cmdPath.c_str());

    for (const auto& cmd : lines) {
        rlog::Write("CMD: %s", cmd.c_str());
        if (cmd == "probe") g_wantProbe.store(true);
        else if (cmd == "recenter") g_xr.RequestRecenter();
        else if (cmd == "menu") g_menu.SetOpen(!g_menu.IsOpen());
        else if (cmd == "vr 0") g_vrEnabled.store(false);
        else if (cmd == "vr 1") g_vrEnabled.store(true);
        else if (cmd == "post_off") { { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.depthOfField = false; } SyncConfigToRuntime(); }
        else if (cmd == "post_on")  { { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.depthOfField = true;  } SyncConfigToRuntime(); }
        else if (cmd == "shake 0")  { { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.screenShake = false;  } SyncConfigToRuntime(); }
        else if (cmd == "shake 1")  { { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.screenShake = true;   } SyncConfigToRuntime(); }
        else if (cmd == "cam_pos_shift 0") { g_camPosShift.store(false); rlog::Write("SWITCH cam_pos_shift = 0 (worldToCameraMatrix only)"); }
        else if (cmd == "cam_pos_shift 1") { g_camPosShift.store(true);  rlog::Write("SWITCH cam_pos_shift = 1 (transform.position shifted)"); }
        else if (cmd == "cropfix 0") { g_use21_9Fix.store(false); rlog::Write("SWITCH cropfix = 0"); }
        else if (cmd == "cropfix 1") { g_use21_9Fix.store(true);  rlog::Write("SWITCH cropfix = 1"); }
        else if (cmd == "altfm 0")   { g_useAltFm.store(false);   rlog::Write("SWITCH altfm = 0"); }
        else if (cmd == "altfm 1")   { g_useAltFm.store(true);    rlog::Write("SWITCH altfm = 1"); }
        else if (cmd == "fix_overlay 0") { g_fixOverlay.store(false); rlog::Write("SWITCH fix_overlay = 0"); }
        else if (cmd == "fix_overlay 1") { g_fixOverlay.store(true); g_wantDumpCanvases.store(true); rlog::Write("SWITCH fix_overlay = 1"); }
        else if (cmd == "dump_canvases") { g_wantDumpCanvases.store(true); }
        else if (cmd.rfind("focus ", 0) == 0) {
            float fd = (float)atof(cmd.c_str() + 6);
            g_manualFocusDist.store(fd);
            rlog::Write("SWITCH focus override = %.2f (0=auto)", fd);
        }
        else if (cmd == "layer 0" || cmd == "layer 1" || cmd == "layer 2") {
            { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.pictureMode = (cmd[6] == '0') ? 2 : 1; }
            SyncConfigToRuntime();
        } else if (cmd.rfind("surround ", 0) == 0) {
            { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.surround = atoi(cmd.c_str() + 9); }
            SyncConfigToRuntime();
        } else if (cmd.rfind("worldscale ", 0) == 0) {
            { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.worldScale = fmaxf(0.20f, (float)atof(cmd.c_str() + 11)); }
            SyncConfigToRuntime();
        } else if (cmd.rfind("popout ", 0) == 0) {
            { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.popOut = (float)atof(cmd.c_str() + 7); }
            SyncConfigToRuntime();
        } else if (cmd.rfind("sharpen ", 0) == 0) {
            { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.sharpen = (float)atof(cmd.c_str() + 8); }
            SyncConfigToRuntime();
        } else if (cmd.rfind("stage ", 0) == 0) {
            float w = 2.2f, d = 1.15f;
            std::istringstream iss(cmd.substr(6));
            iss >> w >> d;
            { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg.stageWidth = w; g_cfg.stageDistance = d; }
            SyncConfigToRuntime();
        } else if (cmd == "xrshot") {
            CreateDirectoryA(g_captureDir.c_str(), nullptr);
            g_xr.RequestEyeDump(g_captureDir + "\\xrshot");
        } else if (cmd == "eyecheck 1") {
            std::lock_guard<std::mutex> lk(g_diagMtx);
            g_diagJob = { DiagJobKind::EyeCheck1, 0, 0.0f, "eyecheck1" };
        } else if (cmd == "eyecheck 2") {
            std::lock_guard<std::mutex> lk(g_diagMtx);
            g_diagJob = { DiagJobKind::EyeCheck2, 4, 0.0f, "eyecheck2" };
        } else if (cmd.rfind("stereo", 0) == 0) {
            float sep = 0.064f;
            std::istringstream iss(cmd.substr(6));
            iss >> sep;
            char tb[64];
            snprintf(tb, sizeof(tb), "stereo_p%d_%.3f", g_camPosShift.load() ? 1 : 0, sep);
            std::lock_guard<std::mutex> lk(g_diagMtx);
            g_diagJob = { DiagJobKind::Stereo, 4, sep, tb };
        }
    }
}

// --- Hook PresentToCameraRTPass.Encode: capture _frameResultTextures.texColor on GPU ---
using fn_PresentEncode = void (*)(Il2CppObject* self, uint64_t* ctxRef, Il2CppObject* frameResultTextures, void* coreParamsRef, const MethodInfo* method);
fn_PresentEncode orig_PresentEncode = nullptr;

static void Hook_PresentEncode(Il2CppObject* self, uint64_t* ctxRef, Il2CppObject* frameResultTextures, void* coreParamsRef, const MethodInfo* method) {
    if (!frameResultTextures || !g_u.fFrtTexColor || !g_inMainScreenRender) {
        orig_PresentEncode(self, ctxRef, frameResultTextures, coreParamsRef, method);
        return;
    }

    size_t texColorOff = g_il2cpp.field_get_offset(g_u.fFrtTexColor);
    uint8_t* texColorStruct = reinterpret_cast<uint8_t*>(frameResultTextures) + texColorOff;
    size_t relTex = g_u.fRtrTexture ? (g_il2cpp.field_get_offset(g_u.fRtrTexture) - sizeof(Il2CppObject)) : 0;
    Il2CppObject* srcTex = *reinterpret_cast<Il2CppObject**>(texColorStruct + relTex);

    int w = 0, h = 0;
    if (srcTex && g_u.mRtGetWidth && g_u.mRtGetHeight) {
        if (InvokeRetValue(g_u.mRtGetWidth, srcTex, nullptr, w) && InvokeRetValue(g_u.mRtGetHeight, srcTex, nullptr, h)) {
            int scrW = 0, scrH = 0;
            if (g_u.mScreenGetW) InvokeRetValue(g_u.mScreenGetW, nullptr, nullptr, scrW);
            if (g_u.mScreenGetH) InvokeRetValue(g_u.mScreenGetH, nullptr, nullptr, scrH);
            // Ignore auxiliary offscreen/square RTs (e.g. 1024x1024 cutscene screen RT on a 2560x1440 display)
            bool looksOffscreen = (scrW > 64 && scrH > 64 && ((w == h && scrW > scrH) || w < scrW / 2));
            if (w > 64 && h > 64 && !looksOffscreen) {
                g_lastTexColorW = w;
                g_lastTexColorH = h;
            }
        }
    }
    if (!g_loggedPresentOnce && g_lastTexColorW > 64) {
        g_loggedPresentOnce = true;
        rlog::Write("PRESENT first call: srcTex=%p size=%dx%d", srcTex, g_lastTexColorW, g_lastTexColorH);
    }

    if (g_activeEye >= 0 && g_activeEye <= 1 && ctxRef && srcTex && g_copyCmd && IsUnityObjAlive(g_eyeRT[g_activeEye]) &&
        w == g_eyeRTW && h == g_eyeRTH) {
        int eye = g_activeEye;

        // Present desktop mirror FIRST on eye 0 while Unity's render target & Y-flip state is 100% untouched!
        if (eye == 0 && g_mirrorOnEye0) {
            orig_PresentEncode(self, ctxRef, frameResultTextures, coreParamsRef, method);
        }

        InvokeVoid(g_u.mCmdClear, g_copyCmd, nullptr);

        void* dstRtidPtr = g_eyeRtidBytes[eye].data();
        void* blitArgs[2] = { srcTex, dstRtidPtr };
        bool blitted = InvokeVoid(g_u.mCmdBlitTex, g_copyCmd, blitArgs);

        if (blitted && eye == 1 && g_u.mCmdIssuePlugin) {
            void* p0 = GetNativeTexPtr(g_eyeRT[0]);
            void* p1 = GetNativeTexPtr(g_eyeRT[1]);
            if (g_submitXrOnEye1) {
                ID3D11Texture2D *t0 = nullptr, *t1 = nullptr;
                if (p0) reinterpret_cast<IUnknown*>(p0)->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t0);
                if (p1) reinterpret_cast<IUnknown*>(p1)->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t1);
                if (t0 && t1) {
                    {
                        std::lock_guard<std::mutex> lk(g_xrCopyMtx);
                        g_pendingXrCopies.push_back({ {t0, t1}, g_currentRenderPose });
                    }
                    void* cb = (void*)&RenderThreadCallback;
                    int evId = kEventSubmitXr;
                    void* evArgs[2] = { &cb, &evId };
                    InvokeVoid(g_u.mCmdIssuePlugin, g_copyCmd, evArgs);
                } else {
                    static int missLogs = 0;
                    if (missLogs++ < 10) {
                        rlog::Write("PRESENT submit skipped: p0=%p p1=%p t0=%p t1=%p alive=%d/%d",
                                    p0, p1, t0, t1,
                                    IsUnityObjAlive(g_eyeRT[0]) ? 1 : 0,
                                    IsUnityObjAlive(g_eyeRT[1]) ? 1 : 0);
                    }
                    if (t0) t0->Release();
                    if (t1) t1->Release();
                }
            }
            if (g_dumpOnEye1) {
                ID3D11Texture2D *t0 = nullptr, *t1 = nullptr;
                if (p0) reinterpret_cast<IUnknown*>(p0)->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t0);
                if (p1) reinterpret_cast<IUnknown*>(p1)->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t1);
                if (t0 && t1) {
                    {
                        std::lock_guard<std::mutex> lk(g_dumpMtx);
                        g_pendingDumps.push_back({ {t0, t1}, g_dumpTag, g_dumpMakeAnaglyph });
                    }
                    void* cb = (void*)&RenderThreadCallback;
                    int evId = kEventDumpEyes;
                    void* evArgs[2] = { &cb, &evId };
                    InvokeVoid(g_u.mCmdIssuePlugin, g_copyCmd, evArgs);
                } else {
                    if (t0) t0->Release();
                    if (t1) t1->Release();
                }
            }
        }

        if (blitted && g_u.mCtxExecCmd) {
            void* execArgs[1] = { g_copyCmd };
            InvokeVoid(g_u.mCtxExecCmd, ctxRef, execArgs);
        }
        return;
    }

    orig_PresentEncode(self, ctxRef, frameResultTextures, coreParamsRef, method);
}

// --- Main stereo entry: ScsRenderPipeline.Render(List<Camera>) ---
using fn_ScsRender = void (*)(Il2CppObject* self, uint64_t context, Il2CppObject* cameras, const MethodInfo* method);
fn_ScsRender orig_ScsRenderList = nullptr;

static void Hook_ScsRenderList(Il2CppObject* self, uint64_t context, Il2CppObject* cameras, const MethodInfo* method) {
    g_renderCalls++;

    auto cams = ExtractCameraList(cameras);
    std::vector<Il2CppObject*> screenCams;
    screenCams.reserve(cams.size());
    for (auto* c : cams) {
        if (IsUnityObjAlive(c) && !CamHasTargetTexture(c)) screenCams.push_back(c);
    }

    // Offscreen render-to-texture pass (e.g. 1024x1024 cutscene screen RT): pass through untouched!
    if (screenCams.empty()) {
        std::string osig;
        for (auto* c : cams) {
            int pw = 0, ph = 0;
            InvokeRetValue(g_u.mCamGetPixelW, c, nullptr, pw);
            InvokeRetValue(g_u.mCamGetPixelH, c, nullptr, ph);
            osig += GetObjName(c) + "(" + std::to_string(pw) + "x" + std::to_string(ph) + ") ";
        }
        if (!osig.empty() && osig != g_lastOffscreenSig) {
            g_lastOffscreenSig = osig;
            rlog::Write("OFFSCREEN skip: %s", osig.c_str());
        }
        bool prevMain = g_inMainScreenRender;
        int prevEye = g_activeEye;
        g_inMainScreenRender = false;
        g_activeEye = -1;
        orig_ScsRenderList(self, context, cameras, method);
        g_inMainScreenRender = prevMain;
        g_activeEye = prevEye;
        return;
    }

    struct MainRenderScope {
        bool prev;
        MainRenderScope() : prev(g_inMainScreenRender) { g_inMainScreenRender = true; }
        ~MainRenderScope() { g_inMainScreenRender = prev; }
    } mainScope;

    g_frameCounter++;
    if (g_frameCounter % 15 == 0) CheckCommands();

    // Poll VR menu input & apply main-thread pause/unpause cleanly
    g_menu.PollInput();
    if (g_wantMenuPauseApply.exchange(false)) {
        bool wantPause = g_menuPauseTarget.load();
        if (wantPause && !g_timeScaleHeld && g_u.mTimeGetTimeScale && g_u.mTimeSetTimeScale) {
            InvokeRetValue(g_u.mTimeGetTimeScale, nullptr, nullptr, g_savedTimeScale);
            float zero = 0.0f;
            void* a[1] = { &zero };
            InvokeVoid(g_u.mTimeSetTimeScale, nullptr, a);
            g_timeScaleHeld = true;
        } else if (!wantPause && g_timeScaleHeld && g_u.mTimeSetTimeScale) {
            void* a[1] = { &g_savedTimeScale };
            InvokeVoid(g_u.mTimeSetTimeScale, nullptr, a);
            g_timeScaleHeld = false;
        }
    }

    // Auto-start OpenXR once the first rendered frame tells us texColor dimensions
    if (!g_vrStarted.load() && g_cfg.autoStart && g_frameCounter >= 120 && g_lastTexColorW > 64) {
        g_vrStarted.store(true);
        VrConfig startCfg;
        { std::lock_guard<std::mutex> lk(g_cfgMtx); startCfg = g_cfg; }
        rlog::Write("VR starting OpenXR host (initial stage %dx%d, worldScale=%.2f, stage=%.2fm @ %.2fm)",
                    g_lastTexColorW, g_lastTexColorH, startCfg.worldScale, startCfg.stageWidth, startCfg.stageDistance);
        g_xr.Start(g_modDir, startCfg, g_lastTexColorW, g_lastTexColorH,
                   [](ID3D11Device* d, ID3D11DeviceContext* c, int w, int h, bool& vis) {
                       g_menu.DrawD3D11(d, c, w, h, vis);
                   });
    }

    Il2CppObject* cam = PickSceneCamera(screenCams);

    // Evaluate focus distance & source before scene-change logging
    float focusDist = 0.0f;
    std::string focusSrc = "none";
    bool hasValidFocus = (cam != nullptr) && UpdateFocusDistance(self, cam, focusDist, focusSrc);
    g_lastFocusValid = hasValidFocus;
    g_lastFocusSrc = focusSrc;

    // Detect camera list or focus-mode transitions and log once + refresh overlay canvas redirect
    std::string camSig = focusSrc + "|";
    for (auto* c : cams) {
        int pw = 0, ph = 0;
        bool ortho = false;
        InvokeRetValue(g_u.mCamGetPixelW, c, nullptr, pw);
        InvokeRetValue(g_u.mCamGetPixelH, c, nullptr, ph);
        InvokeRetValue(g_u.mCamGetOrtho, c, nullptr, ortho);
        camSig += GetObjName(c) + (CamHasTargetTexture(c) ? "[RT]" : "") + (ortho ? "[O]" : "[P]") +
                  std::to_string(pw) + "x" + std::to_string(ph) + ";";
    }
    bool camChanged = (camSig != g_lastCamSig);
    bool wantDumpCv = g_wantDumpCanvases.exchange(false);
    if (camChanged) {
        g_lastCamSig = camSig;
        rlog::Write("SCENE cams=%zu screen=%zu sceneCam='%s' focus=%s(%.1f) stage=%dx%d",
                    cams.size(), screenCams.size(), cam ? GetObjName(cam).c_str() : "<none>",
                    focusSrc.c_str(), focusDist, g_lastTexColorW, g_lastTexColorH);
        for (size_t i = 0; i < cams.size(); i++) {
            auto* c = cams[i];
            int pw = 0, ph = 0, ctype = 0, mask = 0;
            bool ortho = false;
            float fov = 0.0f;
            InvokeRetValue(g_u.mCamGetPixelW, c, nullptr, pw);
            InvokeRetValue(g_u.mCamGetPixelH, c, nullptr, ph);
            InvokeRetValue(g_u.mCamGetOrtho, c, nullptr, ortho);
            InvokeRetValue(g_u.mCamGetCameraType, c, nullptr, ctype);
            InvokeRetValue(g_u.mCamGetFov, c, nullptr, fov);
            InvokeRetValue(g_u.mCamGetCullingMask, c, nullptr, mask);
            rlog::Write("  CAM[%zu] '%s' type=%d ortho=%d rt=%d px=%dx%d fov=%.1f mask=0x%x",
                        i, GetObjName(c).c_str(), ctype, ortho ? 1 : 0, CamHasTargetTexture(c) ? 1 : 0,
                        pw, ph, fov, mask);
        }
    }

    g_overlayCheckCounter++;
    if (camChanged || wantDumpCv || (g_overlayCheckCounter % 45 == 0)) {
        RedirectOverlayCanvases(screenCams, camChanged || wantDumpCv);
    }

    if (g_wantProbe.exchange(false)) {
        auto xs = g_xr.GetStats();
        int vsync = -1, tfps = -2;
        InvokeRetValue(g_u.mQualGetVSync, nullptr, nullptr, vsync);
        InvokeRetValue(g_u.mAppGetTargetFps, nullptr, nullptr, tfps);
        Bounds pb{};
        if (g_u.mScsGetPlayerBounds) InvokeRetValue(g_u.mScsGetPlayerBounds, self, nullptr, pb);
        Il2CppObject* dofTr = g_u.mScsGetDofTarget ? InvokeRetObj(g_u.mScsGetDofTarget, self, nullptr) : nullptr;
        rlog::Write("PROBE texColor=%dx%d cams=%zu screen=%zu focus=%s(%.2f) pbExt=(%.2f,%.2f,%.2f) dof='%s' vsync=%d tfps=%d xr=%d/%d rt=%s",
                    g_lastTexColorW, g_lastTexColorH, cams.size(), screenCams.size(),
                    focusSrc.c_str(), focusDist, pb.extents.x, pb.extents.y, pb.extents.z,
                    IsUnityObjAlive(dofTr) ? GetObjName(dofTr).c_str() : "<null>",
                    vsync, tfps, xs.state, xs.sessionState, xs.runtimeName.c_str());
        RedirectOverlayCanvases(screenCams, true);
    }

    // Check periodic stats (every 5 seconds)
    DWORD now = GetTickCount();
    if (g_lastStatTick == 0) {
        g_lastStatTick = now;
        InvokeRetValue(g_u.mTimeGetTime, nullptr, nullptr, g_lastGameTime);
    } else if (now - g_lastStatTick >= 5000) {
        double secs = (now - g_lastStatTick) / 1000.0;
        float curGameTime = g_lastGameTime;
        InvokeRetValue(g_u.mTimeGetTime, nullptr, nullptr, curGameTime);
        float gameSpeed = (secs > 0.1) ? (float)((curGameTime - g_lastGameTime) / secs) : 1.0f;
        float pairFps = (float)((g_vrPairs - g_lastStatPairs) / secs);
        float avgCpu = g_accumEyeSamples > 0 ? (float)(g_accumEyeCpuMs / g_accumEyeSamples) : 0.0f;
        auto xs = g_xr.GetStats();

        VrLiveMetrics lm{ pairFps, avgCpu, gameSpeed, focusDist, g_lastTexColorW, g_lastTexColorH };
        g_menu.UpdateMetrics(lm, xs);

        rlog::Write("PERF pairs=%.1f/s eyeCpu=%.2fms gameSpeed=%.2fx focus=%s(%.1f) stage=%dx%d xrState=%d sess=%d xrFrames=%llu pairs=%llu rep=%llu",
                    pairFps, avgCpu, gameSpeed, focusSrc.c_str(), focusDist, g_lastTexColorW, g_lastTexColorH,
                    xs.state, xs.sessionState, xs.xrFrames, xs.submittedPairs, xs.repeatedPairs);

        g_lastStatTick = now;
        g_lastStatPairs = g_vrPairs;
        g_lastGameTime = curGameTime;
        g_accumEyeCpuMs = 0.0;
        g_accumEyeSamples = 0;
    }

    // Check diagnostic one-shot capture job
    DiagJob diag{};
    bool hasDiag = false;
    {
        std::lock_guard<std::mutex> lk(g_diagMtx);
        if (g_diagJob.kind != DiagJobKind::None) {
            diag = g_diagJob;
            hasDiag = true;
            if (g_diagJob.warmupLeft > 0) g_diagJob.warmupLeft--;
            else g_diagJob.kind = DiagJobKind::None;
        }
    }

    bool doVr = g_vrEnabled.load() && g_xr.IsReady();
    XrFramePose pose{};
    bool xrFrameReady = false;
    if (doVr) {
        ApplyPacingSettings(true);
        xrFrameReady = g_xr.BeginGameFrame(pose, 20);
        if (!xrFrameReady || !pose.shouldRender) doVr = false;
    }

    if (!doVr && !hasDiag) {
        orig_ScsRenderList(self, context, cameras, method);
        return;
    }

    int rtW = g_lastTexColorW > 64 ? g_lastTexColorW : 1920;
    int rtH = g_lastTexColorH > 64 ? g_lastTexColorH : 1080;
    if (!EnsureCopyResources(rtW, rtH)) {
        orig_ScsRenderList(self, context, cameras, method);
        return;
    }

    bool wantAltFm = g_useAltFm.load();
    if (hasDiag && diag.kind == DiagJobKind::EyeCheck1) wantAltFm = false;
    if (wantAltFm && !EnsureAltFrameManager(self)) wantAltFm = false;

    VrConfig localCfg;
    { std::lock_guard<std::mutex> lk(g_cfgMtx); localCfg = g_cfg; }

    Il2CppObject* savedFm = GetRefField(self, g_u.fScsFrameManager);
    if (wantAltFm && savedFm && g_altFrameManager && g_u.fSfmTaaJitterIdx) {
        int jit = GetValField<int>(savedFm, g_u.fSfmTaaJitterIdx);
        SetValField<int>(g_altFrameManager, g_u.fSfmTaaJitterIdx, jit);
    }

    // Only apply 3D stereo eye offsets when we have a perspective scene camera AND a valid focus anchor!
    // Without a valid focus anchor (e.g. Main Menu / splash / unanchored shot), render cleanly flat on the stage.
    bool applyStereo3D = (cam != nullptr) && (hasValidFocus || (hasDiag && diag.kind == DiagJobKind::Stereo));
    float effectiveFocus = hasValidFocus ? focusDist : 25.0f;

    Il2CppObject* camTr = nullptr;
    Vec3 origPos{}, camRight{1,0,0}, camUp{0,1,0}, camFwd{0,0,1};
    Mat4 origView{}, origProj{};
    float nearP = 0.1f, vertCropRatio = 1.0f, unitsPerMetre = 50.0f;

    const float invScale = 1.0f / fmaxf(localCfg.worldScale, 0.20f);
    // Keep the entire scene cleanly behind the screen glass by default (Pop-out = 0%),
    // regardless of World scale, while capping recession so the player stays comfortably fusible.
    // Only raising Pop-out (> 0%) brings the foreground / character out past the screen depth!
    float baseRecess = 0.0f;
    if (invScale > 0.05f) {
        const float maxSafeRecess = 0.65f / invScale;
        baseRecess = -fminf(0.22f, maxSafeRecess);
    }
    const float effectivePopOut = fmaxf(-0.55f, baseRecess + localCfg.popOut);

    if (applyStereo3D) {
        camTr = InvokeRetObj(g_u.mCompGetTransform, cam, nullptr);
        InvokeRetValue(g_u.mCamGetWorldToCam, cam, nullptr, origView);
        InvokeRetValue(g_u.mCamGetProj, cam, nullptr, origProj);
        InvokeRetValue(g_u.mCamGetNear, cam, nullptr, nearP);
        int camPw = rtW, camPh = rtH;
        InvokeRetValue(g_u.mCamGetPixelW, cam, nullptr, camPw);
        InvokeRetValue(g_u.mCamGetPixelH, cam, nullptr, camPh);
        if (g_use21_9Fix.load() && camPh > 64 && rtH > 64 && rtH < camPh) {
            vertCropRatio = (float)rtH / (float)camPh; // e.g. 1080/1440 = 0.75
        }
        if (IsUnityObjAlive(camTr)) {
            InvokeRetValue(g_u.mTransGetPosition, camTr, nullptr, origPos);
            InvokeRetValue(g_u.mTransGetRight, camTr, nullptr, camRight);
            InvokeRetValue(g_u.mTransGetUp, camTr, nullptr, camUp);
            InvokeRetValue(g_u.mTransGetForward, camTr, nullptr, camFwd);
        }
        float p00 = fabsf(origProj.at(0, 0));
        float dGlass = fmaxf(effectiveFocus * (1.0f + effectivePopOut), nearP * 2.0f);
        float stageWorldW = (p00 > 1e-4f) ? (2.0f * dGlass / p00) : (dGlass * 0.85f);
        unitsPerMetre = stageWorldW / fmaxf(localCfg.stageWidth, 0.3f);
    }

    g_currentRenderPose = pose;
    g_mirrorOnEye0 = localCfg.desktopMirror;
    g_submitXrOnEye1 = doVr;
    g_dumpOnEye1 = (hasDiag && diag.warmupLeft == 0);
    g_dumpTag = diag.tag;
    g_dumpMakeAnaglyph = (hasDiag && diag.kind == DiagJobKind::Stereo);

    LARGE_INTEGER qFreq{}, q0{}, q1{};
    QueryPerformanceFrequency(&qFreq);
    QueryPerformanceCounter(&q0);

    bool usePosShift = g_camPosShift.load() && IsUnityObjAlive(camTr) && g_u.mTransSetPosition;

    for (int eye = 0; eye < 2; eye++) {
        g_activeEye = eye;
        if (wantAltFm) {
            SetRefField(self, g_u.fScsFrameManager, (eye == 0) ? savedFm : g_altFrameManager);
        }

        if (applyStereo3D) {
            // Compute camera-local eye offset in game units
            float ex = 0.0f, ey = 0.0f, ez = 0.0f;
            bool isEyeCheck = (hasDiag && (diag.kind == DiagJobKind::EyeCheck1 || diag.kind == DiagJobKind::EyeCheck2));

            if (isEyeCheck) {
                ex = ey = ez = 0.0f;
            } else if (hasDiag && diag.kind == DiagJobKind::Stereo) {
                float sepUnits = (diag.stereoSep <= 0.5f) ? (diag.stereoSep * unitsPerMetre) : diag.stereoSep;
                ex = (eye == 0 ? -0.5f : 0.5f) * sepUnits;
            } else if (doVr) {
                Vec3 localM{};
                if (pose.viewsValid) {
                    Vec3 rel{ pose.eye[eye].px - pose.viewPx,
                              pose.eye[eye].py - pose.viewPy,
                              pose.eye[eye].pz - pose.viewPz };
                    localM = RotateInvYaw(pose.viewQy, pose.viewQw, rel);
                } else {
                    localM = { (eye == 0 ? -0.032f : 0.032f), 0.0f, 0.0f };
                }
                ex = localM.x * unitsPerMetre * invScale;
                ey = localM.y * unitsPerMetre * invScale;
                ez = localM.z * unitsPerMetre * invScale; // +Z toward viewer increases eye distance
            }

            if (usePosShift) {
                Vec3 newPos{
                    origPos.x + camRight.x * ex + camUp.x * ey - camFwd.x * ez,
                    origPos.y + camRight.y * ex + camUp.y * ey - camFwd.y * ez,
                    origPos.z + camRight.z * ex + camUp.z * ey - camFwd.z * ez
                };
                void* posArg[1] = { &newPos };
                InvokeVoid(g_u.mTransSetPosition, camTr, posArg);
            } else {
                Mat4 eyeView = MatMul(MatTranslate(-ex, -ey, -ez), origView);
                void* vArg[1] = { &eyeView };
                InvokeVoid(g_u.mCamSetWorldToCam, cam, vArg);
            }

            Mat4 eyeProj = BuildOffAxisProjection(origProj, nearP, effectiveFocus, ex, ey, ez, effectivePopOut, vertCropRatio);
            void* pArg[1] = { &eyeProj };
            InvokeVoid(g_u.mCamSetProj, cam, pArg);
        }

        orig_ScsRenderList(self, context, cameras, method);

        if (applyStereo3D) {
            if (usePosShift) {
                void* posArg[1] = { &origPos };
                InvokeVoid(g_u.mTransSetPosition, camTr, posArg);
            } else {
                InvokeVoid(g_u.mCamResetWorldToCam, cam, nullptr);
            }
            InvokeVoid(g_u.mCamResetProj, cam, nullptr);
        }
    }

    g_activeEye = -1;
    g_submitXrOnEye1 = false;
    g_dumpOnEye1 = false;
    if (savedFm) SetRefField(self, g_u.fScsFrameManager, savedFm);

    QueryPerformanceCounter(&q1);
    g_accumEyeCpuMs += (q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qFreq.QuadPart;
    g_accumEyeSamples++;
    if (doVr) g_vrPairs++;
}

// --- Post-processing, camera shake, and XInput hooks ---
using fn_PostDofOrMb = void (*)(Il2CppObject* self, void* a1, void* a2, void* a3, const MethodInfo* method);
fn_PostDofOrMb orig_PostDofOrMb = nullptr;
static void Hook_PostDofOrMb(Il2CppObject* self, void* a1, void* a2, void* a3, const MethodInfo* method) {
    if (g_postOff.load()) return;
    orig_PostDofOrMb(self, a1, a2, a3, method);
}

using fn_ShakeGen = void (*)(Il2CppObject* self, void* a1, const MethodInfo* method);
fn_ShakeGen orig_ShakeGen = nullptr;
static void Hook_ShakeGen(Il2CppObject* self, void* a1, const MethodInfo* method) {
    if (g_shakeOff.load()) return;
    orig_ShakeGen(self, a1, method);
}

// Swallow game XInput reads while VR menu is open (our menu calls the unhooked original directly!)
using fn_XInputGetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
fn_XInputGetState orig_XInput14 = nullptr;
static DWORD WINAPI Hook_XInput14(DWORD idx, XINPUT_STATE* st) {
    DWORD r = orig_XInput14(idx, st);
    if (r == ERROR_SUCCESS && st && g_menuBlocksGame.load()) {
        memset(&st->Gamepad, 0, sizeof(st->Gamepad));
    }
    return r;
}

static void ResolveAndHookAll() {
    g_u.cObject = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Object");
    g_u.cGameObject = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "GameObject");
    g_u.cComponent = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Component");
    g_u.cCamera = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Camera");
    g_u.cTransform = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Transform");
    g_u.cCanvas = g_il2cpp.FindClass("UnityEngine.UIModule.dll", "UnityEngine", "Canvas");
    g_u.cRenderTexture = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "RenderTexture");
    g_u.cTime = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Time");
    g_u.cQualitySettings = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "QualitySettings");
    g_u.cApplication = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Application");
    g_u.cScreen = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Screen");
    g_u.cScriptableRenderContext = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "ScriptableRenderContext");
    g_u.cCommandBuffer = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "CommandBuffer");
    g_u.cRenderTargetIdentifier = g_il2cpp.FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "RenderTargetIdentifier");

    g_u.cScsRenderPipeline = g_il2cpp.FindClass("Replaced.Rendering.dll", "SadCatStudios.Rendering", "ScsRenderPipeline");
    g_u.cSceneFrameManager = g_il2cpp.FindClass("Replaced.Rendering.dll", "SadCatStudios.Rendering", "SceneFrameManager");
    g_u.cFrameResultTextures = g_il2cpp.FindClass("Replaced.Rendering.dll", "SadCatStudios.Rendering", "FrameResultTextures");
    g_u.cRenderTextureResource = g_il2cpp.FindClass("Replaced.Rendering.dll", "SadCatStudios.Rendering", "RenderTextureResource");
    g_u.cPostProcessStage = g_il2cpp.FindClass("Replaced.Rendering.dll", "SadCatStudios.Rendering", "PostProcessStage");
    g_u.cPresentToCameraRTPass = g_il2cpp.FindClass("Replaced.Rendering.dll", "SadCatStudios.Rendering", "PresentToCameraRTPass");
    g_u.cCameraShakeOptions = g_il2cpp.FindClass("Assembly-CSharp.dll", "SadCatStudios.CameraMovement", "CameraShakeOptions");

    if (g_u.cObject) {
        g_u.mObjGetName = g_il2cpp.class_get_method_from_name(g_u.cObject, "get_name", 0);
        g_u.mObjSetHideFlags = g_il2cpp.class_get_method_from_name(g_u.cObject, "set_hideFlags", 1);
        g_u.mObjDestroy = g_il2cpp.class_get_method_from_name(g_u.cObject, "Destroy", 1);
        g_u.fObjCachedPtr = g_il2cpp.class_get_field_from_name(g_u.cObject, "m_CachedPtr");
        void* iter = nullptr;
        while (const MethodInfo* m = g_il2cpp.class_get_methods(g_u.cObject, &iter)) {
            const char* mn = g_il2cpp.method_get_name(m);
            if (!mn) continue;
            uint32_t pc = g_il2cpp.method_get_param_count(m);
            if (!g_u.mObjFindByType && strcmp(mn, "FindObjectsByType") == 0 && pc == 2) {
                if (g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 0)) == "System.Type" &&
                    g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 1)).find("FindObjectsSortMode") != std::string::npos) {
                    g_u.mObjFindByType = m;
                }
            } else if (!g_u.mObjFindOfType && strcmp(mn, "FindObjectsOfType") == 0 && pc == 1) {
                if (g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 0)) == "System.Type") {
                    g_u.mObjFindOfType = m;
                }
            }
        }
    }
    if (g_u.cGameObject) g_u.mGoGetLayer = g_il2cpp.class_get_method_from_name(g_u.cGameObject, "get_layer", 0);
    if (g_u.cComponent) {
        g_u.mCompGetTransform = g_il2cpp.class_get_method_from_name(g_u.cComponent, "get_transform", 0);
        g_u.mCompGetGameObj = g_il2cpp.class_get_method_from_name(g_u.cComponent, "get_gameObject", 0);
    }
    if (g_u.cTransform) {
        g_u.mTransGetPosition = g_il2cpp.class_get_method_from_name(g_u.cTransform, "get_position", 0);
        g_u.mTransSetPosition = g_il2cpp.class_get_method_from_name(g_u.cTransform, "set_position", 1);
        g_u.mTransGetForward = g_il2cpp.class_get_method_from_name(g_u.cTransform, "get_forward", 0);
        g_u.mTransGetRight = g_il2cpp.class_get_method_from_name(g_u.cTransform, "get_right", 0);
        g_u.mTransGetUp = g_il2cpp.class_get_method_from_name(g_u.cTransform, "get_up", 0);
    }
    if (g_u.cCamera) {
        g_u.mCamGetWorldToCam = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_worldToCameraMatrix", 0);
        g_u.mCamSetWorldToCam = g_il2cpp.class_get_method_from_name(g_u.cCamera, "set_worldToCameraMatrix", 1);
        g_u.mCamGetProj = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_projectionMatrix", 0);
        g_u.mCamSetProj = g_il2cpp.class_get_method_from_name(g_u.cCamera, "set_projectionMatrix", 1);
        g_u.mCamResetWorldToCam = g_il2cpp.class_get_method_from_name(g_u.cCamera, "ResetWorldToCameraMatrix", 0);
        g_u.mCamResetProj = g_il2cpp.class_get_method_from_name(g_u.cCamera, "ResetProjectionMatrix", 0);
        g_u.mCamGetPixelW = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_pixelWidth", 0);
        g_u.mCamGetPixelH = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_pixelHeight", 0);
        g_u.mCamGetFov = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_fieldOfView", 0);
        g_u.mCamGetAspect = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_aspect", 0);
        g_u.mCamGetNear = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_nearClipPlane", 0);
        g_u.mCamGetFar = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_farClipPlane", 0);
        g_u.mCamGetDepth = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_depth", 0);
        g_u.mCamGetOrtho = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_orthographic", 0);
        g_u.mCamGetCameraType = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_cameraType", 0);
        g_u.mCamGetCullingMask = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_cullingMask", 0);
        g_u.mCamSetCullingMask = g_il2cpp.class_get_method_from_name(g_u.cCamera, "set_cullingMask", 1);
        g_u.mCamGetTargetTex = g_il2cpp.class_get_method_from_name(g_u.cCamera, "get_targetTexture", 0);
    }
    if (g_u.cCanvas) {
        g_u.mCanvasGetRenderMode = g_il2cpp.class_get_method_from_name(g_u.cCanvas, "get_renderMode", 0);
        g_u.mCanvasSetRenderMode = g_il2cpp.class_get_method_from_name(g_u.cCanvas, "set_renderMode", 1);
        g_u.mCanvasGetWorldCam = g_il2cpp.class_get_method_from_name(g_u.cCanvas, "get_worldCamera", 0);
        g_u.mCanvasSetWorldCam = g_il2cpp.class_get_method_from_name(g_u.cCanvas, "set_worldCamera", 1);
        g_u.mCanvasSetPlaneDist = g_il2cpp.class_get_method_from_name(g_u.cCanvas, "set_planeDistance", 1);
        g_u.mCanvasGetIsRoot = g_il2cpp.class_get_method_from_name(g_u.cCanvas, "get_isRootCanvas", 0);
        g_u.mCanvasGetSortOrder = g_il2cpp.class_get_method_from_name(g_u.cCanvas, "get_sortingOrder", 0);
        if (g_il2cpp.class_get_type && g_il2cpp.type_get_object) {
            const Il2CppType* ct = g_il2cpp.class_get_type(g_u.cCanvas);
            if (ct) {
                g_canvasSysType = g_il2cpp.type_get_object(ct);
                if (g_canvasSysType) g_canvasSysTypeGc = g_il2cpp.gchandle_new(g_canvasSysType, false);
            }
        }
    }
    if (g_u.cRenderTexture) {
        void* iter = nullptr;
        while (const MethodInfo* m = g_il2cpp.class_get_methods(g_u.cRenderTexture, &iter)) {
            const char* mn = g_il2cpp.method_get_name(m);
            if (mn && strcmp(mn, ".ctor") == 0 && g_il2cpp.method_get_param_count(m) == 3) {
                if (g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 0)) == "System.Int32" &&
                    g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 1)) == "System.Int32" &&
                    g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 2)) == "System.Int32") {
                    g_u.mRtCtor3 = m;
                    break;
                }
            }
        }
        g_u.mRtCreate = g_il2cpp.class_get_method_from_name(g_u.cRenderTexture, "Create", 0);
        g_u.mRtRelease = g_il2cpp.class_get_method_from_name(g_u.cRenderTexture, "Release", 0);
        g_u.mRtIsCreated = g_il2cpp.class_get_method_from_name(g_u.cRenderTexture, "IsCreated", 0);
        g_u.mRtGetWidth = g_il2cpp.class_get_method_from_name(g_u.cRenderTexture, "get_width", 0);
        g_u.mRtGetHeight = g_il2cpp.class_get_method_from_name(g_u.cRenderTexture, "get_height", 0);
    }
    if (g_u.cRenderTargetIdentifier) {
        uint32_t al = 0;
        g_u.rtidValSize = g_il2cpp.class_value_size(g_u.cRenderTargetIdentifier, &al);
        void* iter = nullptr;
        while (const MethodInfo* m = g_il2cpp.class_get_methods(g_u.cRenderTargetIdentifier, &iter)) {
            const char* mn = g_il2cpp.method_get_name(m);
            if (!mn || g_il2cpp.method_get_param_count(m) != 1) continue;
            if (g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 0)) == "UnityEngine.Texture") {
                if (strcmp(mn, "op_Implicit") == 0) { g_u.mRtidFromTex = m; g_u.rtidFromTexIsCtor = false; break; }
                if (strcmp(mn, ".ctor") == 0 && !g_u.mRtidFromTex) { g_u.mRtidFromTex = m; g_u.rtidFromTexIsCtor = true; }
            }
        }
    }
    if (g_u.cCommandBuffer) {
        g_u.mCmdCtor = g_il2cpp.class_get_method_from_name(g_u.cCommandBuffer, ".ctor", 0);
        g_u.mCmdClear = g_il2cpp.class_get_method_from_name(g_u.cCommandBuffer, "Clear", 0);
        g_u.mCmdIssuePlugin = g_il2cpp.class_get_method_from_name(g_u.cCommandBuffer, "IssuePluginEvent", 2);
        void* iter = nullptr;
        while (const MethodInfo* m = g_il2cpp.class_get_methods(g_u.cCommandBuffer, &iter)) {
            const char* mn = g_il2cpp.method_get_name(m);
            if (mn && strcmp(mn, "Blit") == 0 && g_il2cpp.method_get_param_count(m) == 2) {
                if (g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 0)) == "UnityEngine.Texture") {
                    g_u.mCmdBlitTex = m;
                    break;
                }
            }
        }
    }
    if (g_u.cScriptableRenderContext) g_u.mCtxExecCmd = g_il2cpp.class_get_method_from_name(g_u.cScriptableRenderContext, "ExecuteCommandBuffer", 1);
    if (g_u.cTime) {
        g_u.mTimeGetFrameCount = g_il2cpp.class_get_method_from_name(g_u.cTime, "get_frameCount", 0);
        g_u.mTimeGetTime = g_il2cpp.class_get_method_from_name(g_u.cTime, "get_time", 0);
        g_u.mTimeGetTimeScale = g_il2cpp.class_get_method_from_name(g_u.cTime, "get_timeScale", 0);
        g_u.mTimeSetTimeScale = g_il2cpp.class_get_method_from_name(g_u.cTime, "set_timeScale", 1);
        g_u.mTimeGetFixedDelta = g_il2cpp.class_get_method_from_name(g_u.cTime, "get_fixedDeltaTime", 0);
    }
    if (g_u.cQualitySettings) {
        g_u.mQualGetVSync = g_il2cpp.class_get_method_from_name(g_u.cQualitySettings, "get_vSyncCount", 0);
        g_u.mQualSetVSync = g_il2cpp.class_get_method_from_name(g_u.cQualitySettings, "set_vSyncCount", 1);
    }
    if (g_u.cApplication) {
        g_u.mAppGetTargetFps = g_il2cpp.class_get_method_from_name(g_u.cApplication, "get_targetFrameRate", 0);
        g_u.mAppSetTargetFps = g_il2cpp.class_get_method_from_name(g_u.cApplication, "set_targetFrameRate", 1);
    }
    if (g_u.cScreen) {
        g_u.mScreenGetW = g_il2cpp.class_get_method_from_name(g_u.cScreen, "get_width", 0);
        g_u.mScreenGetH = g_il2cpp.class_get_method_from_name(g_u.cScreen, "get_height", 0);
    }
    g_u.icallGetNativeTexPtr = (UnityRefs::fn_GetNativeTexPtrInjected)g_il2cpp.resolve_icall("UnityEngine.Texture::GetNativeTexturePtr_Injected");

    if (g_u.cScsRenderPipeline) {
        g_u.fScsFrameManager = g_il2cpp.class_get_field_from_name(g_u.cScsRenderPipeline, "_frameManager");
        g_u.fScsFrameResultTextures = g_il2cpp.class_get_field_from_name(g_u.cScsRenderPipeline, "_frameResultTextures");
        g_u.mScsGetPlayerBounds = g_il2cpp.class_get_method_from_name(g_u.cScsRenderPipeline, "get_PlayerCharacterBounds", 0);
        g_u.mScsGetDofTarget = g_il2cpp.class_get_method_from_name(g_u.cScsRenderPipeline, "get_DofAutofocusTarget", 0);
        void* iter = nullptr;
        while (const MethodInfo* m = g_il2cpp.class_get_methods(g_u.cScsRenderPipeline, &iter)) {
            const char* mn = g_il2cpp.method_get_name(m);
            if (mn && strcmp(mn, "Render") == 0 && g_il2cpp.method_get_param_count(m) == 2) {
                if (g_il2cpp.TypeName(g_il2cpp.method_get_param(m, 1)).find("List") != std::string::npos) {
                    g_u.mScsRenderList = m;
                    break;
                }
            }
        }
    }
    if (g_u.cSceneFrameManager) {
        g_u.mSfmCtor1 = g_il2cpp.class_get_method_from_name(g_u.cSceneFrameManager, ".ctor", 1);
        g_u.fSfmTaaJitterIdx = g_il2cpp.class_get_field_from_name(g_u.cSceneFrameManager, "_taaJitterSampleIndex");
        g_u.fSfmSceneFrames = g_il2cpp.class_get_field_from_name(g_u.cSceneFrameManager, "_sceneFrames");
    }
    if (g_u.cFrameResultTextures) g_u.fFrtTexColor = g_il2cpp.class_get_field_from_name(g_u.cFrameResultTextures, "texColor");
    if (g_u.cRenderTextureResource) {
        g_u.fRtrTexture = g_il2cpp.class_get_field_from_name(g_u.cRenderTextureResource, "texture");
        g_u.fRtrKind = g_il2cpp.class_get_field_from_name(g_u.cRenderTextureResource, "_resourceKind");
    }
    if (g_u.cPostProcessStage) g_u.mPostDofOrMb = g_il2cpp.class_get_method_from_name(g_u.cPostProcessStage, "EncodeDepthOfFieldOrMotionBlur", 3);
    if (g_u.cPresentToCameraRTPass) g_u.mPresentEncode = g_il2cpp.class_get_method_from_name(g_u.cPresentToCameraRTPass, "Encode", 3);
    if (g_u.cCameraShakeOptions) g_u.mShakeGenerate = g_il2cpp.class_get_method_from_name(g_u.cCameraShakeOptions, "GenerateImpulse", 1);

    rlog::Write("HOOKMAP Transform.set_position=%p ScsRender=%p PresentEncode=%p PostDof=%p Shake=%p DofTgt=%p TargetTex=%p HideFlags=%p CanvasType=%p FindObj=%p",
                g_u.mTransSetPosition ? g_u.mTransSetPosition->methodPointer : nullptr,
                g_u.mScsRenderList ? g_u.mScsRenderList->methodPointer : nullptr,
                g_u.mPresentEncode ? g_u.mPresentEncode->methodPointer : nullptr,
                g_u.mPostDofOrMb ? g_u.mPostDofOrMb->methodPointer : nullptr,
                g_u.mShakeGenerate ? g_u.mShakeGenerate->methodPointer : nullptr,
                g_u.mScsGetDofTarget ? g_u.mScsGetDofTarget->methodPointer : nullptr,
                g_u.mCamGetTargetTex ? g_u.mCamGetTargetTex->methodPointer : nullptr,
                g_u.mObjSetHideFlags ? g_u.mObjSetHideFlags->methodPointer : nullptr,
                g_canvasSysType,
                g_u.mObjFindByType ? (void*)g_u.mObjFindByType : (void*)g_u.mObjFindOfType);

    auto hookFn = [](const char* name, const MethodInfo* m, void* det, void** orig) {
        if (!m || !m->methodPointer) { rlog::Write("HOOK %s MISSING", name); return; }
        MH_STATUS st = MH_CreateHook(m->methodPointer, det, orig);
        if (st == MH_OK) st = MH_EnableHook(m->methodPointer);
        rlog::Write("HOOK %s status=%d", name, (int)st);
    };
    hookFn("ScsRenderPipeline.Render(List)", g_u.mScsRenderList, (void*)&Hook_ScsRenderList, (void**)&orig_ScsRenderList);
    hookFn("PresentToCameraRTPass.Encode", g_u.mPresentEncode, (void*)&Hook_PresentEncode, (void**)&orig_PresentEncode);
    hookFn("PostProcessStage.EncodeDepthOfFieldOrMotionBlur", g_u.mPostDofOrMb, (void*)&Hook_PostDofOrMb, (void**)&orig_PostDofOrMb);
    hookFn("CameraShakeOptions.GenerateImpulse", g_u.mShakeGenerate, (void*)&Hook_ShakeGen, (void**)&orig_ShakeGen);

    // Optional XInput hook so game doesn't react to D-pad/A/B while VR menu is open
    if (HMODULE hXi = GetModuleHandleA("xinput1_4.dll")) {
        if (void* fn = (void*)GetProcAddress(hXi, "XInputGetState")) {
            if (MH_CreateHook(fn, (void*)&Hook_XInput14, (void**)&orig_XInput14) == MH_OK) {
                MH_EnableHook(fn);
                g_menu.SetRawXInputFn((void*)orig_XInput14);
                rlog::Write("HOOK xinput1_4.dll!XInputGetState in place");
            }
        }
    }

    rlog::Write("READY ReplacedVR 1.0.1 active");
}

il2cpp::fn_runtime_invoke orig_il2cpp_runtime_invoke = nullptr;
static Il2CppObject* Hook_il2cpp_runtime_invoke(const MethodInfo* method, void* obj, void** params, Il2CppObject** exc) {
    Il2CppObject* res = orig_il2cpp_runtime_invoke(method, obj, params, exc);
    if (!g_il2cppReady.load(std::memory_order_relaxed)) {
        if (g_il2cpp.FindImage("Replaced.Rendering.dll") != nullptr) {
            bool expected = false;
            if (g_initStarted.compare_exchange_strong(expected, true)) {
                double elapsed = (GetTickCount() - g_startTick) / 1000.0;
                rlog::Write("IL2CPP ready after %.2f s", elapsed);
                g_il2cpp.runtime_invoke = orig_il2cpp_runtime_invoke;
                ResolveAndHookAll();
                g_il2cppReady.store(true, std::memory_order_release);
            }
        }
    }
    return res;
}

static DWORD WINAPI InitThread(LPVOID) {
    g_startTick = GetTickCount();
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(g_self, buf, MAX_PATH);
    std::string p(buf);
    size_t sl = p.find_last_of("\\/");
    g_modDir = (sl == std::string::npos) ? "." : p.substr(0, sl);
    g_captureDir = g_modDir + "\\captures";
    g_cmdPath = g_modDir + "\\command.txt";
    g_iniPath = g_modDir + "\\ReplacedVR.ini";

    rlog::Init(g_modDir, "ReplacedVR.log");
    rlog::Write("ReplacedVR 1.0.1 (build %s %s)", __DATE__, __TIME__);

    g_cfg.Load(g_iniPath);
    if (const char* cmdLine = GetCommandLineA()) {
        if (strstr(cmdLine, "-novr") || strstr(cmdLine, "--novr")) {
            g_cfg.autoStart = false;
            g_vrEnabled.store(false);
            rlog::Write("CMDLINE -novr detected -> VR disabled for this session");
        }
    }
    g_postOff.store(!g_cfg.depthOfField);
    g_shakeOff.store(!g_cfg.screenShake);

    VrMenuCallbacks cbs;
    cbs.onConfigChanged = [](const VrConfig& nc) {
        { std::lock_guard<std::mutex> lk(g_cfgMtx); g_cfg = nc; }
        g_postOff.store(!nc.depthOfField);
        g_shakeOff.store(!nc.screenShake);
        g_xr.UpdateConfig(nc);
    };
    cbs.onRecenter = []() { g_xr.RequestRecenter(); };
    cbs.onSaveConfig = []() {
        VrConfig copy;
        { std::lock_guard<std::mutex> lk(g_cfgMtx); copy = g_cfg; }
        copy.Save(g_iniPath);
    };
    cbs.onRunEyeCheck = []() {
        std::lock_guard<std::mutex> lk(g_diagMtx);
        g_diagJob = { DiagJobKind::EyeCheck2, 4, 0.0f, "menu_eyecheck" };
    };
    cbs.onSaveStereoShot = []() {
        CreateDirectoryA(g_captureDir.c_str(), nullptr);
        g_xr.RequestEyeDump(g_captureDir + "\\xrshot");
    };
    cbs.onMenuOpenChanged = [](bool isOpen) {
        g_menuBlocksGame.store(isOpen);
        g_menuPauseTarget.store(isOpen);
        g_wantMenuPauseApply.store(true);
    };
    g_menu.Init(g_cfg, std::move(cbs));

    MH_Initialize();

    HMODULE hGame = nullptr;
    for (int i = 0; i < 600; i++) {
        hGame = GetModuleHandleA("GameAssembly.dll");
        if (hGame) break;
        Sleep(50);
    }
    if (!hGame || !g_il2cpp.Init(hGame)) {
        rlog::Write("ERROR GameAssembly.dll init failed");
        return 0;
    }
    MH_STATUS st = MH_CreateHook((void*)g_il2cpp.runtime_invoke, (void*)&Hook_il2cpp_runtime_invoke, (void**)&orig_il2cpp_runtime_invoke);
    if (st == MH_OK) st = MH_EnableHook((void*)g_il2cpp.runtime_invoke);
    rlog::Write("HOOK il2cpp_runtime_invoke status=%d", (int)st);
    return 0;
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = hinst;
        DisableThreadLibraryCalls(hinst);
        HANDLE th = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_xr.Stop();
        g_menu.Shutdown();
        rlog::Close();
    }
    return TRUE;
}
