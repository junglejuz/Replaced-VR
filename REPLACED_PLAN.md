# REPLACED VR (`replacedvr`) — Implementation Plan

**Looked up:**
- `VR_ESSENTIALS.md` (§1–§11), `SESSION_START.md`, `essentials/stereo.md`, `essentials/lens.md`, `VR_HUD_GUIDE.md` (Virtual Desktop steady projection layer, per-eye HUD depth, native same-frame stereo only — no AER, runtime-owned pacing, FOCUSED-state auto-recenter, SteamVR compatibility).
- `references/vr-modding-playbook/` @ `b955f224`: `docs/start-new-port.md` (`PORT-00`–`PORT-13`, Hybrid route), `docs/18-beyond-the-native-injector.md` (`#unity-vr-flip`, `META-006`: check built-in Unity VR first — ruled out here because Unity 6 removed legacy `enabledVRDevices`, REPLACED ships no XR plugins, and uses a custom SRP).
- Prior Unity 2.5D VR references (all MIT by `scubasteve2365`):
  - **Ori and the Blind Forest: DE (`OriVR`)** (`orivr/src/`, `orivr/NOTES.md`): Unity 5.3 x86 Mono, Built-in RP, D3D11, BepInEx + `OriVRNative.dll`. Off-axis diorama projection through a room-fixed stage (`EyeProjection`), same-tick native stereo, and our `SCREENROOM` in-eye projection-layer fix for Virtual Desktop (eliminates VD quad shearing) + `FOCUSED` (state 5) auto-recenter fix.
  - **Cuphead (`CupheadVR`)** (`E:\Games\Trial\Cuphead`): Unity 2017.4.9 x64 Mono, Built-in RP, D3D11, BepInEx + `CupheadVRNative.dll`. Diorama stage, film grain / color fringe controls, edge-match trimming, smooth motion interpolation (mostly 2D-sprite-specific; secondary reference because REPLACED has real 3D geometry).
  - **Ori and the Will of the Wisps (`OriWotWVR`)** (`E:\Games\Steam\steamapps\common\Ori and the Will of the Wisps\OriWotWVR`): Unity x64 **IL2CPP**, **D3D11**, **custom SRP (`MoonRenderPipeline`)**. **Zero BepInEx** — pure native C++ `winhttp.dll` proxy + `OriWotWVRNative.dll` hooking `il2cpp_runtime_invoke` and `MoonRenderPipeline.Render`, allocating two per-eye pipeline views, copying via a 4-slot shared D3D11 texture ring to a dedicated OpenXR device, with steady projection-layer rendering under VD, CAS sharpening, surround/passthrough modes, and an in-headset Dear ImGui panel (L3+R3 or `Insert`). **Primary architectural template for REPLACED.**

---

## 1. Target Profile (`PORT-00` / `PORT-02`)

- **Game:** REPLACED (Sad Cat Studios), `G:\Games\Trial\REPLACED`
- **Engine:** Unity `6000.0.63f1` (Unity 6), x64 `[STATIC]`
- **Scripting Backend:** **IL2CPP** (`GameAssembly.dll` + `Replaced_Data\il2cpp_data\Metadata\global-metadata.dat`, metadata v31, 371 standard `il2cpp_*` C API exports present, unobfuscated `Replaced.Rendering.dll` and `SadCatStudios.*` types) `[STATIC]`
- **Graphics API:** **Direct3D 11 (`11.1`)** observed in `C:\Users\jungl\AppData\LocalLow\SadCatStudios\Replaced\Player.log` (Demo on same Unity `6000.0.63f1`; `boot.config` sets `gfx-enable-gfx-jobs=1`, `gfx-threading-mode=6` which Unity reverts to `kGfxThreadingModeClientWorkerJobs` on D3D11). Note: `D3D12\D3D12Core.dll` is present in the folder — Milestone 0 probe will confirm D3D11 vs D3D12 live on the full build (`[STATIC]` + Demo `[LIVE]`, full build `[LIVE]` pending).
- **Render Pipeline:** **Custom Scriptable Render Pipeline** in `Replaced.Rendering.dll`: `SadCatStudios.Rendering.ScsRenderPipeline` (no URP/HDRP) `[STATIC]`.
- **Anti-Cheat / DRM:** None observed (`steam_api64.dll` / `steam_emu.ini` only) `[STATIC]`.
- **Proxy DLL Hook Point:** `UnityPlayer.dll` directly imports `WINHTTP.dll` (and `VERSION.dll`, `d3d11.dll`, `dxgi.dll`) `[STATIC]`.
- **Target File Hashes (SHA-256):**
  - `Replaced.exe`: `333CB6CC17626300F1B964D8B894CCAD772B06EC649BF6D81768E89B1ABF79BA`
  - `GameAssembly.dll`: `E210F14265B94E68634D47038E5A5CA14DB3E2F4B9727E371240ED29DBD98A28`
  - `UnityPlayer.dll`: `B407F9A487761668F89B40BCD41AAF9FE7EF18DF86733D7B308196AE0D6D4C0F`
- **Target VR Design (`PORT-00`):**
  - **Presentation:** Native same-frame stereoscopic **3D diorama stage** floating in front of the player (like `OriVR` / `OriWotWVR` / `CupheadVR`), rendered through **Virtual Desktop (VDXR) on Quest 3** as the primary headset target, and also compatible with **SteamVR OpenXR** for other players (`VR_ESSENTIALS.md` §1, §11).
  - **Stereo rung:** **R1 Native Same-Frame Stereo** — both eyes rendered from the same simulation tick and the same OpenXR pose sample (never AER, never depth reprojection).
  - **Controls:** Gamepad / keyboard+mouse (no motion controls in v1). In-headset VR menu opened via holding both thumbsticks (L3+R3, 0.5 s) or `Insert`.
  - **Completeness tier:** T2 (true native 6DOF-tracked stereoscopic diorama with parallax when leaning/tilting your head, clean HUD/subtitles, comfortable post-processing, steady VD projection layer, in-headset settings panel, clean install/uninstall).

---

## 2. Authority Map & REPLACED Architecture Findings (`PORT-01`, `[STATIC]`)

| Layer | Owns | Access / Route |
|---|---|---|
| `winhttp.dll` proxy + `ReplacedVRNative.dll` | Mod entry, OpenXR session, D3D11 shared-ring transport, steady in-eye projection pass, CAS sharpening, ImGui VR menu, XInput/Rewired pause-gating | **Source-owned (our C++ DLLs)**; chains `winhttp_chain.dll` if present |
| `GameAssembly.dll` (`Replaced.Rendering.dll`) | `ScsRenderPipeline`, `SceneRenderPipeline`, `UIRenderPipeline`, `SceneFrameManager`, `PostProcessingParams`, `PresentToCameraRTPass`, `VolumetricStage` | **Hybrid (IL2CPP C API + MinHook)** — resolve classes/methods/fields by name at runtime, hook `ScsRenderPipeline.Render` / `RenderSceneCamera` |
| `GameAssembly.dll` (`Assembly-CSharp.dll`) | `CinemachineBrainWrapper`, `CameraShakeOptions`, `CinemachineNoiseGlobalExtension`, `VisualSettings`, `GameplaySettings`, `PauseManager`, `InputManager`, `FrameLocker`, `CameraResolution` | **Hybrid (IL2CPP C API + MinHook)** |
| `UnityPlayer.dll` | Native Unity 6 engine, `Camera` icalls, `RenderTexture`, `GL.IssuePluginEvent`, D3D11 device & swapchain | **Closed native** — accessed via Unity IL2CPP methods & `Texture.GetNativeTexturePtr()` / `GL::GLIssuePluginEvent` |

### Key `Replaced.Rendering.dll` Discoveries (`[STATIC]`)
1. **`ScsRenderPipeline` (`SadCatStudios.Rendering.ScsRenderPipeline`):**
   - Methods: `Render(2)`, `RenderSceneCamera(5)`, `BeforeRendering(3)`, `GetFrameManager(1)`, `get_PlayerCharacterBounds(0)`, `get_DofAutofocusTarget(0)`.
   - Fields: `_config`, `_frameManager` (`SceneFrameManager`), `_frameResultTextures` (`FrameResultTextures`), `_globalCBuffers`, `_sceneRP` (`SceneRenderPipeline`), `_uiRenderPipeline` (`UIRenderPipeline`), `_presentPass` (`PresentToCameraRTPass`).
   - **Clean World vs UI split:** `CameraRenderingPath` enum explicitly separates `Scene` from `UI`, with `SceneRenderPipeline` and `UIRenderPipeline` completely decoupled!
2. **Per-eye temporal history isolation (`SceneFrameManager` & `SceneFrame`):**
   - `SceneFrameManager` holds `_sceneFrames` (ring of `SceneFrame`), `_currFrameIdx`, `_taaJitterSampleIndex`, `MoveToNextFrame()`.
   - Each `SceneFrame` stores `_prevFrame`, `_projectionViewMatrix`, `_nonJitteredProjectionViewMatrix`, `VolumetricProjectionData`, TAA color history, CoC/Bokeh TAA history, motion-blur history, HiZ, GI, and volumetric scattering buffers.
   - **Plan:** Allocate **two `SceneFrameManager` instances** (one for left eye, one for right eye) and swap `ScsRenderPipeline._frameManager` (or hook `GetFrameManager`) per eye, keeping the same TAA jitter index on both eyes! That prevents cross-eye TAA ghosting, volumetric fog shimmer, and stale previous-frame matrices.
3. **True 3D camera + dynamic convergence plane (key difference from Ori):**
   - Ori's camera is strictly axis-aligned along `-Z` with gameplay on `z = 0`.
   - REPLACED uses **Cinemachine** (`CinemachineBrainWrapper`, `CinemachineDollyController`, `CinemachineCameraZone`, `CinemachineLookAroundExtension`) — the camera pans, dollies, and rotates cinematically in 3D!
   - **Solution:** Compute the off-axis eye offset and frustum in **camera-local space** (along the camera's local Right, Up, Forward vectors, never assuming world `z = 0`). Determine the stage convergence distance `dist` dynamically from the player's plane using `ScsRenderPipeline.get_PlayerCharacterBounds()` (or `get_DofAutofocusTarget()`), projected onto the camera's forward ray, smoothed gently so cuts/pans stay rock-solid, with user-adjustable **Pop-out** and **Depth** sliders!
4. **VR-hostile post-processing & camera shake:**
   - `PostProcessingParams` exposes clean toggles/params for `depthOfField.on`, `motionBlur.isOn`, `antiAliasing.on`.
   - `PresentToCameraRTParams` exposes `filmGrain`, `lensDistortion`, `vignette` (note: vignette & lens distortion break stereo fusion in VR — `VR_ESSENTIALS.md` §3 / `lens.md` — so force off or expose 0–100% sliders like CupheadVR).
   - `PixelizationParams` (`resolution`, `posterizationLevels`): REPLACED's art style uses pixelization/posterization. Keep intact by default, verify how it interacts with off-axis stereo & resolution scaling, and expose a debug/comfort toggle if needed.
   - Screen shake: `GameplaySettings.CameraShake`, `CameraShakeOptions.GenerateImpulse`, `CinemachineNoiseGlobalExtension` (off by default in VR, toggleable in Stage tab like OriWotWVR).
   - Aspect/letterbox cropping: `PresentToCameraRTPass` has `kFullscreenPassID` and `kCroppedPassID`, and `CameraResolution` / `CameraAspect` control aspect ratio — inspect live so the stage uses full crisp aspect without unintended black bars or mismatched FOV.
5. **Input & Pause:**
   - REPLACED uses **Rewired** (`SadCatStudios.PlayerInput.InputManager` + `Rewired_DirectInput.dll` / `Rewired_WindowsGamingInput.dll` + `XInput`).
   - Unlike OriWotWVR (which only needed XInput + `UnityEngine.Input`), REPLACED can read gamepads through Windows Gaming Input / DirectInput / XInput, so gating `SadCatStudios.PlayerInput.InputManager.EnableGeneralInput(false)` (or hooking its read methods) + `PauseManager.OnPause()` while our VR menu is open is much cleaner and works for Xbox, PlayStation, and keyboard/mouse alike!

---

## 3. Architecture Overview (Matching `OriWotWVR` + `VR_ESSENTIALS.md`)

```text
Game folder: G:\Games\Trial\REPLACED\
├── winhttp.dll                  (thin proxy -> chains winhttp_chain.dll if present -> loads ReplacedVR\ReplacedVRNative.dll)
└── ReplacedVR\
    ├── ReplacedVRNative.dll     (IL2CPP hooks + stereo diorama renderer + OpenXR host + ImGui VR panel)
    ├── openxr_loader.dll        (64-bit Khronos OpenXR loader)
    ├── ReplacedVR.ini           (user settings)
    └── fonts\                   (clean readable UI fonts for the VR panel)
```

### Rendering & Frame Pacing Pipeline
1. **Bootstrap:** `winhttp.dll` loads `ReplacedVRNative.dll`. A MinHook on `GameAssembly.dll!il2cpp_runtime_invoke` catches the main thread once IL2CPP is initialized, resolves all Unity and `SadCatStudios.*` classes/methods/fields by name, and installs our render/settings/input hooks.
2. **OpenXR Host (Dedicated D3D11 Device + 4-Slot Shared Texture Ring, per `OriWotWVR`):**
   - Separate OpenXR worker thread creates its own D3D11 device on the runtime's adapter LUID, initializes OpenXR (`XR_KHR_D3D11_enable`), and checks implicit API layers.
   - **Virtual Desktop & SteamVR support (`VR_ESSENTIALS.md` §1, §8, §11):**
     - **Steady mode (default on Virtual Desktop):** renders each eye's diorama image onto the 3D stage rectangle inside a full-view `XR_COMPOSITION_LAYER_PROJECTION` swapchain at the runtime's recommended near-square eye size (`2284x2448` on Quest 3/VD), attaching the exact `pose` and `fov` used to render that eye image. Eliminates VD quad shearing and jitter.
     - **Floating Panel mode (option / SteamVR auto):** submits per-eye `XR_COMPOSITION_LAYER_QUAD` layers (plus SteamVR `STAGE` reference space handling per §11).
     - **Surround modes:** Black (default), Chroma-Key Green (for VD passthrough), or Transparent (where supported by runtime).
     - **Auto-recenter:** waits until `XR_SESSION_STATE_FOCUSED` (5) before placing the initial stage (avoids VD's pre-focus stand-in pose).
     - **Never submit zero layers** (`VR_ESSENTIALS.md` §4): re-submit the last valid pair if a frame is slow/loading, preventing black blinks.
3. **Same-Tick Native Stereo in `ScsRenderPipeline`:**
   - Hook `ScsRenderPipeline.Render(context, cameras)`.
   - On the game's active `Scene` camera (and `UI` camera):
     - Sample the latest OpenXR eye poses (from the current frame's single `xrWaitFrame` / `xrLocateViews` — same pose for both eyes).
     - Compute camera-local eye offsets `(dx, dy, dz)` relative to the room-fixed stage, scaled by `StageWidth`, `Depth`, and `PopOut`, using the live convergence distance from `PlayerCharacterBounds` / `DofAutofocusTarget`.
     - For `eye = 0` (Left) and `eye = 1` (Right):
       - Swap `ScsRenderPipeline._frameManager` to `eyeFrameManager[eye]` (syncing `_taaJitterSampleIndex` so both eyes share the same jitter phase).
       - Set off-axis `worldToCameraMatrix` and `projectionMatrix` on the scene camera and render to `eyeSceneRT[eye]` (using the eye's resolution calculated from the headset's recommended pixel density across the stage).
     - Restore the camera's matrices and `_frameManager`.
     - Composite the **UI / HUD / Subtitles** cleanly onto the stage plane (so UI sits flush at stage depth, razor-sharp and effortlessly fusible — with a future option to nudge HUD slightly forward/back in depth!).
     - Copy left & right eye textures into the next free slot of the 4-slot shared D3D11 ring via `GL.IssuePluginEvent` on Unity's render thread; optionally blit left eye to the desktop mirror window.
     - Skip the redundant flat-screen scene render.
4. **Pacing & Game Speed:**
   - Force Unity `QualitySettings.vSyncCount = 0` and `Application.targetFrameRate = -1` (and disable `FrameLocker.targetFPS` if active) once VR starts so the headset runtime paces the game (`VR_ESSENTIALS.md` §4).
   - Monitor game speed ratio (`gameDelta / realDelta`) and frame timings in the log (just like OriWotWVR's `SPEED` / `PERF` / `XRSTAT` periodic lines) to ensure 90 Hz / 72 Hz / 120 Hz gameplay runs at exact 1.0x speed.
5. **In-Headset VR Menu (Dear ImGui):**
   - Opened with **L3 + R3 (0.5 s)** or **`Insert`**, pauses gameplay and blocks game input while open.
   - Plain-language tabs & controls for JJ:
     - **Stage:** Stage distance, Stage size, Depth (3D strength), Pop-out, Screen shake (Off/On), Recenter.
     - **Picture:** Resolution scale, Sharpen (CAS), Depth of field (Off/On), Motion blur (Off/On), Film grain (0–100%), Vignette (Off/On), Lens distortion (Off/On), Picture mode (Auto / Steady / Floating Panel), Surround (Black / Green / Transparent).
     - **Menu & Tests:** Menu size/distance/height, Reset to defaults, plus a **TESTS** drawer (same-camera L=R check, eye dumps, freeze-camera A/B, effect toggles, live stats).

---

## 4. Phased Implementation Roadmap

### Milestone 0 — Diagnostic Probe & Stock Baseline (`PORT-02` / `PORT-04` / `PORT-05`)
Build a minimal read-only `winhttp.dll` + `ReplacedVRNative.dll` probe (no rendering changes yet) with `command.txt` live switches to confirm every assumption in **one single launch** (TEST PLAN P0 below):
- Confirm graphics API (D3D11 vs D3D12) and threading mode on the full build.
- Log all `Camera` instances (names, masks, FOV, near/far, target textures, `CameraRenderingPath`), active `ScsRenderPipeline` calls per frame, `SceneFrameManager` layout, `PlayerCharacterBounds` / `DofAutofocusTarget` values in real time, and `UIRenderPipeline` camera/canvas behavior across Main Menu, Gameplay, Combat, Pause Menu, and Cutscenes.
- Test our **re-entrancy & same-camera control**: invoke `ScsRenderPipeline` twice in one frame with an identical camera into two off-screen `RenderTexture`s (with 1 vs 2 `SceneFrameManager`s) and measure pixel difference (`EYECHECK`) + GPU time!

### Milestone 1 — Fake-Headset (`xrsim`) Native Stereo & OpenXR Pipeline (`PORT-07` / `PORT-08`)
- Wire up the OpenXR D3D11 shared-ring host (ported cleanly from our `OriVR` steady-picture projection pass + `OriWotWVR` ring architecture, supporting both VDXR and SteamVR, plus `runtime_json` override for `xrsim`).
- Implement camera-local off-axis diorama projection using the live focus distance.
- Verify on `xrsim` (fake headset):
  - Same-camera L=R pixel diff ≈ 0 (proving zero cross-eye TAA/volumetric/shadow leaks).
  - Stereo L vs R depth parallax across foreground, player plane, and background.
  - UI/HUD & subtitles legible and aligned on the stage.
  - Frame pacing & 1.0x game speed at 90 Hz.

### Milestone 2 — Post-Processing, Volumetric Fog, Shadows & Camera Polish (`PORT-09`)
- Verify and fix every per-eye render-pass hazard (`VR_ESSENTIALS.md` §2–§3):
  - Disable/gate DoF, Motion Blur, Lens Distortion, Vignette, Film Grain cleanly via `PostProcessingParams` / `PresentToCameraRTParams` (with live sliders).
  - Check **Volumetric fog (`VolumetricStage`)** and **Cascaded Shadows (`ShadowMappingParams`)** and **Global Illumination (`GlobalIlluminationStage`)** with off-axis & tilted head poses (same-camera + shifted-lens tests).
  - Check **Pixelization (`PixelizationParams`)** clarity at VR resolution.
  - Disable camera shake via `GameplaySettings.CameraShake` / `CinemachineNoiseGlobalExtension`.
  - Handle cinematic camera cuts, letterbox bars (`PresentToCameraRTPass`), and pause/loading transitions cleanly (no black blinks).

### Milestone 3 — In-Headset VR Menu, Controls & First Headset Test (`PORT-10` / `PORT-11`)
- Add the Dear ImGui VR menu (L3+R3 / `Insert`), pause + Rewired input blocking, CAS sharpening, surround modes, and persistent `ReplacedVR.ini`.
- Run first full Quest 3 + Virtual Desktop headset test with JJ (bundled multi-test launch plan with live switches and A/B sequences).

### Milestone 4 — Performance, SteamVR Compatibility & Packaging (`PORT-12` / `PORT-13`)
- Measure GPU/CPU per-eye render cost on JJ's RTX 4070 Ti + Ryzen 9 9950X3D; tune default stage resolution scale & optional sharpening (and V-Cache CCD affinity if CPU-bound).
- Test SteamVR OpenXR path (`STAGE` space, launcher/auto-detection).
- Build clean `Install ReplacedVR.bat` / uninstall + release zip following `PACKAGING_GUIDE.md` (zero modified game files, `winhttp_chain.dll` chaining, MIT + third-party notices).

---

## 5. TEST PLAN P0 (First Single-Launch Probe — Ready After Milestone 0 Build)

All probes run as live switches via `ReplacedVR\command.txt` in **one game launch** (JJ drives menus -> gameplay):

| # | Command / Switch | What it proves | How to judge | Follow-up in same launch |
|---|---|---|---|---|
| 0 | Auto-log at startup | Graphics API (D3D11/D3D12), IL2CPP hook map (all target classes/methods/fields found), `ScsRenderPipeline.Render` call rate & camera list | Log `HOOKMAP` 100% found, D3D11 confirmed, cameras listed | If any method signature differs -> `dump_types` lists exact overloads |
| 1 | `probe` (in gameplay) | Exact camera transform/FOV/near/far, `PlayerCharacterBounds` / `DofAutofocusTarget` world distance, active post-processing params, UI cameras & aspect crop mode | Log `CAM`, `FOCUS dist=`, `POST`, `UI` lines | If `PlayerCharacterBounds` is zero -> test `DofAutofocusTarget` & `CinemachineBrainWrapper` target |
| 2 | `eyecheck 1` (1 shared `SceneFrameManager`) | Baseline: whether rendering twice in one tick works without crashing and how much TAA/fog bleeds with one frame manager | Two PNGs saved + pixel diff score; no crash | Pass -> run #3; crash -> note exact pass in call stack |
| 3 | `eyecheck 2` (2 per-eye `SceneFrameManager`s) | Proves per-eye `SceneFrameManager` isolates TAA/volumetric/post history cleanly | L-R pixel diff drops near 0; GPU time logged | If diff > 0 -> run `post_off` (#4) to isolate culprit pass |
| 4 | `post_off` (DoF/MB/Grain/Vignette/LensDist off) + `eyecheck 2` | Confirms post-process switches work live and isolates any remaining per-eye variance | Visual check of saved PNGs + diff score | If still differing -> flag volumetric/GI/shadow pass for M2 |
| 5 | `stereo 0.064` | First offline stereo pair (left/right PNGs) using camera-local off-axis projection at live focus distance | Left vs right PNGs show clean horizontal parallax on 3D geometry, player flush on stage, UI aligned | Done -> close game, review captures & build Milestone 1 |

### P0 RUN 1 RESULTS (2026-12-18, LIVE flat, JJ drove)
- **Graphics API `[LIVE]`:** Confirmed **Direct3D 11.0 [level 11.1]** (`d3d11Calls=2`, `d3d12Calls=0`) on full build (`G:\Games\Trial\REPLACED`).
- **Hooks & Metadata `[LIVE]`:** 100% of `HOOKMAP` found (`ScsRenderPipeline.Render(List)` fires ~150–160 render/s in gameplay; `Render(Array)` = 0 calls).
- **Cameras & Scale `[LIVE]`:**
  - `CAM[0] 'Main Camera'`: perspective `fov=26.65°`, `aspect=1.778`, `near=0.1`, `far=5000.0`, `px=2560x1440`, angled 3D forward vector `(0.25, -0.04, 0.97)` -> confirms camera-local stereo math is required.
  - `PlayerCharacterBounds` & `dofTarget=Player` both LIVE and valid: `playerDist = 129.40` game units (stage width in game units ≈ 109 units -> eye offset must scale by `stageWorldWidth / stageMetres`).
  - `CAM[1] 'ClearUICamera'` & `CAM[2] 'VHSRenderCamera'`: orthographic UI cameras at `2560x1080` (`aspect=2.370`, 21:9 cinematic aspect).
- **Why `eyecheck 1` was black `[STATIC + LIVE]`:** Disassembly of `ScsRenderPipeline.Render(List)` (`RVA 0x23A65B0`) proved `ScsRenderPipeline` renders scene + UI into `_frameResultTextures.texColor` (`RenderTextureResource`) and only blits to `BuiltinRenderTextureType.CameraTarget` in `PresentToCameraRTPass.Encode`, then immediately frees `texColor` in `FrameResultTextures.End()`. Setting `Main Camera.targetTexture` was ignored. **Fix:** hook `PresentToCameraRTPass.Encode` and record `CommandBuffer.Blit(texColor.rtid, eyeRT[eye])` onto `ctx` before `FrameResultTextures.End()`.
- **Why `eyecheck 2` crashed `[SOURCE + LIVE]`:** `EnsureAltFrameManager` constructed `SceneFrameManager(2)` cleanly (`ok=1`), then our probe passed `&fm` (pointer to stack variable) to `il2cpp_field_set_value` on a reference field instead of `fm` directly. **Fix:** `SetRefField` writes the `Il2CppObject*` directly at the field offset.
- **Live log reading:** `fopen_s` locked `ReplacedVR.log` exclusively. **Fix:** `_fsopen(..., _SH_DENYWR)` so logs are readable live while the game runs.

## 6. TEST PLAN P0b (Stage 0b — One Launch, Live-Readable Log)

| # | Command / Switch | What it proves | How to judge | Follow-up in same launch |
|---|---|---|---|---|
| 0 | Startup + `probe` | `PresentToCameraRTPass.Encode` hook fires; logs exact `texColor` resolution (21:9 vs 16:9) & `_resourceKind` | Live `PRESENT first call:` and `PROBE texColor=` lines | Auto-sizes `eyeRT` to `texColor` |
| 1 | `eyecheck 1` | Real pixels captured from `texColor` (non-black!), baseline L-vs-R diff with 1 shared `SceneFrameManager` | `meanL > 10`, inspect `eyecheck1_left.bmp` & `diff8x.bmp` | Pass -> run #2; if black -> check `Blit(RTID)` vs `Blit(Tex)` log line |
| 2 | `eyecheck 2` | Second `SceneFrameManager` works with zero crash & eliminates cross-eye TAA/fog bleed | `diffPx` & `meanAbs` drop near 0; compare `eyecheck2_diff8x.bmp` | If diff remains -> run #3 (`post_off`) |
| 3 | `post_off` + `eyecheck 2` | Disabling DoF/MotionBlur works live and shows clean sharp pixels | Visual compare vs #2 | Pass -> run #4 (`stereo`) |
| 4 | `stereo 0.064` & `stereo 0.120` | Real same-tick native 3D stereo with player flush on stage and foreground/background parallax | Inspect `stereo2_*_anaglyph.bmp` & L/R BMPs: player aligned, bg/fg shifted | If 2-FM stereo has any artifact -> run `stereo1 0.064` to compare 1-FM vs 2-FM |
| 5 | `shake 0` + `post_on` | Confirms shake hook & clean restore | Log confirmation | Done -> build Stage 1 OpenXR stereo! |

### P0b RESULTS (2026-12-18, LIVE flat, JJ drove) — **ALL GATES PASSED**
- **Live-readable log `[LIVE]`:** `_fsopen(..., _SH_DENYWR)` worked cleanly; full live monitoring while game ran.
- **Real eye capture from `_frameResultTextures.texColor` `[LIVE]`:**
  - `PresentToCameraRTPass.Encode` hook fired cleanly on every frame (`kind=3`, `srcTex != null`).
  - `texColor` is **`2560x1080`** in gameplay (true 21:9 cinematic aspect, zero letterbox bars!) and `2560x1440` on startup splash.
  - `CommandBuffer.Blit(Texture, RenderTargetIdentifier)` + `CommandBuffer.IssuePluginEvent` captured crisp, full-colour D3D11 textures on the GPU (`fmt=27` = `R8G8B8A8_TYPELESS`).
- **Same-tick two-eye render cost `[LIVE]`:** **2.97–4.05 ms CPU** for BOTH eyes at `2560x1080`! Zero crashes across 1-FM (`eyecheck 1`), 2-FM (`eyecheck 2`), `post_off`, and `stereo` (`0.064`, `0.120`).
- **Second `SceneFrameManager` (`eyecheck 2`) `[LIVE]`:** Constructed cleanly (`frameCount=2`), swapped via `SetRefField` with zero crash. Visual inspection of `eyecheck2_diff8x.bmp`: **all 3D geometry is 100% identical (solid black diff)**; only stochastic fog/TAA noise differs slightly (`meanAbs=3.7`, `meanL=54.8`, `meanR=54.8`).
- **`post_off` (`EncodeDepthOfFieldOrMotionBlur` skip) `[LIVE]`:** Confirmed visually — foreground console displays and background walls became razor-sharp with DoF off.
- **First real same-tick 3D stereo pair (`stereo 0.064`, `stereo 0.120`) `[LIVE]`:**
  - Visual inspection of `stereo2_0.06_anaglyph.bmp` and L/R BMPs: **gorgeous 3D depth** — player locked dead-flush on the stage plane (zero separation at `playerDist=119.0`), foreground control consoles & sparks pop out cleanly, crane & rear walls recede deeply!
  - **Two surgical visual bugs caught immediately by visual inspection (both fixed in Stage 1):**
    1. **Volumetric fog stayed mono (`meanL=45.9` vs `meanR=49.4`, red/green fog cloud split in anaglyph):** Live dump of `SadCatStudios.Rendering.VBufferParams` (`+0x10 projectionViewMatrix`, `+0x50 viewPositionWs`, `+0x7c nearPlaneLeftTopWs`, `+0x88 nearPlaneRightSpanWs`, `+0x94 nearPlaneDownSpanWs`) proved `VBufferParams..ctor(Camera, Vector3Int, Single, Single)` builds a centred frustum from `cam.transform.position` and ignores `cam.worldToCameraMatrix` / `cam.projectionMatrix` (`VR_ESSENTIALS.md` §3 / `essentials/lens.md` line 40). **Stage 1 fix:** hook `VBufferParams..ctor` (or `VolumetricStage.SetupCBuffer`) and recompute those 5 fields from the active eye's world position & off-axis projection.
    2. **Vertical framing zoomed out in `stereo` vs flat:** `Main Camera` reports `aspect=1.778` (`2560x1440`) while `texColor` crops vertically to `2560x1080` (`2.370`). **Stage 1 fix:** scale `halfH` by `(texColorH / camPixelH)` (`1080 / 1440 = 0.75`) when `texColor` aspect > camera aspect so stereo framing matches the flat 21:9 picture exactly.
- **Next:** Build **Stage 1** (OpenXR D3D11 shared-ring host, steady Virtual Desktop in-eye projection layer + floating panel mode, `VBufferParams` volumetric fog stereo fix, 21:9 framing fix, `xrsim` fake-headset switch, frame pacing + game-speed telemetry) and verify on `xrsim` before the first Quest 3 headset test!

## 7. TEST PLAN H1 (First Real VR Launch — Quest 3 via Virtual Desktop, One Launch)

Built in `ReplacedVR 0.1.0`:
- Full OpenXR D3D11 shared 4-slot ring host (`xr_host.cpp`) with **Steady in-eye projection** (default on VD, `2284x2448` per eye) + **Floating Panel** fallback + **Surround** modes (Black / Green passthrough / Transparent) + **CAS sharpen** + **FOCUSED-state auto-recenter** + **no-blank-frame re-submit**.
- **Volumetric fog stereo fix** (`cam_pos_shift 1`, live A/B switch vs `cam_pos_shift 0`): shifts `Camera.transform.position` per eye so `VBufferParams.nearPlaneLeftTopWs` and `VBufferParams.projectionViewMatrix` come from the exact same eye viewpoint.
- **21:9 vertical framing fix** (`cropfix 1`, live A/B switch vs `cropfix 0`).
- **Per-eye `SceneFrameManager`** (`altfm 1`, live A/B switch vs `altfm 0`).
- **In-headset Dear ImGui VR menu** (hold **L3 + R3** for 0.5 s or press **`Insert`**): pauses gameplay, blocks game XInput while open, live Stage / Picture / Menu / Tests controls.

| # | Test / Switch | What it proves | How to judge | Pre-built follow-up in SAME launch |
|---|---|---|---|---|
| 0 | Auto-start VR on Quest 3 / VD | OpenXR attaches, enters `FOCUSED` (5), auto-recenters stage straight ahead at eye height, Steady projection layer active | Log `XR runtime: VirtualDesktopXR`, `XR LAYER mode=Steady`, `RECENTER`, `PERF pairs=90/s gameSpeed=1.00x`; JJ sees solid 21:9 3D stage | If stage sits too high/low -> `recenter`; if flat -> check `XR` error line in live log |
| 1 | Lean left/right/forward & turn head in gameplay | Steady VD projection (zero quad shearing) + 6DOF diorama parallax + live player focus tracking | Stage stays rock-solid like a real window; player flush on stage, foreground pops out, background recedes | If shearing -> check `layer 1`; if depth too strong/weak -> `depth 1.0` / `depth 1.5` or VR menu |
| 2 | `stereo 0.064` + `xrshot` (with `cam_pos_shift 1` vs `cam_pos_shift 0`) | Proves `transform.position` shift fixes volumetric fire-fog stereo split & brightness match (`meanL == meanR`) AND `cropfix 1` matches 21:9 framing | Compare `stereo_p1_0.064` (`meanL` vs `meanR` & anaglyph fog alignment) vs `stereo_p0_0.064` | If fog still shifts -> log confirms need for `VBufferParams.MakeProjectionMatrix` off-axis hook |
| 3 | `eyecheck 2` vs `eyecheck 1` | Confirms per-eye `SceneFrameManager` clean in live VR | `eyecheck2` diff clean on all 3D geometry | If any per-eye flicker -> test `altfm 0` live |
| 4 | Hold **L3 + R3** (0.5 s) or **`Insert`** | In-headset VR menu opens crisp in front of stage, pauses game, blocks gamepad from moving character, adjusts Stage/Picture/Surround live, saves `ReplacedVR.ini` | Menu readable & responsive; closing resumes gameplay cleanly | If menu not blocking Rewired pad -> note for Stage 3b `InputManager.EnableGeneralInput` hook |
| 5 | `layer 0` -> `layer 1`, `surround 1` -> `surround 0` | Confirms Floating Panel A/B & Chroma-Key Green VD passthrough | Green surround triggers VD passthrough cleanly; `layer 1` stays steady | Done -> review captures & polish for Stage 4! |

### H1 RUN 1 RESULTS (2026-12-18, HEADSET Quest 3 / VDXR, JJ drove)
- **OpenXR & Pacing `[HEADSET]`:** Connected cleanly to `VirtualDesktopXR 1.1.0` on `Meta Quest 3` (`2284x2448` Steady projection layer), reached `FOCUSED` (5), auto-recentered cleanly, ran at **90.0 pairs/s**, `eyeCpu=0.57 ms`, `gameSpeed=1.00x`, `rep=0`!
- **Three bugs found and fixed immediately in build `0.1.1`:**
  1. **Crash when intro switched to main menu (`2560x1440` -> `2560x1080`) `[STATIC + LIVE]`:** Disassembly at `ReplacedVRNative+0x5701` proved `il2cpp_gchandle_free` took a 64-bit `Il2CppGCHandle` (`uintptr_t`) in Unity 6, whereas our header declared `uint32_t` — truncating the handle crashed on the first RT resize. **Fixed** (`uintptr_t`).
  2. **Upside-down desktop mirror `[SOURCE + LIVE]`:** Calling our `CommandBuffer.Blit` before `orig_PresentEncode` on eye 0 altered Unity's active RT Y-flip state. **Fixed** by calling `orig_PresentEncode` FIRST on eye 0, plus ignoring orthographic cameras in `PickSceneCamera` and preserving projection signs.
  3. **Black headset screen during intro logos `[LIVE]`:** During the 10 s boot logos (`2560x1440`), `Main Camera`'s `texColor` is blank black (logos draw on a Screen Space Overlay canvas); the crash hit the exact second the 21:9 main menu (`2560x1080`) started. Added explicit error logging on `OpenSharedResource`, `CreateRenderTargetView`, and `xrEndFrame`, plus valid-pose quaternion guards.

### H1 RUN 2 RESULTS (2026-12-19, HEADSET Quest 3 / VDXR, JJ drove)
- **Stability & Main Menu UI `[HEADSET + LIVE]`:** Zero crashes! `2560x1440` -> `2560x1080` transition worked smoothly; Main Menu UI appeared and fused cleanly in stereo at **90.0 pairs/s**, `eyeCpu=1.39–1.64 ms`, `gameSpeed=1.00x`, `rep=6`.
- **Three visual bugs diagnosed from `ReplacedVR.log` and fixed in build `0.1.2`:**
  1. **Cutscene black screen, stretched flashes & low fps `[HEADSET + LIVE]`:** During the intro cutscene, REPLACED submits an auxiliary **`1024x1024` offscreen render-to-texture camera** (`cam.targetTexture != null`) through `ScsRenderPipeline.Render` every frame alongside the `2560x1080` Main Camera, thrashing `eyeRT` & the 4-slot shared ring between `1024x1024` and `2560x1080` 120x/sec. **Fixed in `0.1.2`:** `Hook_ScsRenderList` skips any call whose cameras all target offscreen textures (`targetTexture != null`), and `Hook_PresentEncode` rejects offscreen / size-mismatched passes.
  2. **Main Menu background unfusable, wide eye separation & opposite-direction head parallax `[HEADSET + LIVE]`:** On menus & playerless cutscenes, `ScsRenderPipeline.get_PlayerCharacterBounds()` returns an empty box (`extents=(0,0,0)`) at world origin while the camera sits 280–1451 units away (`focus=280.2` on Main Menu, `1451.8` in cutscene), blowing out stereo convergence by ~14x. **Fixed in `0.1.2`:** `UpdateFocusDistance` now requires non-empty `PlayerCharacterBounds` (`extSum > 0.05`, `1 < dist < 350`), falls back to live `DofAutofocusTarget`, and when neither is active renders cleanly flat on the stage (zero split, zero reverse parallax). Added live `focus <dist>` override for testing 3D depth on menus/cutscenes.
  3. **Boot logos & 2D cutscene captions invisible in headset `[HEADSET + LIVE]`:** `ScreenSpaceOverlay` `UnityEngine.Canvas` elements draw straight to the swapchain backbuffer after `ScsRenderPipeline.Render`, bypassing `texColor`. **Fixed in `0.1.2`:** `RedirectOverlayCanvases` (`fix_overlay 1` default, live toggleable + `dump_canvases`) redirects root `ScreenSpaceOverlay` canvases to `ClearUICamera` (or `Main Camera` on boot splash) with layer-mask & clip-plane guards so they render into `texColor`.

## 8. TEST PLAN H1b (Quest 3 / Virtual Desktop — Build `0.1.2`, One Launch)

All checks run in **one launch** while I monitor `ReplacedVR.log` live and drive switches via `ReplacedVR\command.txt`:

| # | Scene / Switch | What it proves | How to judge | Pre-built follow-up in SAME launch |
|---|---|---|---|---|
| 0 | Boot logos (`fix_overlay 1`, auto-logged `SCENE` + `CANVAS`) | Whether boot/title logos now appear in headset via `ScreenSpaceOverlay` -> camera redirect | JJ sees logos on stage; log shows `OVERLAY->CAM` | If still blank -> log shows exact canvas/UI type (`UIDocument`/custom pass) for next fix |
| 1 | Main Menu (`focus=none` or `focus=dof`) | Background sits comfortably fused behind menu with zero split & zero opposite-direction head parallax | JJ confirms comfortable menu + steady 90 fps in log | Test `focus 20` / `focus 30` live if `focus=none` to see if JJ wants subtle 3D menu depth |
| 2 | Intro Cutscene (`OFFSCREEN skip` + `fix_overlay 1`) | Zero `1024x1024` ring thrash, solid 90 fps, no black flashes or stretching, 2D captions visible | Log shows `OFFSCREEN skip:` (zero repeated `EYERT allocated`); JJ sees smooth 21:9 cutscene + 2D text | If captions still hidden -> run `dump_canvases` + `xrshot` live to see how captions draw |
| 3 | Gameplay — live `stereo 0.064` + `xrshot` with `cam_pos_shift 1` vs `0` | Real 3D diorama stereo with player flush on stage, volumetric fire-fog stereo match (`meanL == meanR`), exact 21:9 framing | JJ confirms comfortable 3D depth & parallax; inspect `stereo_p1_0.064` vs `stereo_p0_0.064` | Tune `depth` / `popout` live or via VR menu if desired |
| 4 | VR Menu (`L3+R3` 0.5 s / `Insert`) + `surround 1` -> `0` | In-headset menu opens crisp, pauses game, blocks pad input, Chroma-Key Green VD passthrough works | JJ confirms menu control & clean resume | If Rewired still reads pad while menu open -> note for `InputManager.EnableGeneralInput` hook |

### H1b RUN 3 RESULTS (2026-12-19, HEADSET Quest 3 / VDXR, JJ drove) — **WORKING & LOOKING GREAT**
- **Boot logos, Main Menu, Cutscene & Gameplay `[HEADSET + LIVE]`:**
  - `OVERLAY->CAM 'Canvas' -> 'Main Camera'` & `ClearUICamera` redirected all `ScreenSpaceOverlay` canvases cleanly.
  - Main Menu stayed cleanly flat (`focus=none(0.0)`) at **89–90 fps**.
  - Cutscene offscreen camera cleanly skipped (`OFFSCREEN skip: 0-1-1CS01-1Vcam1(1024x1024)`), zero ring thrashing!
  - Gameplay locked onto `focus=dof(15.3)` -> `focus=player(47.5..140.7)` cleanly at **90.0 pairs/s**, `eyeCpu=3.4–3.9 ms`, `gameSpeed=1.00x`.
  - VR Menu opened/closed 5x cleanly (`gameSpeed=0.00x` paused while open, `1.00x` resumed on close).
  - JJ verdict: *"This is working and it looks really good."*
- **Two polish items requested by JJ (implemented in build `0.1.3`):**
  1. **Custom REPLACED VR Panel matching ACBF / Arkham Knight layout (`src/vr_panel_kit.hpp` + `src/replaced_panel_look.hpp` + `src/vr_menu.cpp`):** Upgraded to `1440×1080` shared kit layout (header + 3 status chips, left numbered section rail + custom R.E.A.C.H. VHS tape-reel watermark + quiet `04 TESTS`, right content card with ONESTEP sliders / toggles / choice tiles / action buttons, footer glyphs), themed to REPLACED's 1980s Phoenix-City wet-slate / sodium-amber / phosphor-cyan aesthetic, with sRGB-correct `R8G8B8A8_TYPELESS` -> `UNORM_SRGB` menu texture and opaque rendering over Green passthrough. Verified all 4 tabs offline via D3D11 preview renderer.
  2. **Green passthrough edge halo around the outside of the window (`src/xr_host.cpp`):** Added live `Stage edge` selector (`Clean` / `Cinema Frame` / `Soft Vignette`, plus `border 0/1/2` command) and opaque menu quad rendering in Green passthrough mode, plus Virtual Desktop `Similarity` / `Smoothness` note inside `PICTURE`.

## 9. TEST PLAN H2 (Panel Polish & Passthrough Edge — Build `0.1.3`, One Launch)

| # | Check / Switch | What it proves | How to judge | Follow-up in SAME launch |
|---|---|---|---|---|
| 0 | Open VR panel (`L3+R3` 0.5 s or `Insert` / `F10`) | New `1440×1080` Phoenix-City REPLACED VR panel renders crisp with rich true sRGB colors, zero gamma washout, zero green border around panel | Visual check in Quest 3 across all 4 tabs (`LB`/`RB`), ONESTEP sliders & focus-on-row-0 | Tune `Panel size` / `Panel distance` live in `MENU` tab if desired |
| 1 | `PICTURE` -> `Surround: Green` + toggle `Stage edge` (`Clean` / `Cinema Frame` / `Soft Vignette`) | Compare stage edge options against Virtual Desktop chroma-key green line; pair with VD `Similarity` / `Smoothness` tweak | JJ picks preferred edge look & confirms whether green rim is gone | Live `border 0/1/2` or `xrshot` capture if any edge artifact remains |

## 10. Release 1.0.1 — Level-Transition VR Freeze & 1:1 Frame Pacing Fix (2026-12-20)
- **User report (`replacedvr/logs/ReplacedVR.log`, build 1.0.0):** After ~17.5 min of Level 1 gameplay at 90 fps, VR froze on the "loading.." screen during the Level 1 -> Level 2 transition (`16:19:18`) while desktop continued playing the cutscene normally.
- **Root cause `[LIVE log + SOURCE + STATIC]`:**
  1. **Destroyed eye `RenderTexture`s across level unload:** In `ReplacedVR.log` lines 427–482, XR-submitted `pairs` froze permanently at `96693` right at `16:19:18` (between `16:19:17.779` Level 1 end and `16:19:18.760` Level 2 cutscene start) while `rep` climbed by 450/5s and `Hook_ScsRenderList` kept mirroring eye 0 to desktop at 90+ pairs/s. `EnsureCopyResources` created `g_eyeRT[0..1]` without `HideFlags.HideAndDontSave` (`61`) and never checked `IsUnityObjAlive(g_eyeRT[i])`. When Unity ran `Resources.UnloadUnusedAssets()` on level transition, it destroyed both native `RenderTexture` objects (`m_CachedPtr = nullptr`, invisible to raw IL2CPP GCHandles); `GetNativeTexPtr` then returned `nullptr` every frame and silently skipped all XR submits. (Confirmed `OriWotWVRNative.dll` calls `set_hideFlags`.)
  2. **Stale frame-ready event pacing spike:** Log also showed 130–161 game pairs/s bursts on a 90 Hz headset because `XrHost::BeginGameFrame` took its fast path without clearing the auto-reset `frameReadyEvent`, letting the next game frame wake immediately and render a duplicate pair.
- **Fixes in `1.0.1` (`[SOURCE]`, built & packaged, awaiting headset/level-transition verification):**
  - `src/main.cpp`: Resolve `UnityEngine.Object.set_hideFlags` and `Object.Destroy`; mark `g_eyeRT[0..1]` with `HideFlags.HideAndDontSave` (`61`); release/destroy old RTs cleanly on resize; check `IsUnityObjAlive` + `IsCreated` + `GetNativeTexPtr` in `EnsureCopyResources` with automatic recreation and diagnostic logging if a hand-off ever skips.
  - `src/xr_host.cpp`: Replace `frameReadyEvent` with `std::condition_variable` (`frameReadyCv`) guarded by `poseMtx` for race-free 1:1 pacing.
