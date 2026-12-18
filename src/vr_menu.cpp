#include "vr_menu.h"
#include "log.h"
#include "replaced_panel_look.hpp"

#include <xinput.h>
#include <imgui.h>
#include <backends/imgui_impl_dx11.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>

namespace {

constexpr int kTabCount = 4;
constexpr int kQuietFrom = 3; // TESTS sits quietly at the foot of the left section rail
constexpr const char* kTabs[kTabCount] = { "STAGE", "PICTURE", "MENU", "TESTS" };

using fn_XInputGetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
static fn_XInputGetState g_rawXInputOverride = nullptr;

static fn_XInputGetState GetXInputFn() {
    if (g_rawXInputOverride) return g_rawXInputOverride;
    static fn_XInputGetState fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        const char* dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
        for (auto* d : dlls) {
            HMODULE h = GetModuleHandleA(d);
            if (!h) h = LoadLibraryA(d);
            if (h) {
                fn = (fn_XInputGetState)GetProcAddress(h, "XInputGetState");
                if (fn) break;
            }
        }
    }
    return fn;
}

static double NowSeconds() {
    static LARGE_INTEGER freq{};
    static LARGE_INTEGER start{};
    if (freq.QuadPart == 0) {
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&start);
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return (double)(now.QuadPart - start.QuadPart) / (double)freq.QuadPart;
}

// Per-frame ONESTEP slider state (XR render thread only)
thread_local int  g_stepDirThisFrame = 0;
thread_local bool g_sliderFocusedThisFrame = false;

static bool StepIntSlider(const char* id, int* v, int lo, int hi, const char* /*fmt*/) {
    const float w = ImGui::CalcItemWidth();
    ImGui::InvisibleButton(id, ImVec2(w > 20.0f ? w : 180.0f, 36.0f), ImGuiButtonFlags_EnableNav);
    const bool foc = ImGui::IsItemFocused();
    if (foc) {
        g_sliderFocusedThisFrame = true;
        if (g_stepDirThisFrame != 0) {
            const int step = 5;
            int nv = *v + g_stepDirThisFrame * step;
            nv = (int)(std::round(nv / (float)step) * step);
            nv = std::clamp(nv, lo, hi);
            if (nv != *v) {
                *v = nv;
                return true;
            }
        }
    }
    return false;
}

static bool StepFloatSlider(const char* id, float* v, float lo, float hi, const char* /*fmt*/) {
    const float w = ImGui::CalcItemWidth();
    ImGui::InvisibleButton(id, ImVec2(w > 20.0f ? w : 180.0f, 36.0f), ImGuiButtonFlags_EnableNav);
    const bool foc = ImGui::IsItemFocused();
    if (foc) {
        g_sliderFocusedThisFrame = true;
        if (g_stepDirThisFrame != 0) {
            const float step = (hi - lo) >= 2.0f ? 0.10f : 0.05f;
            float nv = std::clamp(*v + g_stepDirThisFrame * step, lo, hi);
            if (fabsf(nv - *v) > 1e-5f) {
                *v = nv;
                return true;
            }
        }
    }
    return false;
}

struct InputSnapshot {
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool accept = false;
    bool back = false;
    int  pendingTabDelta = 0;
    int  pendingStepDir = 0;
    bool pendingClose = false;
};

static void ClearImGuiNav(ImGuiIO& io) {
    io.AddKeyEvent(ImGuiKey_UpArrow, false);
    io.AddKeyEvent(ImGuiKey_DownArrow, false);
    io.AddKeyEvent(ImGuiKey_LeftArrow, false);
    io.AddKeyEvent(ImGuiKey_RightArrow, false);
    io.AddKeyEvent(ImGuiKey_Enter, false);
    io.AddKeyEvent(ImGuiKey_Space, false);
    io.AddKeyEvent(ImGuiKey_Escape, false);
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp, false);
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown, false);
    io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, false);
    io.AddKeyEvent(ImGuiKey_GamepadDpadRight, false);
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, false);
    io.AddKeyEvent(ImGuiKey_GamepadFaceRight, false);
}

} // namespace

struct VrMenu::Impl {
    std::mutex mtx;
    VrConfig cfg;
    VrMenuCallbacks cbs;
    VrLiveMetrics metrics{};
    XrHostStats xrStats{};

    std::atomic<bool> open{false};
    int tab = 0;
    bool needFocus = true;
    bool sliderFocusedPrev = false;

    // Input polling state (main thread)
    DWORD bothSticksStart = 0;
    bool bothSticksTriggered = false;
    bool prevToggleKey = false;
    bool prevEscKey = false;
    bool prevTabPrevKey = false;
    bool prevTabNextKey = false;
    WORD prevButtons = 0;

    // Step auto-repeat state for ONESTEP sliders
    int   heldStepDir = 0;
    DWORD stepHoldStart = 0;
    DWORD stepLastFire = 0;

    InputSnapshot inputSnap{};

    std::string flashMsg;
    DWORD flashUntil = 0;

    // ImGui D3D11 context (owned exclusively by XR worker thread)
    ImGuiContext* imguiCtx = nullptr;
    ID3D11Device* imguiDev = nullptr;

    void SetFlashLocked(const char* msg, DWORD ms = 2200) {
        flashMsg = msg ? msg : "";
        flashUntil = GetTickCount() + ms;
    }

    void SetOpenLocked(bool want) {
        bool was = open.exchange(want);
        if (was != want) {
            rlog::Write("MENU %s", want ? "opened" : "closed");
            if (want) {
                needFocus = true;
                sliderFocusedPrev = false;
                inputSnap = InputSnapshot{};
            } else {
                if (cbs.onSaveConfig) cbs.onSaveConfig();
            }
            if (cbs.onMenuOpenChanged) cbs.onMenuOpenChanged(want);
        }
    }

    void EnsureImGui(ID3D11Device* dev, ID3D11DeviceContext* ctx) {
        if (imguiCtx && imguiDev == dev) return;
        if (imguiCtx) {
            ImGui::SetCurrentContext(imguiCtx);
            ImGui_ImplDX11_Shutdown();
            ImGui::DestroyContext(imguiCtx);
            imguiCtx = nullptr;
        }
        IMGUI_CHECKVERSION();
        imguiCtx = ImGui::CreateContext();
        ImGui::SetCurrentContext(imguiCtx);
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        replaced::panel_look::style(io, &StepFloatSlider, &StepIntSlider);
        ImGui_ImplDX11_Init(dev, ctx);
        imguiDev = dev;
    }
};

void VrMenu::Init(const VrConfig& cfg, VrMenuCallbacks cbs) {
    if (!m_impl) m_impl = new Impl();
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    m_impl->cfg = cfg;
    m_impl->cbs = std::move(cbs);
}

void VrMenu::Shutdown() {
    if (!m_impl) return;
    if (m_impl->imguiCtx) {
        ImGui::SetCurrentContext(m_impl->imguiCtx);
        ImGui_ImplDX11_Shutdown();
        ImGui::DestroyContext(m_impl->imguiCtx);
        m_impl->imguiCtx = nullptr;
    }
    delete m_impl;
    m_impl = nullptr;
}

void VrMenu::SetRawXInputFn(void* fn) {
    g_rawXInputOverride = (fn_XInputGetState)fn;
}

bool VrMenu::IsOpen() const {
    return m_impl && m_impl->open.load();
}

void VrMenu::SetOpen(bool open) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    m_impl->SetOpenLocked(open);
}

void VrMenu::SetTab(int tab) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    int clamped = std::clamp(tab, 0, kTabCount - 1);
    if (clamped != m_impl->tab) {
        m_impl->tab = clamped;
        m_impl->needFocus = true;
    }
}

void VrMenu::UpdateConfig(const VrConfig& cfg) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    m_impl->cfg = cfg;
}

void VrMenu::UpdateMetrics(const VrLiveMetrics& metrics, const XrHostStats& xrStats) {
    if (!m_impl) return;
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    m_impl->metrics = metrics;
    m_impl->xrStats = xrStats;
}

bool VrMenu::PollInput(bool forceToggle) {
    if (!m_impl) return false;
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    DWORD now = GetTickCount();

    // Keyboard toggle (Insert or F10)
    const bool toggleKey = ((GetAsyncKeyState(VK_INSERT) & 0x8000) != 0) ||
                           ((GetAsyncKeyState(VK_F10) & 0x8000) != 0);
    bool toggleReq = forceToggle || (toggleKey && !m_impl->prevToggleKey);
    m_impl->prevToggleKey = toggleKey;

    // Poll XInput (all 4 slots)
    WORD padButtons = 0;
    float lx = 0.0f, ly = 0.0f;
    if (auto fn = GetXInputFn()) {
        for (DWORD i = 0; i < 4; i++) {
            XINPUT_STATE st{};
            if (fn(i, &st) == ERROR_SUCCESS) {
                padButtons |= st.Gamepad.wButtons;
                const float slx = st.Gamepad.sThumbLX / 32768.0f;
                const float sly = st.Gamepad.sThumbLY / 32768.0f;
                if (fabsf(slx) > fabsf(lx)) lx = slx;
                if (fabsf(sly) > fabsf(ly)) ly = sly;
            }
        }
    }

    // Hold L3 + R3 for 0.5 s to toggle VR panel
    const bool bothSticks = (padButtons & (XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB)) ==
                            (XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB);
    if (bothSticks) {
        if (m_impl->bothSticksStart == 0) m_impl->bothSticksStart = now;
        if (!m_impl->bothSticksTriggered && (now - m_impl->bothSticksStart >= 500)) {
            m_impl->bothSticksTriggered = true;
            toggleReq = true;
        }
    } else {
        m_impl->bothSticksStart = 0;
        m_impl->bothSticksTriggered = false;
    }

    if (toggleReq) {
        m_impl->SetOpenLocked(!m_impl->open.load());
    }

    const bool isOpen = m_impl->open.load();
    const WORD rising = (WORD)(padButtons & ~m_impl->prevButtons);
    m_impl->prevButtons = padButtons;

    if (!isOpen) {
        m_impl->heldStepDir = 0;
        return false;
    }

    // Tab switching: LB/RB or Q/E or PageUp/PageDown
    const bool kPrevTab = ((GetAsyncKeyState('Q') & 0x8000) != 0) || ((GetAsyncKeyState(VK_PRIOR) & 0x8000) != 0);
    const bool kNextTab = ((GetAsyncKeyState('E') & 0x8000) != 0) || ((GetAsyncKeyState(VK_NEXT) & 0x8000) != 0);
    if ((rising & XINPUT_GAMEPAD_LEFT_SHOULDER) || (kPrevTab && !m_impl->prevTabPrevKey)) {
        m_impl->inputSnap.pendingTabDelta -= 1;
    }
    if ((rising & XINPUT_GAMEPAD_RIGHT_SHOULDER) || (kNextTab && !m_impl->prevTabNextKey)) {
        m_impl->inputSnap.pendingTabDelta += 1;
    }
    m_impl->prevTabPrevKey = kPrevTab;
    m_impl->prevTabNextKey = kNextTab;

    // Close: B / Back / Escape
    const bool escKey = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    if ((rising & (XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_BACK)) || (escKey && !m_impl->prevEscKey)) {
        m_impl->inputSnap.pendingClose = true;
    }
    m_impl->prevEscKey = escKey;

    // Discrete navigation (map Left Stick past wide 0.55 deadzone onto D-pad, never raw LStick!)
    const bool kUp    = (GetAsyncKeyState(VK_UP) & 0x8000) != 0;
    const bool kDown  = (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
    const bool kLeft  = (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0;
    const bool kRight = (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
    const bool kAcc   = ((GetAsyncKeyState(VK_RETURN) & 0x8000) != 0) || ((GetAsyncKeyState(VK_SPACE) & 0x8000) != 0);

    const bool up    = ((padButtons & XINPUT_GAMEPAD_DPAD_UP) != 0)    || (ly >  0.55f) || kUp;
    const bool down  = ((padButtons & XINPUT_GAMEPAD_DPAD_DOWN) != 0)  || (ly < -0.55f) || kDown;
    const bool left  = ((padButtons & XINPUT_GAMEPAD_DPAD_LEFT) != 0)  || (lx < -0.55f) || kLeft;
    const bool right = ((padButtons & XINPUT_GAMEPAD_DPAD_RIGHT) != 0) || (lx >  0.55f) || kRight;
    const bool acc   = ((padButtons & XINPUT_GAMEPAD_A) != 0) || kAcc;

    m_impl->inputSnap.up     = up;
    m_impl->inputSnap.down   = down;
    m_impl->inputSnap.left   = left;
    m_impl->inputSnap.right  = right;
    m_impl->inputSnap.accept = acc;
    m_impl->inputSnap.back   = ((padButtons & XINPUT_GAMEPAD_B) != 0) || escKey;

    // Generate crisp ONESTEP ticks for sliders (immediate on press, then repeat after 280 ms every 85 ms)
    const int curDir = left ? -1 : (right ? 1 : 0);
    if (curDir == 0) {
        m_impl->heldStepDir = 0;
    } else if (curDir != m_impl->heldStepDir) {
        m_impl->heldStepDir = curDir;
        m_impl->stepHoldStart = now;
        m_impl->stepLastFire = now;
        m_impl->inputSnap.pendingStepDir += curDir;
    } else if ((now - m_impl->stepHoldStart) >= 280 && (now - m_impl->stepLastFire) >= 85) {
        m_impl->stepLastFire = now;
        m_impl->inputSnap.pendingStepDir += curDir;
    }

    return m_impl->open.load();
}

void VrMenu::DrawD3D11(ID3D11Device* dev, ID3D11DeviceContext* ctx, int w, int h, bool& outVisible) {
    if (!m_impl || !m_impl->open.load()) {
        outVisible = false;
        return;
    }
    outVisible = true;

    VrConfig c;
    VrLiveMetrics met;
    XrHostStats xs;
    VrMenuCallbacks cbs;
    InputSnapshot snap{};
    int tab = 0;
    bool needFocus = false;
    std::string flash;
    {
        std::lock_guard<std::mutex> lk(m_impl->mtx);
        c = m_impl->cfg;
        met = m_impl->metrics;
        xs = m_impl->xrStats;
        cbs = m_impl->cbs;
        snap = m_impl->inputSnap;
        m_impl->inputSnap.pendingTabDelta = 0;
        m_impl->inputSnap.pendingStepDir = 0;
        m_impl->inputSnap.pendingClose = false;
        if (snap.pendingClose) {
            m_impl->SetOpenLocked(false);
            outVisible = false;
            return;
        }
        if (snap.pendingTabDelta != 0) {
            m_impl->tab = ((m_impl->tab + snap.pendingTabDelta) % kTabCount + kTabCount) % kTabCount;
            m_impl->needFocus = true;
        }
        tab = m_impl->tab;
        needFocus = m_impl->needFocus;
        m_impl->needFocus = false;
        if (GetTickCount() < m_impl->flashUntil) flash = m_impl->flashMsg;
    }

    m_impl->EnsureImGui(dev, ctx);
    ImGui::SetCurrentContext(m_impl->imguiCtx);
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)w, (float)h);
    io.DeltaTime = 1.0f / 90.0f;

    // Feed discrete navigation events safely on the XR thread (mute Left/Right when a slider owns focus!)
    const bool muteLR = m_impl->sliderFocusedPrev;
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp,    snap.up);
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown,  snap.down);
    io.AddKeyEvent(ImGuiKey_GamepadDpadLeft,  muteLR ? false : snap.left);
    io.AddKeyEvent(ImGuiKey_GamepadDpadRight, muteLR ? false : snap.right);
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown,  snap.accept);
    io.AddKeyEvent(ImGuiKey_GamepadFaceRight, snap.back);

    g_stepDirThisFrame = (snap.pendingStepDir > 0) ? 1 : (snap.pendingStepDir < 0 ? -1 : 0);
    g_sliderFocusedThisFrame = false;

    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();

    namespace th = replaced::panel_look;

    // Status chips in the top-right header (exact shared layout)
    char fpsChip[32];
    std::snprintf(fpsChip, sizeof(fpsChip), "%.0f FPS", met.fps > 0.1f ? met.fps : 90.0f);
    const bool stereoActive = (met.focusDist > 0.5f);
    const char* modeChip = (xs.activeLayerMode == 0) ? "FLOATING" : "STEADY";
    const th::Chip chips[3] = {
        { stereoActive ? "3D STEREO" : "2D STAGE", stereoActive },
        { modeChip, true },
        { fpsChip, xs.state == 2 }
    };

    bool tabChanged = false;
    th::begin("PHOENIX CORP // R.E.A.C.H. INTERFACE", "REPLACED VR",
              chips, 3, kTabs, kTabCount, kQuietFrom, tab, tabChanged, NowSeconds());

    auto focusFirst = [&]() {
        if (needFocus) {
            th::request_focus();
            needFocus = false;
        }
    };

    bool cfgChanged = false;
    bool reqRecenter = false;
    bool reqSave = false;
    bool reqEyeCheck = false;
    bool reqShot = false;
    bool reqClose = false;
    const char* newFlash = nullptr;

    const float cw = th::card_w(), ch = th::card_h();
    switch (tab) {
    case 0: { // STAGE
        th::begin_card(cw, ch, "01 // DIORAMA STAGE", "STAGE",
                       "Where the 21:9 cinema stage floats, and how deep the 3D world feels.");
        focusFirst();

        int distCm = (int)std::round(c.stageDistance * 100.0f);
        if (th::slider_row("s_dist", "Stage distance",
                           "Distance from you to the floating 21:9 stage.",
                           &distCm, 50, 600, "%d cm")) {
            c.stageDistance = distCm * 0.01f;
            cfgChanged = true;
        }

        int widthCm = (int)std::round(c.stageWidth * 100.0f);
        if (th::slider_row("s_width", "Stage width",
                           "Width of the 21:9 diorama window.",
                           &widthCm, 80, 600, "%d cm")) {
            c.stageWidth = widthCm * 0.01f;
            cfgChanged = true;
        }

        int wsPct = (int)std::round(c.worldScale * 100.0f);
        if (th::slider_row("s_scale", "World scale",
                           "Higher makes the world feel larger; lower feels miniature.",
                           &wsPct, 20, 300, "%d %%")) {
            c.worldScale = wsPct * 0.01f;
            cfgChanged = true;
        }

        int popPct = (int)std::round(c.popOut * 100.0f);
        if (th::slider_row("s_pop", "Pop-out",
                           "0% stays behind the screen. Raise to pull scene out.",
                           &popPct, 0, 100, "%d %%")) {
            c.popOut = popPct * 0.01f;
            cfgChanged = true;
        }

        th::group("COMFORT & ALIGNMENT");
        if (th::toggle_row("s_shake", "Screen shake",
                           "Camera shake on hits. Off is steadier in VR.",
                           &c.screenShake)) {
            cfgChanged = true;
        }
        if (th::button_row("s_rec", "Re-centre the stage",
                           "Look straight ahead, then press to anchor.",
                           "RE-CENTRE")) {
            reqRecenter = true;
            newFlash = "STAGE RE-CENTRED";
        }
        break;
    }

    case 1: { // PICTURE
        th::begin_card(cw, ch, "02 // DISPLAY & PASSTHROUGH", "PICTURE",
                       "Image sharpness, post-processing, and how the stage blends with your room.");
        focusFirst();

        int sharpPct = (int)std::round(c.sharpen * 100.0f);
        if (th::slider_row("p_sharp", "Sharpen",
                           "Contrast-adaptive sharpening for crisper pixel art and edges.",
                           &sharpPct, 0, 100, "%d %%")) {
            c.sharpen = sharpPct * 0.01f;
            cfgChanged = true;
        }

        if (th::toggle_row("p_dof", "Depth of field & motion blur",
                           "Off keeps foreground consoles and deep backgrounds razor-sharp in VR.",
                           &c.depthOfField)) {
            cfgChanged = true;
        }

        const char* pNames[3] = { "Auto", "Steady", "Floating" };
        const char* pSubs[3]  = { "Steady on VD", "Zero head-turn shear", "Direct quad layer" };
        if (th::choice_row("p_mode", "Picture mode",
                           "Steady renders inside each eye view and stays rock-solid under Virtual Desktop.",
                           pNames, pSubs, 3, &c.pictureMode)) {
            cfgChanged = true;
        }

        th::group("ROOM & PASSTHROUGH");
        const char* sNames[3] = { "Black", "Green", "Transparent" };
        const char* sSubs[3]  = { "Dark cinema room", "VD chroma-key", "Native alpha" };
        if (th::choice_row("p_sur", "Surround",
                           "What fills the space around the floating 21:9 stage.",
                           sNames, sSubs, 3, &c.surround)) {
            cfgChanged = true;
        }

        if (c.surround == 1) {
            th::note("Virtual Desktop chroma-key: in VD > Streaming > VR Passthrough > Configure, nudge Similarity / Smoothness (and keep VD video sharpening low) to trim the 1-2 px green video edge outside the window.");
        }

        if (th::toggle_row("p_mir", "Desktop mirror",
                           "Show the left-eye view on your PC monitor.",
                           &c.desktopMirror)) {
            cfgChanged = true;
        }
        break;
    }

    case 2: { // MENU
        th::begin_card(cw, ch, "03 // INTERFACE", "MENU",
                       "Size and placement of this VR panel, plus saved settings.");
        focusFirst();

        int mSizePct = (int)std::round(c.menuSize * 100.0f);
        if (th::slider_row("m_size", "Panel size",
                           "Overall scale of this VR settings panel.",
                           &mSizePct, 60, 180, "%d %%")) {
            c.menuSize = mSizePct * 0.01f;
            cfgChanged = true;
        }

        int mDistCm = (int)std::round(c.menuDistance * 100.0f);
        if (th::slider_row("m_dist", "Panel distance",
                           "How far in front of you this panel floats.",
                           &mDistCm, 50, 300, "%d cm")) {
            c.menuDistance = mDistCm * 0.01f;
            cfgChanged = true;
        }

        int mHeightCm = (int)std::round(c.menuHeight * 100.0f);
        if (th::slider_row("m_hgt", "Panel height",
                           "Raise or lower this panel relative to eye level.",
                           &mHeightCm, -50, 50, "%+d cm")) {
            c.menuHeight = mHeightCm * 0.01f;
            cfgChanged = true;
        }

        th::group("SETTINGS");
        if (th::button_row("m_save", "Save settings now",
                           "Write current preferences to ReplacedVR.ini.",
                           "SAVE NOW")) {
            reqSave = true;
            newFlash = "SETTINGS SAVED";
        }
        if (th::button_row("m_rst", "Reset to defaults",
                           "Restore all settings to recommended defaults.",
                           "RESET")) {
            c.ResetDefaults();
            cfgChanged = true;
            newFlash = "DEFAULTS RESTORED";
        }
        if (th::button_row("m_cls", "Close VR panel",
                           "Save settings and return to REPLACED.",
                           "CLOSE")) {
            reqClose = true;
        }
        break;
    }

    default: { // TESTS
        th::begin_card(cw, ch, "04 // DIAGNOSTICS", "TESTS",
                       "Verification captures and live runtime telemetry.");
        focusFirst();

        if (th::button_row("t_eye", "Same-camera L=R check",
                           "Captures both eyes from one viewpoint to verify zero per-eye shader leaks.",
                           "RUN CHECK")) {
            reqEyeCheck = true;
            newFlash = "EYE CHECK TRIGGERED";
        }
        if (th::button_row("t_shot", "Save eye snapshots",
                           "Saves current left and right headset images into ReplacedVR\\captures.",
                           "CAPTURE")) {
            reqShot = true;
            newFlash = "SNAPSHOTS SAVED";
        }
        if (th::button_row("t_rec", "Re-centre stage",
                           "Anchors the stage straight ahead of your current gaze.",
                           "RE-CENTRE")) {
            reqRecenter = true;
            newFlash = "STAGE RE-CENTRED";
        }

        th::group("LIVE TELEMETRY");
        char buf[160];
        std::snprintf(buf, sizeof(buf), "%s  (%dx%d @ %.0f Hz)",
                      xs.systemName.empty() ? "OpenXR Headset" : xs.systemName.c_str(),
                      xs.recW, xs.recH, xs.periodMs > 0.1f ? (1000.0f / xs.periodMs) : 90.0f);
        th::info_row("Headset", buf);

        std::snprintf(buf, sizeof(buf), "%s  |  %s",
                      xs.runtimeName.empty() ? "OpenXR" : xs.runtimeName.c_str(),
                      xs.activeLayerMode == 0 ? "Floating Panel (Quads)" : "Steady (In-Eye Projection)");
        th::info_row("Runtime & layer", buf);

        std::snprintf(buf, sizeof(buf), "%dx%d  (21:9 Diorama)", met.stageW, met.stageH);
        th::info_row("Stage resolution", buf);

        std::snprintf(buf, sizeof(buf), "%.1f pairs/s  |  %.2f ms eye CPU  |  %.2fx speed",
                      met.fps, met.eyeCpuMs, met.gameSpeed);
        th::info_row("Frame rate & CPU", buf);

        std::snprintf(buf, sizeof(buf), met.focusDist > 0.5f ? "%.1f units (3D locked)" : "Menu / flat stage",
                      met.focusDist);
        th::info_row("Focus anchor", buf);

        std::snprintf(buf, sizeof(buf), "%llu submitted  |  %llu repeated",
                      (unsigned long long)xs.submittedPairs, (unsigned long long)xs.repeatedPairs);
        th::info_row("XR stereo pairs", buf);
        break;
    }
    }

    th::end(newFlash ? newFlash : flash.c_str());

    m_impl->sliderFocusedPrev = g_sliderFocusedThisFrame;

    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    // Commit any changes / actions back to shared state
    if (tabChanged || cfgChanged || newFlash || reqClose) {
        std::lock_guard<std::mutex> lk(m_impl->mtx);
        if (tabChanged) {
            m_impl->tab = tab;
            m_impl->needFocus = true;
        }
        if (cfgChanged) m_impl->cfg = c;
        if (newFlash) m_impl->SetFlashLocked(newFlash);
        if (reqClose) {
            ClearImGuiNav(io);
            m_impl->SetOpenLocked(false);
        }
    }
    if (cfgChanged && cbs.onConfigChanged) cbs.onConfigChanged(c);
    if (reqRecenter && cbs.onRecenter) cbs.onRecenter();
    if (reqSave && cbs.onSaveConfig) cbs.onSaveConfig();
    if (reqEyeCheck && cbs.onRunEyeCheck) cbs.onRunEyeCheck();
    if (reqShot && cbs.onSaveStereoShot) cbs.onSaveStereoShot();
}
