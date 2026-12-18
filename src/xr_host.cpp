#include "xr_host.h"
#include "log.h"

#include <d3dcompiler.h>
#include <dxgi.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#define XR_NO_PROTOTYPES
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D11
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

namespace {

struct V3 { float x, y, z; };

static V3 RotateQ(const XrQuaternionf& q, V3 v) {
    V3 t{
        2.0f * (q.y * v.z - q.z * v.y),
        2.0f * (q.z * v.x - q.x * v.z),
        2.0f * (q.x * v.y - q.y * v.x)
    };
    return {
        v.x + q.w * t.x + (q.y * t.z - q.z * t.y),
        v.y + q.w * t.y + (q.z * t.x - q.x * t.z),
        v.z + q.w * t.z + (q.x * t.y - q.y * t.x)
    };
}

// Compute 4 clip-space corners (TL, TR, BL, BR) of a world-space rectangle seen from eye pose + FOV
static void ProjectRectCorners(float cx, float cy, float cz, float w, float h, float qy, float qw,
                               const XrPosef& eye, const XrFovf& fov, float out[16]) {
    XrQuaternionf turn{0.0f, qy, 0.0f, qw};
    XrQuaternionf inv{-eye.orientation.x, -eye.orientation.y, -eye.orientation.z, eye.orientation.w};
    float hw = w * 0.5f, hh = h * 0.5f;
    const V3 local[4] = {{-hw, hh, 0}, {hw, hh, 0}, {-hw, -hh, 0}, {hw, -hh, 0}};
    float l = tanf(fov.angleLeft), r = tanf(fov.angleRight), u = tanf(fov.angleUp), d = tanf(fov.angleDown);
    const float n = 0.05f, f = 100.0f;
    for (int i = 0; i < 4; i++) {
        V3 rw = RotateQ(turn, local[i]);
        V3 rel{cx + rw.x - eye.position.x, cy + rw.y - eye.position.y, cz + rw.z - eye.position.z};
        V3 v = RotateQ(inv, rel);
        out[i * 4 + 0] = (2.0f * v.x + (l + r) * v.z) / (r - l);
        out[i * 4 + 1] = (2.0f * v.y + (u + d) * v.z) / (u - d);
        out[i * 4 + 2] = (f / (f - n)) * (-v.z) - (f * n) / (f - n);
        out[i * 4 + 3] = -v.z;
    }
}

// Contrast-adaptive sharpening shader (AMD FidelityFX CAS idea, MIT)
static const char* kCasShader = R"(
Texture2D src : register(t0);
SamplerState pointClamp : register(s0);
cbuffer Params : register(b0) { float amount; float texelX; float texelY; float pad; };
void vs(uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD0) {
    uv = float2((id << 1) & 2, id & 2);
    pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
}
float4 ps(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float3 c = src.Sample(pointClamp, uv).rgb;
    float3 n = src.Sample(pointClamp, uv + float2(0, -texelY)).rgb;
    float3 s = src.Sample(pointClamp, uv + float2(0,  texelY)).rgb;
    float3 e = src.Sample(pointClamp, uv + float2( texelX, 0)).rgb;
    float3 w = src.Sample(pointClamp, uv + float2(-texelX, 0)).rgb;
    float3 lo = min(c, min(n, min(s, min(e, w))));
    float3 hi = max(c, max(n, max(s, max(e, w))));
    float3 room = saturate(min(lo, 1.0 - hi) / max(hi, 0.0001));
    float3 weight = sqrt(room) * (-1.0 / lerp(8.0, 5.0, amount));
    float3 result = (c + (n + s + e + w) * weight) / (1.0 + 4.0 * weight);
    return float4(saturate(result), 1.0);
}
)";

// Perspective-correct stage / menu quad shader inside full-view eye projection swapchain
static const char* kStageShader = R"(
Texture2D src : register(t0);
SamplerState linearClamp : register(s0);
cbuffer Stage : register(b0) { float4 corner[4]; float4 tint; };
void vs(uint id : SV_VertexID, out float4 pos : SV_Position, out float2 uv : TEXCOORD0) {
    uv = float2(id & 1, id >> 1);
    pos = corner[id];
}
float4 ps(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float4 col = src.Sample(linearClamp, uv);
    return float4(col.rgb * tint.rgb, tint.a > 0.5 ? col.a : 1.0);
}
)";

static bool SaveTexBmp(ID3D11Device* dev, ID3D11DeviceContext* ctx, ID3D11Texture2D* tex, const std::string& path) {
    if (!dev || !ctx || !tex) return false;
    D3D11_TEXTURE2D_DESC td{};
    tex->GetDesc(&td);
    D3D11_TEXTURE2D_DESC sd = td;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    ID3D11Texture2D* stg = nullptr;
    if (FAILED(dev->CreateTexture2D(&sd, nullptr, &stg))) return false;
    ctx->CopySubresourceRegion(stg, 0, 0, 0, 0, tex, 0, nullptr);
    D3D11_MAPPED_SUBRESOURCE map{};
    bool ok = false;
    if (SUCCEEDED(ctx->Map(stg, 0, D3D11_MAP_READ, 0, &map)) && map.pData) {
        FILE* f = nullptr;
        if (fopen_s(&f, path.c_str(), "wb") == 0 && f) {
            int w = (int)td.Width, h = (int)td.Height;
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
                const uint8_t* src = (const uint8_t*)map.pData + (size_t)y * map.RowPitch;
                for (int x = 0; x < w; x++) {
                    row[x * 3 + 0] = src[x * 4 + 2];
                    row[x * 3 + 1] = src[x * 4 + 1];
                    row[x * 3 + 2] = src[x * 4 + 0];
                }
                fwrite(row.data(), 1, stride, f);
            }
            fclose(f);
            ok = true;
        }
        ctx->Unmap(stg, 0);
    }
    stg->Release();
    return ok;
}

} // namespace

struct XrHost::Impl {
    static constexpr int kRingSlots = 4;
    static constexpr int kMenuW = 1440;
    static constexpr int kMenuH = 1080;

    std::string modDir;
    VrConfig cfg;
    mutable std::mutex cfgMtx;
    MenuDrawFn menuDrawFn;

    std::atomic<bool> stopFlag{false};
    std::atomic<int> state{0}; // 0=Off, 1=Starting, 2=Ready, 3=Failed
    std::atomic<bool> wantRecenter{true};
    std::atomic<bool> wantResizeRing{false};
    std::atomic<int> pendingStageW{0};
    std::atomic<int> pendingStageH{0};

    std::mutex dumpMtx;
    std::string dumpBasePath;
    std::atomic<bool> wantDump{false};

    std::thread xrThread;

    // OpenXR handles & function pointers
    HMODULE loader = nullptr;
    PFN_xrGetInstanceProcAddr gipa = nullptr;
    XrInstance inst = XR_NULL_HANDLE;
    XrSystemId sys = XR_NULL_SYSTEM_ID;
    XrSession sess = XR_NULL_HANDLE;
    XrSpace space = XR_NULL_HANDLE;
    bool supportsAlphaBlend = false;
    bool isVirtualDesktop = false;
    bool isSteamVR = false;
    std::string runtimeName;
    std::string systemName;
    std::string statusText;

    PFN_xrPollEvent p_poll = nullptr;
    PFN_xrBeginSession p_beginSession = nullptr;
    PFN_xrEndSession p_endSession = nullptr;
    PFN_xrWaitFrame p_waitFrame = nullptr;
    PFN_xrBeginFrame p_beginFrame = nullptr;
    PFN_xrEndFrame p_endFrame = nullptr;
    PFN_xrLocateViews p_locate = nullptr;
    PFN_xrCreateSwapchain p_createSwap = nullptr;
    PFN_xrDestroySwapchain p_destroySwap = nullptr;
    PFN_xrEnumerateSwapchainImages p_enumImages = nullptr;
    PFN_xrAcquireSwapchainImage p_acquire = nullptr;
    PFN_xrWaitSwapchainImage p_waitImage = nullptr;
    PFN_xrReleaseSwapchainImage p_release = nullptr;
    PFN_xrDestroyInstance p_destroyInst = nullptr;

    // XR-side D3D11 device & resources
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    int64_t swapFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    int recW = 0, recH = 0;

    struct Swap {
        XrSwapchain handle = XR_NULL_HANDLE;
        std::vector<XrSwapchainImageD3D11KHR> images;
        std::vector<ID3D11RenderTargetView*> rtvs;
    };
    Swap projSwap[2];   // Full-view eye swapchains (Steady mode)
    Swap quadSwap[2];   // Per-eye stage quad swapchains (Floating Panel mode)
    Swap menuSwap;      // Optional quad swapchain for Floating Panel mode menu

    // Shaders & states on XR D3D11 device
    ID3D11VertexShader* casVs = nullptr;
    ID3D11PixelShader* casPs = nullptr;
    ID3D11Buffer* casCb = nullptr;
    ID3D11SamplerState* pointSamp = nullptr;
    ID3D11Texture2D* sharpTex[2] = {};
    ID3D11RenderTargetView* sharpRtv[2] = {};
    ID3D11ShaderResourceView* sharpSrv[2] = {};

    ID3D11VertexShader* stageVs = nullptr;
    ID3D11PixelShader* stagePs = nullptr;
    ID3D11Buffer* stageCb = nullptr;
    ID3D11SamplerState* linearSamp = nullptr;
    ID3D11RasterizerState* noCull = nullptr;
    ID3D11BlendState* alphaBlend = nullptr;

    // Menu offscreen texture on XR device
    ID3D11Texture2D* menuTex = nullptr;
    ID3D11RenderTargetView* menuRtv = nullptr;
    ID3D11ShaderResourceView* menuSrv = nullptr;

    // 4-slot shared texture ring (created on XR device, opened on Unity's D3D11 device)
    struct RingSlot {
        ID3D11Texture2D* xrTex[2] = {};
        ID3D11ShaderResourceView* xrSrv[2] = {};
        HANDLE sharedHandle[2] = {};
        ID3D11Texture2D* gameTex[2] = {}; // opened on Unity's ID3D11Device
        XrFramePose pose{};
        uint64_t seq = 0;
        bool valid = false;
    };
    std::mutex ringMtx;
    RingSlot ring[kRingSlots];
    int ringW = 0, ringH = 0;
    int ringWriteIdx = 0;
    int ringLatestIdx = -1;
    uint64_t ringWriteSeq = 0;
    ID3D11Device* openedGameDev = nullptr;

    // Pacing & latest pose shared between XR thread and Game main thread
    std::mutex poseMtx;
    XrFramePose latestPose{};
    uint64_t latestFrameSeq = 0;
    uint64_t consumedFrameSeq = 0;
    HANDLE frameReadyEvent = nullptr;

    // Stage origin (updated on Recenter once FOCUSED)
    float viewPx = 0.0f, viewPy = 0.0f, viewPz = 0.0f;
    float viewQy = 0.0f, viewQw = 1.0f;
    float eyeTanSpan = 2.0f;
    bool hasRecentered = false;

    // Stats
    mutable std::mutex statMtx;
    int xrSessionState = 0;
    bool xrRunning = false;
    float lastPeriodMs = 11.111f;
    int loggedLayerMode = -1;
    uint64_t statXrFrames = 0;
    uint64_t statSubmittedPairs = 0;
    uint64_t statRepeatedPairs = 0;

    template <typename T>
    bool GetFn(const char* name, T& out) {
        PFN_xrVoidFunction f = nullptr;
        XrResult r = gipa(inst, name, &f);
        if (XR_FAILED(r) || !f) {
            rlog::Write("XR missing %s (%d)", name, (int)r);
            return false;
        }
        out = (T)f;
        return true;
    }

    bool CreateD3D11OnAdapter(LUID luid) {
        IDXGIFactory1* fac = nullptr;
        if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&fac))) return false;
        IDXGIAdapter1* chosen = nullptr;
        for (UINT i = 0; ; i++) {
            IDXGIAdapter1* ad = nullptr;
            if (fac->EnumAdapters1(i, &ad) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_ADAPTER_DESC1 desc{};
            ad->GetDesc1(&desc);
            if ((luid.LowPart == 0 && luid.HighPart == 0) ||
                (desc.AdapterLuid.LowPart == luid.LowPart && desc.AdapterLuid.HighPart == luid.HighPart)) {
                chosen = ad;
                rlog::Write("XR D3D11 device on %ls", desc.Description);
                break;
            }
            ad->Release();
        }
        fac->Release();
        D3D_FEATURE_LEVEL fls[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        D3D_FEATURE_LEVEL outFl{};
        HRESULT hr = D3D11CreateDevice(chosen, chosen ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
                                       nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                       fls, 2, D3D11_SDK_VERSION, &dev, &outFl, &ctx);
        if (chosen) chosen->Release();
        if (FAILED(hr)) {
            rlog::Write("XR D3D11CreateDevice failed hr=0x%08lx", (unsigned long)hr);
            return false;
        }
        return true;
    }

    bool CompileShaders() {
        HMODULE compDll = LoadLibraryA("d3dcompiler_47.dll");
        if (!compDll) { rlog::Write("XR no d3dcompiler_47.dll"); return false; }
        auto compile = (pD3DCompile)GetProcAddress(compDll, "D3DCompile");
        if (!compile) return false;

        auto makePair = [&](const char* src, const char* name, ID3D11VertexShader** vs, ID3D11PixelShader** ps) -> bool {
            ID3DBlob *vb = nullptr, *pb = nullptr, *err = nullptr;
            size_t len = strlen(src);
            if (FAILED(compile(src, len, name, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vb, &err)) ||
                FAILED(compile(src, len, name, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &pb, &err))) {
                rlog::Write("XR shader %s error: %s", name, err ? (const char*)err->GetBufferPointer() : "unknown");
                if (vb) vb->Release();
                if (pb) pb->Release();
                if (err) err->Release();
                return false;
            }
            dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), nullptr, vs);
            dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), nullptr, ps);
            vb->Release();
            pb->Release();
            if (err) err->Release();
            return *vs && *ps;
        };

        if (!makePair(kCasShader, "cas", &casVs, &casPs)) return false;
        if (!makePair(kStageShader, "stage", &stageVs, &stagePs)) return false;

        D3D11_BUFFER_DESC cbd{};
        cbd.Usage = D3D11_USAGE_DEFAULT;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.ByteWidth = 16;
        dev->CreateBuffer(&cbd, nullptr, &casCb);
        cbd.ByteWidth = 80; // 4 float4 corners + 1 float4 tint
        dev->CreateBuffer(&cbd, nullptr, &stageCb);

        D3D11_SAMPLER_DESC sd{};
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        dev->CreateSamplerState(&sd, &pointSamp);
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        dev->CreateSamplerState(&sd, &linearSamp);

        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.DepthClipEnable = TRUE;
        dev->CreateRasterizerState(&rd, &noCull);

        D3D11_BLEND_DESC bd{};
        bd.RenderTarget[0].BlendEnable = TRUE;
        bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        dev->CreateBlendState(&bd, &alphaBlend);

        // Create ImGui menu offscreen texture (1440x1080) — TYPELESS so ImGui writes sRGB to UNORM RTV
        // and the Steady projection pass decodes sRGB cleanly via UNORM_SRGB SRV (zero gamma washout!)
        D3D11_TEXTURE2D_DESC md{};
        md.Width = kMenuW; md.Height = kMenuH;
        md.MipLevels = md.ArraySize = 1;
        md.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        md.SampleDesc.Count = 1;
        md.Usage = D3D11_USAGE_DEFAULT;
        md.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (SUCCEEDED(dev->CreateTexture2D(&md, nullptr, &menuTex))) {
            D3D11_RENDER_TARGET_VIEW_DESC mrv{};
            mrv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            mrv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
            dev->CreateRenderTargetView(menuTex, &mrv, &menuRtv);

            D3D11_SHADER_RESOURCE_VIEW_DESC msv{};
            msv.Format = (swapFormat == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
            msv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            msv.Texture2D.MipLevels = 1;
            dev->CreateShaderResourceView(menuTex, &msv, &menuSrv);
        }
        return true;
    }

    void ReleaseSwap(Swap& sw) {
        for (auto* v : sw.rtvs) if (v) v->Release();
        sw.rtvs.clear();
        sw.images.clear();
        if (sw.handle) { p_destroySwap(sw.handle); sw.handle = XR_NULL_HANDLE; }
    }

    bool CreateSwap(Swap& sw, int w, int h, XrSwapchainUsageFlags usage) {
        ReleaseSwap(sw);
        XrSwapchainCreateInfo ci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        ci.usageFlags = usage;
        ci.format = swapFormat;
        ci.sampleCount = 1;
        ci.width = (uint32_t)w;
        ci.height = (uint32_t)h;
        ci.faceCount = ci.arraySize = ci.mipCount = 1;
        XrResult r = p_createSwap(sess, &ci, &sw.handle);
        if (XR_FAILED(r)) { rlog::Write("XR xrCreateSwapchain(%dx%d) failed: %d", w, h, (int)r); return false; }
        uint32_t cnt = 0;
        p_enumImages(sw.handle, 0, &cnt, nullptr);
        sw.images.assign(cnt, XrSwapchainImageD3D11KHR{XR_TYPE_SWAPCHAIN_IMAGE_D3D11_KHR});
        p_enumImages(sw.handle, cnt, &cnt, (XrSwapchainImageBaseHeader*)sw.images.data());
        sw.rtvs.assign(cnt, nullptr);
        return true;
    }

    void ReleaseRingLocked() {
        for (int s = 0; s < kRingSlots; s++) {
            for (int e = 0; e < 2; e++) {
                if (ring[s].gameTex[e]) { ring[s].gameTex[e]->Release(); ring[s].gameTex[e] = nullptr; }
                if (ring[s].xrSrv[e])   { ring[s].xrSrv[e]->Release();   ring[s].xrSrv[e] = nullptr; }
                if (ring[s].xrTex[e])   { ring[s].xrTex[e]->Release();   ring[s].xrTex[e] = nullptr; }
                ring[s].sharedHandle[e] = nullptr;
            }
            ring[s].valid = false;
            ring[s].seq = 0;
        }
        ringLatestIdx = -1;
        ringWriteIdx = 0;
        openedGameDev = nullptr;
    }

    bool CreateRingAndStageTargets(int w, int h) {
        if (w < 64 || h < 64) return false;
        std::lock_guard<std::mutex> lk(ringMtx);
        ReleaseRingLocked();

        for (int e = 0; e < 2; e++) {
            if (sharpSrv[e]) { sharpSrv[e]->Release(); sharpSrv[e] = nullptr; }
            if (sharpRtv[e]) { sharpRtv[e]->Release(); sharpRtv[e] = nullptr; }
            if (sharpTex[e]) { sharpTex[e]->Release(); sharpTex[e] = nullptr; }
        }

        // Create 4-slot shared texture ring (R8G8B8A8_TYPELESS to match Unity's RenderTexture fmt=27 cleanly)
        D3D11_TEXTURE2D_DESC td{};
        td.Width = (UINT)w;
        td.Height = (UINT)h;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        td.MiscFlags = D3D11_RESOURCE_MISC_SHARED;

        bool srgb = (swapFormat == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
        D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
        srvd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvd.Texture2D.MipLevels = 1;

        for (int s = 0; s < kRingSlots; s++) {
            for (int e = 0; e < 2; e++) {
                HRESULT hr = dev->CreateTexture2D(&td, nullptr, &ring[s].xrTex[e]);
                if (FAILED(hr)) {
                    rlog::Write("XR failed creating shared ring texture %dx%d hr=0x%08lx", w, h, (unsigned long)hr);
                    return false;
                }
                dev->CreateShaderResourceView(ring[s].xrTex[e], &srvd, &ring[s].xrSrv[e]);
                IDXGIResource* res = nullptr;
                if (SUCCEEDED(ring[s].xrTex[e]->QueryInterface(__uuidof(IDXGIResource), (void**)&res))) {
                    res->GetSharedHandle(&ring[s].sharedHandle[e]);
                    res->Release();
                }
            }
        }

        // Sharpen intermediate targets (UNORM RTV + SRV matching swapFormat sRGB decoding)
        D3D11_TEXTURE2D_DESC st = td;
        st.MiscFlags = 0;
        D3D11_RENDER_TARGET_VIEW_DESC rtvd{};
        rtvd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        rtvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        D3D11_SHADER_RESOURCE_VIEW_DESC ssrv{};
        ssrv.Format = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
        ssrv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        ssrv.Texture2D.MipLevels = 1;

        for (int e = 0; e < 2; e++) {
            dev->CreateTexture2D(&st, nullptr, &sharpTex[e]);
            dev->CreateRenderTargetView(sharpTex[e], &rtvd, &sharpRtv[e]);
            dev->CreateShaderResourceView(sharpTex[e], &ssrv, &sharpSrv[e]);
        }

        ringW = w;
        ringH = h;
        rlog::Write("XR shared 4-slot ring ready: %dx%d", w, h);

        // Recreate quad swapchains for Floating Panel mode
        for (int e = 0; e < 2; e++) {
            CreateSwap(quadSwap[e], w, h, XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT);
        }
        return true;
    }

    bool InitOpenXR(int initW, int initH) {
        VrConfig localCfg;
        { std::lock_guard<std::mutex> lk(cfgMtx); localCfg = cfg; }

        if (!localCfg.runtimeJson.empty()) {
            SetEnvironmentVariableA("XR_RUNTIME_JSON", localCfg.runtimeJson.c_str());
            rlog::Write("XR using per-process XR_RUNTIME_JSON=%s", localCfg.runtimeJson.c_str());
        }

        std::string loaderPath = modDir + "\\openxr_loader.dll";
        loader = LoadLibraryA(loaderPath.c_str());
        if (!loader) {
            statusText = "openxr_loader.dll not found";
            rlog::Write("XR failed loading %s (err=%lu)", loaderPath.c_str(), GetLastError());
            return false;
        }
        gipa = (PFN_xrGetInstanceProcAddr)GetProcAddress(loader, "xrGetInstanceProcAddr");
        if (!gipa) return false;

        PFN_xrCreateInstance pCreateInst = nullptr;
        if (XR_FAILED(gipa(XR_NULL_HANDLE, "xrCreateInstance", (PFN_xrVoidFunction*)&pCreateInst)) || !pCreateInst) {
            statusText = "No OpenXR runtime active";
            return false;
        }

        const char* exts[] = { XR_KHR_D3D11_ENABLE_EXTENSION_NAME };
        XrInstanceCreateInfo ici{XR_TYPE_INSTANCE_CREATE_INFO};
        strcpy_s(ici.applicationInfo.applicationName, "ReplacedVR");
        ici.applicationInfo.applicationVersion = 1;
        strcpy_s(ici.applicationInfo.engineName, "Unity 6");
        ici.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
        ici.enabledExtensionCount = 1;
        ici.enabledExtensionNames = exts;

        XrResult r = pCreateInst(&ici, &inst);
        if (XR_FAILED(r)) {
            statusText = "OpenXR runtime unavailable (start Virtual Desktop or SteamVR)";
            rlog::Write("XR xrCreateInstance failed: %d", (int)r);
            return false;
        }

        PFN_xrGetInstanceProperties pProps = nullptr;
        if (GetFn("xrGetInstanceProperties", pProps)) {
            XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES};
            if (XR_SUCCEEDED(pProps(inst, &ip))) {
                runtimeName = ip.runtimeName;
                isVirtualDesktop = (runtimeName.find("VirtualDesktop") != std::string::npos || runtimeName.find("VDXR") != std::string::npos);
                isSteamVR = (runtimeName.find("SteamVR") != std::string::npos);
                rlog::Write("XR runtime: %s %u.%u.%u (VD=%d SteamVR=%d)",
                            runtimeName.c_str(),
                            XR_VERSION_MAJOR(ip.runtimeVersion),
                            XR_VERSION_MINOR(ip.runtimeVersion),
                            XR_VERSION_PATCH(ip.runtimeVersion),
                            isVirtualDesktop ? 1 : 0, isSteamVR ? 1 : 0);
            }
        }

        PFN_xrGetSystem pGetSys = nullptr;
        if (!GetFn("xrGetSystem", pGetSys)) return false;
        XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO};
        sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        r = pGetSys(inst, &sgi, &sys);
        if (XR_FAILED(r)) {
            statusText = "No VR headset detected";
            rlog::Write("XR xrGetSystem failed: %d", (int)r);
            return false;
        }

        PFN_xrGetSystemProperties pSysProps = nullptr;
        if (GetFn("xrGetSystemProperties", pSysProps)) {
            XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
            if (XR_SUCCEEDED(pSysProps(inst, sys, &sp))) {
                systemName = sp.systemName;
                rlog::Write("XR headset: %s", systemName.c_str());
            }
        }

        // Check alpha-blend passthrough support
        PFN_xrEnumerateEnvironmentBlendModes pEnumBlend = nullptr;
        if (GetFn("xrEnumerateEnvironmentBlendModes", pEnumBlend)) {
            uint32_t bc = 0;
            if (XR_SUCCEEDED(pEnumBlend(inst, sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &bc, nullptr)) && bc > 0) {
                std::vector<XrEnvironmentBlendMode> modes(bc);
                pEnumBlend(inst, sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, bc, &bc, modes.data());
                for (auto m : modes) if (m == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND) supportsAlphaBlend = true;
            }
        }

        PFN_xrGetD3D11GraphicsRequirementsKHR pReq11 = nullptr;
        if (!GetFn("xrGetD3D11GraphicsRequirementsKHR", pReq11)) return false;
        XrGraphicsRequirementsD3D11KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D11_KHR};
        if (XR_FAILED(pReq11(inst, sys, &req))) return false;

        if (!CreateD3D11OnAdapter(req.adapterLuid)) return false;
        if (!CompileShaders()) return false;

        PFN_xrCreateSession pCreateSess = nullptr;
        if (!GetFn("xrCreateSession", pCreateSess)) return false;
        XrGraphicsBindingD3D11KHR bind{XR_TYPE_GRAPHICS_BINDING_D3D11_KHR};
        bind.device = dev;
        XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
        sci.next = &bind;
        sci.systemId = sys;
        r = pCreateSess(inst, &sci, &sess);
        if (XR_FAILED(r)) {
            statusText = "OpenXR session refused";
            rlog::Write("XR xrCreateSession failed: %d", (int)r);
            return false;
        }

        // SteamVR LOCAL space can roll 180 deg after 3 s (VR_ESSENTIALS §11 SVRSPACE) -> use STAGE on SteamVR!
        PFN_xrCreateReferenceSpace pCreateSpace = nullptr;
        if (!GetFn("xrCreateReferenceSpace", pCreateSpace)) return false;
        XrReferenceSpaceCreateInfo rsci{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        rsci.referenceSpaceType = isSteamVR ? XR_REFERENCE_SPACE_TYPE_STAGE : XR_REFERENCE_SPACE_TYPE_LOCAL;
        rsci.poseInReferenceSpace.orientation.w = 1.0f;
        r = pCreateSpace(sess, &rsci, &space);
        if (XR_FAILED(r) && isSteamVR) {
            rsci.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
            r = pCreateSpace(sess, &rsci, &space);
        }
        if (XR_FAILED(r)) return false;

        // Choose RGBA8_UNORM_SRGB (or RGBA8_UNORM)
        PFN_xrEnumerateSwapchainFormats pEnumFmt = nullptr;
        if (GetFn("xrEnumerateSwapchainFormats", pEnumFmt)) {
            uint32_t fc = 0;
            pEnumFmt(sess, 0, &fc, nullptr);
            std::vector<int64_t> fmts(fc);
            pEnumFmt(sess, fc, &fc, fmts.data());
            int64_t chosen = 0;
            for (auto f : fmts) if (f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) chosen = f;
            if (!chosen) for (auto f : fmts) if (f == DXGI_FORMAT_R8G8B8A8_UNORM) chosen = f;
            if (chosen) swapFormat = chosen;
        }

        // Recommended near-square eye size
        PFN_xrEnumerateViewConfigurationViews pEnumViews = nullptr;
        if (GetFn("xrEnumerateViewConfigurationViews", pEnumViews)) {
            XrViewConfigurationView v[2] = {
                XrViewConfigurationView{XR_TYPE_VIEW_CONFIGURATION_VIEW},
                XrViewConfigurationView{XR_TYPE_VIEW_CONFIGURATION_VIEW}
            };
            uint32_t vc = 0;
            if (XR_SUCCEEDED(pEnumViews(inst, sys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &vc, v)) && vc >= 2) {
                recW = (int)v[0].recommendedImageRectWidth;
                recH = (int)v[0].recommendedImageRectHeight;
                rlog::Write("XR headset recommends %dx%d per eye (swapFormat=%lld, alphaBlend=%d)",
                            recW, recH, (long long)swapFormat, supportsAlphaBlend ? 1 : 0);
            }
        }

        if (!GetFn("xrPollEvent", p_poll) || !GetFn("xrBeginSession", p_beginSession) ||
            !GetFn("xrEndSession", p_endSession) || !GetFn("xrWaitFrame", p_waitFrame) ||
            !GetFn("xrBeginFrame", p_beginFrame) || !GetFn("xrEndFrame", p_endFrame) ||
            !GetFn("xrLocateViews", p_locate) || !GetFn("xrCreateSwapchain", p_createSwap) ||
            !GetFn("xrDestroySwapchain", p_destroySwap) || !GetFn("xrEnumerateSwapchainImages", p_enumImages) ||
            !GetFn("xrAcquireSwapchainImage", p_acquire) || !GetFn("xrWaitSwapchainImage", p_waitImage) ||
            !GetFn("xrReleaseSwapchainImage", p_release) || !GetFn("xrDestroyInstance", p_destroyInst)) {
            return false;
        }

        // Create full-view eye projection swapchains (Steady mode) + menu quad swapchain
        if (recW > 0 && recH > 0) {
            for (int e = 0; e < 2; e++) {
                CreateSwap(projSwap[e], recW, recH, XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT);
            }
        }
        CreateSwap(menuSwap, kMenuW, kMenuH, XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT);

        if (!CreateRingAndStageTargets(initW, initH)) return false;

        statusText = "VR Active";
        return true;
    }

    int EffectiveLayerMode(const VrConfig& c, bool viewsValid) const {
        if (recW <= 0 || !viewsValid) return 0;
        if (c.pictureMode == 1) return 1; // Steady
        if (c.pictureMode == 2) return 0; // Floating panel
        // Auto: Steady on Virtual Desktop, Floating Panel on SteamVR/others (actually Steady looks great everywhere!)
        return isVirtualDesktop ? 1 : 1; // Default Steady everywhere (rock-solid & supports menu + surround cleanly!)
    }

    void RunSharpen(int e, ID3D11ShaderResourceView* srcSrv, float amount) {
        if (!sharpRtv[e] || !casVs || !casPs) return;
        float params[4] = { amount, 1.0f / (float)ringW, 1.0f / (float)ringH, 0.0f };
        ctx->UpdateSubresource(casCb, 0, nullptr, params, 0, 0);
        D3D11_VIEWPORT vp{0, 0, (float)ringW, (float)ringH, 0, 1};
        ctx->RSSetViewports(1, &vp);
        ctx->RSSetState(noCull);
        ctx->OMSetBlendState(nullptr, nullptr, 0xffffffff);
        ctx->OMSetDepthStencilState(nullptr, 0);
        ctx->OMSetRenderTargets(1, &sharpRtv[e], nullptr);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(casVs, nullptr, 0);
        ctx->PSSetShader(casPs, nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, &casCb);
        ctx->PSSetSamplers(0, 1, &pointSamp);
        ctx->PSSetShaderResources(0, 1, &srcSrv);
        ctx->Draw(3, 0);
        ID3D11ShaderResourceView* noSrv = nullptr;
        ID3D11RenderTargetView* noRtv = nullptr;
        ctx->PSSetShaderResources(0, 1, &noSrv);
        ctx->OMSetRenderTargets(1, &noRtv, nullptr);
    }

    void DrawQuadInEye(ID3D11RenderTargetView* rtv, ID3D11ShaderResourceView* srv,
                       const float corners[16], bool useAlphaBlend) {
        float cbData[20];
        memcpy(cbData, corners, 64);
        cbData[16] = 1.0f; cbData[17] = 1.0f; cbData[18] = 1.0f;
        cbData[19] = useAlphaBlend ? 1.0f : 0.0f;
        ctx->UpdateSubresource(stageCb, 0, nullptr, cbData, 0, 0);

        D3D11_VIEWPORT vp{0, 0, (float)recW, (float)recH, 0, 1};
        ctx->RSSetViewports(1, &vp);
        ctx->RSSetState(noCull);
        ctx->OMSetBlendState(useAlphaBlend ? alphaBlend : nullptr, nullptr, 0xffffffff);
        ctx->OMSetDepthStencilState(nullptr, 0);
        ctx->OMSetRenderTargets(1, &rtv, nullptr);
        ctx->IASetInputLayout(nullptr);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ctx->VSSetShader(stageVs, nullptr, 0);
        ctx->VSSetConstantBuffers(0, 1, &stageCb);
        ctx->PSSetShader(stagePs, nullptr, 0);
        ctx->PSSetConstantBuffers(0, 1, &stageCb);
        ctx->PSSetSamplers(0, 1, &linearSamp);
        ctx->PSSetShaderResources(0, 1, &srv);
        ctx->Draw(4, 0);

        ID3D11ShaderResourceView* noSrv = nullptr;
        ID3D11RenderTargetView* noRtv = nullptr;
        ctx->PSSetShaderResources(0, 1, &noSrv);
        ctx->OMSetRenderTargets(1, &noRtv, nullptr);
    }

    void ComputeStagePose(const VrConfig& c, XrFramePose& p) const {
        float aspect = (ringW > 0 && ringH > 0) ? ((float)ringW / (float)ringH) : (2560.0f / 1080.0f);
        float w = c.stageWidth;
        float h = w / aspect;
        XrQuaternionf q{0.0f, viewQy, 0.0f, viewQw};
        V3 fwd = RotateQ(q, {0.0f, 0.0f, -c.stageDistance});
        p.stageCx = viewPx + fwd.x;
        p.stageCy = viewPy + fwd.y;
        p.stageCz = viewPz + fwd.z;
        p.stageW = w;
        p.stageH = h;
        p.stageQy = viewQy;
        p.stageQw = viewQw;
        p.viewPx = viewPx;
        p.viewPy = viewPy;
        p.viewPz = viewPz;
        p.viewQy = viewQy;
        p.viewQw = viewQw;
    }

    void RecenterFromViews(const XrView views[2]) {
        viewPx = 0.5f * (views[0].pose.position.x + views[1].pose.position.x);
        viewPy = 0.5f * (views[0].pose.position.y + views[1].pose.position.y);
        viewPz = 0.5f * (views[0].pose.position.z + views[1].pose.position.z);
        V3 fwd = RotateQ(views[0].pose.orientation, {0.0f, 0.0f, -1.0f});
        float yaw = atan2f(-fwd.x, -fwd.z);
        viewQy = sinf(yaw * 0.5f);
        viewQw = cosf(yaw * 0.5f);
        eyeTanSpan = tanf(views[0].fov.angleRight) - tanf(views[0].fov.angleLeft);
        hasRecentered = true;
        rlog::Write("RECENTER view (%.3f, %.3f, %.3f) yaw %.1f deg, eyeSpan %.3f",
                    viewPx, viewPy, viewPz, yaw * 57.2957795f, eyeTanSpan);
    }

    void WorkerLoop(int initW, int initH) {
        if (!InitOpenXR(initW, initH)) {
            state.store(3);
            return;
        }
        state.store(2);
        rlog::Write("XR OpenXR worker loop started");

        uint64_t lastSubmittedSeq = 0;

        while (!stopFlag.load()) {
            // Check deferred ring resize (e.g. 2560x1440 splash -> 2560x1080 gameplay)
            if (wantResizeRing.exchange(false)) {
                int nw = pendingStageW.load(), nh = pendingStageH.load();
                if (nw > 64 && nh > 64 && (nw != ringW || nh != ringH)) {
                    CreateRingAndStageTargets(nw, nh);
                }
            }

            // Poll OpenXR events
            XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
            while (p_poll(inst, &ev) == XR_SUCCESS) {
                if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                    auto* s = (XrEventDataSessionStateChanged*)&ev;
                    xrSessionState = (int)s->state;
                    rlog::Write("XR session state %d", xrSessionState);
                    if (s->state == XR_SESSION_STATE_READY) {
                        XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
                        bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                        XrResult r = p_beginSession(sess, &bi);
                        rlog::Write("XR xrBeginSession: %d", (int)r);
                        if (XR_SUCCEEDED(r)) xrRunning = true;
                    } else if (s->state == XR_SESSION_STATE_STOPPING) {
                        xrRunning = false;
                        p_endSession(sess);
                    } else if (s->state == XR_SESSION_STATE_EXITING || s->state == XR_SESSION_STATE_LOSS_PENDING) {
                        xrRunning = false;
                        stopFlag.store(true);
                    }
                } else if (ev.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
                    rlog::Write("XR runtime recentred -> recentring stage");
                    wantRecenter.store(true);
                }
                ev = XrEventDataBuffer{XR_TYPE_EVENT_DATA_BUFFER};
            }

            if (!xrRunning) {
                Sleep(10);
                continue;
            }

            // 1. Wait for runtime frame tick (paces the whole system!)
            XrFrameState fs{XR_TYPE_FRAME_STATE};
            XrResult wr = p_waitFrame(sess, nullptr, &fs);
            if (XR_FAILED(wr)) { Sleep(5); continue; }

            float periodMs = (float)(fs.predictedDisplayPeriod / 1e6);
            // SteamVR waitFrame can report multiples when behind (VR_ESSENTIALS §11 SVRPACE)
            if (periodMs > 4.0f && periodMs < 25.0f) lastPeriodMs = periodMs;

            XrView views[2] = { XrView{XR_TYPE_VIEW}, XrView{XR_TYPE_VIEW} };
            bool viewsValid = false;
            if (fs.shouldRender) {
                XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
                li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                li.displayTime = fs.predictedDisplayTime;
                li.space = space;
                XrViewState vs{XR_TYPE_VIEW_STATE};
                uint32_t vc = 0;
                if (XR_SUCCEEDED(p_locate(sess, &li, &vs, 2, &vc, views)) && vc == 2) {
                    bool posOk = (vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) != 0;
                    bool oriOk = (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) != 0;
                    viewsValid = posOk && oriOk;
                    // Auto-recenter ONLY once session is FOCUSED (5) so VD's pre-focus stand-in pose is ignored!
                    if (viewsValid && wantRecenter.load() && xrSessionState == XR_SESSION_STATE_FOCUSED) {
                        wantRecenter.store(false);
                        RecenterFromViews(views);
                    }
                }
            }

            VrConfig localCfg;
            { std::lock_guard<std::mutex> lk(cfgMtx); localCfg = cfg; }

            // Publish fresh pose + wake up game thread
            XrFramePose fp{};
            fp.running = true;
            fp.shouldRender = fs.shouldRender != 0;
            fp.viewsValid = viewsValid;
            fp.sessionState = xrSessionState;
            fp.periodMs = lastPeriodMs;
            for (int e = 0; e < 2; e++) {
                fp.eye[e] = {
                    views[e].pose.position.x, views[e].pose.position.y, views[e].pose.position.z,
                    views[e].pose.orientation.x, views[e].pose.orientation.y, views[e].pose.orientation.z, views[e].pose.orientation.w,
                    views[e].fov.angleLeft, views[e].fov.angleRight, views[e].fov.angleUp, views[e].fov.angleDown
                };
            }
            ComputeStagePose(localCfg, fp);

            {
                std::lock_guard<std::mutex> lk(poseMtx);
                fp.frameSeq = ++latestFrameSeq;
                latestPose = fp;
            }
            SetEvent(frameReadyEvent);

            // Render ImGui menu texture if open
            bool menuVisible = false;
            if (menuDrawFn && menuRtv) {
                const float clearZero[4] = {0, 0, 0, 0};
                ctx->ClearRenderTargetView(menuRtv, clearZero);
                ctx->OMSetRenderTargets(1, &menuRtv, nullptr);
                D3D11_VIEWPORT mvp{0, 0, (float)kMenuW, (float)kMenuH, 0, 1};
                ctx->RSSetViewports(1, &mvp);
                menuDrawFn(dev, ctx, kMenuW, kMenuH, menuVisible);
                ID3D11RenderTargetView* noRtv = nullptr;
                ctx->OMSetRenderTargets(1, &noRtv, nullptr);
            }

            // 2. Begin XR frame & submit latest valid stereo pair from the shared ring (never submit 0 layers!)
            if (XR_FAILED(p_beginFrame(sess, nullptr))) continue;

            int layerMode = EffectiveLayerMode(localCfg, viewsValid);
            if (layerMode != loggedLayerMode && fs.shouldRender) {
                loggedLayerMode = layerMode;
                rlog::Write("XR LAYER mode=%s (%dx%d eyes, stage %dx%d)",
                            layerMode ? "Steady (projection)" : "Floating Panel (quads)",
                            recW, recH, ringW, ringH);
            }

            // Snapshot latest valid ring slot
            int slotIdx = -1;
            XrFramePose slotPose{};
            uint64_t slotSeq = 0;
            {
                std::lock_guard<std::mutex> lk(ringMtx);
                if (ringLatestIdx >= 0 && ring[ringLatestIdx].valid) {
                    slotIdx = ringLatestIdx;
                    slotPose = ring[slotIdx].pose;
                    slotSeq = ring[slotIdx].seq;
                }
            }

            XrCompositionLayerProjection projLayer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
            XrCompositionLayerProjectionView projViews[2]{};
            XrCompositionLayerQuad quadLayers[3]{};
            const XrCompositionLayerBaseHeader* layers[3]{};
            uint32_t layerCount = 0;

            bool useAlphaEnv = (localCfg.surround == 2 && supportsAlphaBlend);

            if (fs.shouldRender && slotIdx >= 0) {
                if (slotSeq != lastSubmittedSeq) {
                    lastSubmittedSeq = slotSeq;
                    statSubmittedPairs++;
                } else {
                    statRepeatedPairs++;
                }

                // Use the exact pose that rendered this eye pair if views were valid when rendered,
                // else fall back to current located views (e.g. during loading repeats).
                XrPosef usePose[2];
                XrFovf useFov[2];
                bool posesOk = true;
                for (int e = 0; e < 2; e++) {
                    const auto& ep = slotPose.viewsValid ? slotPose.eye[e] : fp.eye[e];
                    float qlen = ep.qx * ep.qx + ep.qy * ep.qy + ep.qz * ep.qz + ep.qw * ep.qw;
                    if (qlen < 0.5f) { posesOk = false; break; }
                    usePose[e] = {{ep.qx, ep.qy, ep.qz, ep.qw}, {ep.px, ep.py, ep.pz}};
                    useFov[e] = {ep.left, ep.right, ep.up, ep.down};
                }
                if (!posesOk) {
                    XrFrameEndInfo fei{XR_TYPE_FRAME_END_INFO};
                    fei.displayTime = fs.predictedDisplayTime;
                    fei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
                    fei.layerCount = 0;
                    p_endFrame(sess, &fei);
                    statXrFrames++;
                    continue;
                }

                // Optional sharpen pass
                bool doSharp = (localCfg.sharpen > 0.01f);
                ID3D11ShaderResourceView* eyeSrvs[2] = {};
                {
                    std::lock_guard<std::mutex> lk(ringMtx);
                    for (int e = 0; e < 2; e++) {
                        if (doSharp) {
                            RunSharpen(e, ring[slotIdx].xrSrv[e], localCfg.sharpen);
                            eyeSrvs[e] = sharpSrv[e];
                        } else {
                            // If not sharpening and sRGB swapchain, sharpen pass with amount=0 gives clean sRGB SRV
                            RunSharpen(e, ring[slotIdx].xrSrv[e], 0.0f);
                            eyeSrvs[e] = sharpSrv[e];
                        }
                    }
                }

                // Optional one-shot dump of XR eye images
                if (wantDump.exchange(false)) {
                    std::string bp;
                    { std::lock_guard<std::mutex> lk(dumpMtx); bp = dumpBasePath; }
                    SaveTexBmp(dev, ctx, sharpTex[0], bp + "_xr0.bmp");
                    SaveTexBmp(dev, ctx, sharpTex[1], bp + "_xr1.bmp");
                    rlog::Write("XRSHOT saved %s_xr0/1.bmp", bp.c_str());
                }

                if (layerMode == 1 && projSwap[0].handle && projSwap[1].handle) {
                    bool okBoth = true;
                    // Menu world pose (placed slightly in front of the stage, centred on viewer)
                    XrQuaternionf mq{0.0f, viewQy, 0.0f, viewQw};
                    V3 mfwd = RotateQ(mq, {0.0f, 0.0f, -localCfg.menuDistance});
                    float mCx = viewPx + mfwd.x;
                    float mCy = viewPy + mfwd.y + localCfg.menuHeight;
                    float mCz = viewPz + mfwd.z;
                    float mW = 1.18f * localCfg.menuSize;
                    float mH = mW * ((float)kMenuH / (float)kMenuW);

                    for (int e = 0; e < 2; e++) {
                        uint32_t idx = 0;
                        if (XR_FAILED(p_acquire(projSwap[e].handle, nullptr, &idx))) { okBoth = false; break; }
                        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                        wi.timeout = 100000000;
                        if (XR_FAILED(p_waitImage(projSwap[e].handle, &wi))) { p_release(projSwap[e].handle, nullptr); okBoth = false; break; }

                        ID3D11RenderTargetView*& rtv = projSwap[e].rtvs[idx];
                        if (!rtv) {
                            D3D11_RENDER_TARGET_VIEW_DESC rv{};
                            rv.Format = (swapFormat == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
                            rv.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                            HRESULT hr = dev->CreateRenderTargetView(projSwap[e].images[idx].texture, &rv, &rtv);
                            if (FAILED(hr)) rlog::Write("XR projSwap[%d] RTV failed hr=0x%08lx", e, (unsigned long)hr);
                        }
                        if (rtv) {
                            float bg[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                            if (localCfg.surround == 1) { bg[0] = 0.0f; bg[1] = 1.0f; bg[2] = 0.0f; bg[3] = 1.0f; } // Chroma-Key Green
                            else if (useAlphaEnv)       { bg[0] = 0.0f; bg[1] = 0.0f; bg[2] = 0.0f; bg[3] = 0.0f; } // Transparent
                            ctx->ClearRenderTargetView(rtv, bg);

                            float corners[16];
                            ProjectRectCorners(fp.stageCx, fp.stageCy, fp.stageCz, fp.stageW, fp.stageH, fp.stageQy, fp.stageQw,
                                               usePose[e], useFov[e], corners);
                            DrawQuadInEye(rtv, eyeSrvs[e], corners, false);

                            if (menuVisible && menuSrv) {
                                float mCorners[16];
                                ProjectRectCorners(mCx, mCy, mCz, mW, mH, viewQy, viewQw,
                                                   usePose[e], useFov[e], mCorners);
                                // Render menu 100% opaque over Chroma-Key Green so zero green fringe bleeds into panel edges
                                DrawQuadInEye(rtv, menuSrv, mCorners, localCfg.surround != 1);
                            }
                        }
                        p_release(projSwap[e].handle, nullptr);

                        projViews[e] = XrCompositionLayerProjectionView{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
                        projViews[e].pose = usePose[e];
                        projViews[e].fov = useFov[e];
                        projViews[e].subImage.swapchain = projSwap[e].handle;
                        projViews[e].subImage.imageRect.extent = { recW, recH };
                    }
                    if (okBoth) {
                        projLayer.space = space;
                        projLayer.layerFlags = useAlphaEnv ? XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT : 0;
                        projLayer.viewCount = 2;
                        projLayer.views = projViews;
                        layers[layerCount++] = (XrCompositionLayerBaseHeader*)&projLayer;
                    }
                } else if (quadSwap[0].handle && quadSwap[1].handle) {
                    bool okBoth = true;
                    for (int e = 0; e < 2; e++) {
                        uint32_t idx = 0;
                        if (XR_FAILED(p_acquire(quadSwap[e].handle, nullptr, &idx))) { okBoth = false; break; }
                        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                        wi.timeout = 100000000;
                        if (XR_FAILED(p_waitImage(quadSwap[e].handle, &wi))) { p_release(quadSwap[e].handle, nullptr); okBoth = false; break; }
                        ctx->CopySubresourceRegion(quadSwap[e].images[idx].texture, 0, 0, 0, 0, sharpTex[e], 0, nullptr);
                        p_release(quadSwap[e].handle, nullptr);

                        quadLayers[e] = XrCompositionLayerQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
                        quadLayers[e].space = space;
                        quadLayers[e].eyeVisibility = (e == 0) ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT;
                        quadLayers[e].subImage.swapchain = quadSwap[e].handle;
                        quadLayers[e].subImage.imageRect.extent = { ringW, ringH };
                        quadLayers[e].pose.position = { fp.stageCx, fp.stageCy, fp.stageCz };
                        quadLayers[e].pose.orientation = { 0.0f, fp.stageQy, 0.0f, fp.stageQw };
                        quadLayers[e].size = { fp.stageW, fp.stageH };
                    }
                    if (okBoth) {
                        layers[layerCount++] = (XrCompositionLayerBaseHeader*)&quadLayers[0];
                        layers[layerCount++] = (XrCompositionLayerBaseHeader*)&quadLayers[1];
                    }
                    if (menuVisible && menuSwap.handle && menuTex) {
                        uint32_t midx = 0;
                        if (XR_SUCCEEDED(p_acquire(menuSwap.handle, nullptr, &midx))) {
                            XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                            wi.timeout = 100000000;
                            if (XR_SUCCEEDED(p_waitImage(menuSwap.handle, &wi))) {
                                ctx->CopySubresourceRegion(menuSwap.images[midx].texture, 0, 0, 0, 0, menuTex, 0, nullptr);
                                p_release(menuSwap.handle, nullptr);
                                XrQuaternionf mq{0.0f, viewQy, 0.0f, viewQw};
                                V3 mfwd = RotateQ(mq, {0.0f, 0.0f, -localCfg.menuDistance});
                                quadLayers[2] = XrCompositionLayerQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
                                quadLayers[2].space = space;
                                quadLayers[2].layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
                                quadLayers[2].eyeVisibility = XR_EYE_VISIBILITY_BOTH;
                                quadLayers[2].subImage.swapchain = menuSwap.handle;
                                quadLayers[2].subImage.imageRect.extent = { kMenuW, kMenuH };
                                quadLayers[2].pose.position = { viewPx + mfwd.x, viewPy + mfwd.y + localCfg.menuHeight, viewPz + mfwd.z };
                                quadLayers[2].pose.orientation = mq;
                                float mW = 1.05f * localCfg.menuSize;
                                quadLayers[2].size = { mW, mW * ((float)kMenuH / (float)kMenuW) };
                                layers[layerCount++] = (XrCompositionLayerBaseHeader*)&quadLayers[2];
                            } else {
                                p_release(menuSwap.handle, nullptr);
                            }
                        }
                    }
                }
            }

            XrFrameEndInfo fei{XR_TYPE_FRAME_END_INFO};
            fei.displayTime = fs.predictedDisplayTime;
            fei.environmentBlendMode = useAlphaEnv ? XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND : XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
            fei.layerCount = layerCount;
            fei.layers = layers;
            XrResult er = p_endFrame(sess, &fei);
            if (XR_FAILED(er)) {
                static int errLogs = 0;
                if (errLogs++ < 10) rlog::Write("XR xrEndFrame failed: %d (layers=%u)", (int)er, layerCount);
            }
            statXrFrames++;
        }

        // Shutdown OpenXR & D3D11 cleanly
        {
            std::lock_guard<std::mutex> lk(ringMtx);
            ReleaseRingLocked();
        }
        ReleaseSwap(projSwap[0]);
        ReleaseSwap(projSwap[1]);
        ReleaseSwap(quadSwap[0]);
        ReleaseSwap(quadSwap[1]);
        ReleaseSwap(menuSwap);
        if (inst && p_destroyInst) p_destroyInst(inst);
        inst = XR_NULL_HANDLE;
        sess = XR_NULL_HANDLE;
        space = XR_NULL_HANDLE;
        if (menuSrv) menuSrv->Release();
        if (menuRtv) menuRtv->Release();
        if (menuTex) menuTex->Release();
        for (int e = 0; e < 2; e++) {
            if (sharpSrv[e]) sharpSrv[e]->Release();
            if (sharpRtv[e]) sharpRtv[e]->Release();
            if (sharpTex[e]) sharpTex[e]->Release();
        }
        if (alphaBlend) alphaBlend->Release();
        if (noCull) noCull->Release();
        if (linearSamp) linearSamp->Release();
        if (pointSamp) pointSamp->Release();
        if (stageCb) stageCb->Release();
        if (casCb) casCb->Release();
        if (stagePs) stagePs->Release();
        if (stageVs) stageVs->Release();
        if (casPs) casPs->Release();
        if (casVs) casVs->Release();
        if (ctx) ctx->Release();
        if (dev) dev->Release();
        state.store(0);
        rlog::Write("XR OpenXR worker stopped (frames=%llu, pairs=%llu, repeated=%llu)",
                    statXrFrames, statSubmittedPairs, statRepeatedPairs);
    }
};

bool XrHost::Start(const std::string& modDir, const VrConfig& cfg, int stageTexW, int stageTexH, MenuDrawFn menuDraw) {
    if (m_impl) return IsReady();
    m_impl = new Impl();
    m_impl->modDir = modDir;
    m_impl->cfg = cfg;
    m_impl->menuDrawFn = std::move(menuDraw);
    m_impl->frameReadyEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    m_impl->state.store(1);
    m_impl->xrThread = std::thread(&Impl::WorkerLoop, m_impl, stageTexW, stageTexH);
    return true;
}

void XrHost::Stop() {
    if (!m_impl) return;
    m_impl->stopFlag.store(true);
    if (m_impl->xrThread.joinable()) m_impl->xrThread.join();
    if (m_impl->frameReadyEvent) CloseHandle(m_impl->frameReadyEvent);
    delete m_impl;
    m_impl = nullptr;
}

void XrHost::UpdateConfig(const VrConfig& cfg) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lk(m_impl->cfgMtx);
    m_impl->cfg = cfg;
}

void XrHost::RequestRecenter() {
    if (m_impl) m_impl->wantRecenter.store(true);
}

void XrHost::RequestEyeDump(const std::string& basePath) {
    if (!m_impl) return;
    {
        std::lock_guard<std::mutex> lk(m_impl->dumpMtx);
        m_impl->dumpBasePath = basePath;
    }
    m_impl->wantDump.store(true);
}

bool XrHost::BeginGameFrame(XrFramePose& outPose, DWORD timeoutMs) {
    if (!m_impl || m_impl->state.load() != 2) return false;
    {
        std::lock_guard<std::mutex> lk(m_impl->poseMtx);
        if (m_impl->latestFrameSeq != m_impl->consumedFrameSeq && m_impl->latestPose.running) {
            m_impl->consumedFrameSeq = m_impl->latestFrameSeq;
            outPose = m_impl->latestPose;
            return outPose.running;
        }
    }
    WaitForSingleObject(m_impl->frameReadyEvent, timeoutMs);
    std::lock_guard<std::mutex> lk(m_impl->poseMtx);
    m_impl->consumedFrameSeq = m_impl->latestFrameSeq;
    outPose = m_impl->latestPose;
    return outPose.running;
}

void XrHost::CopyFromGameRenderThread(ID3D11Texture2D* gameEye0, ID3D11Texture2D* gameEye1, const XrFramePose& renderedPose) {
    if (!m_impl || m_impl->state.load() != 2 || !gameEye0 || !gameEye1) return;

    ID3D11Device* gameDev = nullptr;
    gameEye0->GetDevice(&gameDev);
    if (!gameDev) return;
    ID3D11DeviceContext* gameCtx = nullptr;
    gameDev->GetImmediateContext(&gameCtx);
    if (!gameCtx) { gameDev->Release(); return; }

    D3D11_TEXTURE2D_DESC td{};
    gameEye0->GetDesc(&td);

    std::lock_guard<std::mutex> lk(m_impl->ringMtx);
    if ((int)td.Width != m_impl->ringW || (int)td.Height != m_impl->ringH) {
        m_impl->pendingStageW.store((int)td.Width);
        m_impl->pendingStageH.store((int)td.Height);
        m_impl->wantResizeRing.store(true);
        gameCtx->Release();
        gameDev->Release();
        return;
    }

    // Lazily open shared handles on Unity's D3D11 device
    if (m_impl->openedGameDev != gameDev) {
        int okCnt = 0;
        HRESULT lastHr = S_OK;
        for (int s = 0; s < Impl::kRingSlots; s++) {
            for (int e = 0; e < 2; e++) {
                if (m_impl->ring[s].gameTex[e]) { m_impl->ring[s].gameTex[e]->Release(); m_impl->ring[s].gameTex[e] = nullptr; }
                if (m_impl->ring[s].sharedHandle[e]) {
                    lastHr = gameDev->OpenSharedResource(m_impl->ring[s].sharedHandle[e], __uuidof(ID3D11Texture2D), (void**)&m_impl->ring[s].gameTex[e]);
                    if (SUCCEEDED(lastHr) && m_impl->ring[s].gameTex[e]) okCnt++;
                }
            }
        }
        m_impl->openedGameDev = gameDev;
        rlog::Write("XR game render thread opened shared ring (%dx%d fmt=%d) on Unity device: %d/8 ok (lastHr=0x%08lx)",
                    m_impl->ringW, m_impl->ringH, (int)td.Format, okCnt, (unsigned long)lastHr);
    }

    int slot = m_impl->ringWriteIdx;
    auto& rs = m_impl->ring[slot];
    if (rs.gameTex[0] && rs.gameTex[1]) {
        gameCtx->CopySubresourceRegion(rs.gameTex[0], 0, 0, 0, 0, gameEye0, 0, nullptr);
        gameCtx->CopySubresourceRegion(rs.gameTex[1], 0, 0, 0, 0, gameEye1, 0, nullptr);
        gameCtx->Flush();
        rs.pose = renderedPose;
        rs.seq = ++m_impl->ringWriteSeq;
        rs.valid = true;
        m_impl->ringLatestIdx = slot;
        m_impl->ringWriteIdx = (slot + 1) % Impl::kRingSlots;
    }

    gameCtx->Release();
    gameDev->Release();
}

void XrHost::ResizeStageTextures(int newW, int newH) {
    if (!m_impl) return;
    if (newW > 64 && newH > 64 && (newW != m_impl->ringW || newH != m_impl->ringH)) {
        m_impl->pendingStageW.store(newW);
        m_impl->pendingStageH.store(newH);
        m_impl->wantResizeRing.store(true);
    }
}

XrHostStats XrHost::GetStats() const {
    XrHostStats st{};
    if (!m_impl) return st;
    st.state = m_impl->state.load();
    st.sessionState = m_impl->xrSessionState;
    st.focused = (m_impl->xrSessionState == XR_SESSION_STATE_FOCUSED);
    st.isVirtualDesktop = m_impl->isVirtualDesktop;
    st.isSteamVR = m_impl->isSteamVR;
    st.activeLayerMode = m_impl->loggedLayerMode >= 0 ? m_impl->loggedLayerMode : 1;
    st.recW = m_impl->recW;
    st.recH = m_impl->recH;
    st.periodMs = m_impl->lastPeriodMs;
    st.eyeTanSpan = m_impl->eyeTanSpan;
    st.xrFrames = m_impl->statXrFrames;
    st.submittedPairs = m_impl->statSubmittedPairs;
    st.repeatedPairs = m_impl->statRepeatedPairs;
    st.runtimeName = m_impl->runtimeName;
    st.systemName = m_impl->systemName;
    st.statusText = m_impl->statusText;
    return st;
}

bool XrHost::IsReady() const {
    return m_impl && m_impl->state.load() == 2;
}

int XrHost::RecommendedStageWidth(float stageWidth, float stageDistance, float resScale) const {
    if (!m_impl || m_impl->recW <= 0 || m_impl->eyeTanSpan <= 0.1f) return 2560;
    float w = m_impl->recW * (stageWidth / fmaxf(stageDistance, 0.3f)) / m_impl->eyeTanSpan * resScale;
    int iw = ((int)roundf(w) / 16) * 16;
    if (iw < 1280) iw = 1280;
    if (iw > 3840) iw = 3840;
    return iw;
}
