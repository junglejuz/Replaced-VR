<p align="center"><img src="https://cdn.cloudflare.steamstatic.com/steam/apps/1663850/capsule_616x353.jpg" alt="REPLACED" width="616"></p>

# REPLACED VR

A PC VR mod that lets you play **REPLACED** as a floating 21:9 stereoscopic 3D diorama in front of you, with native same-frame stereo 3D, 6DOF head-lean parallax, and a custom in-headset VR menu. Free, not for sale.

![REPLACED in VR](images/vr-gameplay.jpg)

## What it does

- **Native same-frame stereo 3D.** Both eyes are rendered from the same game frame using per-eye temporal history buffers (no alternate-eye rendering, no depth reprojection). The game's 2.5D pixel-art world, foreground consoles, embers, and Phoenix-City backdrops sit in crisp stereoscopic depth.
- **6DOF diorama window.** Lean left, right, up, down, or closer to look around foreground objects as if looking through a floating 21:9 cinema window.
- **Behind-the-screen comfort by default.** Adjust **World scale** (`20%`–`300%`) from life-sized down to tabletop miniature while keeping the scene cleanly behind the window frame; raise **Pop-out** if you want the foreground and character to project out into your room.
- **Clean menus, logos, and cutscenes.** Boot logos, main menus, HUD, and 2D cutscene overlays render onto the VR stage; menus and unanchored shots stay comfortably flat with zero double-image.
- **VR-ready picture & comfort.** Depth of field, motion blur, and screen shake are off by default (toggleable live), paired with adjustable contrast-adaptive sharpening (CAS) and Virtual Desktop **Steady** projection mode to eliminate quad shearing on head turns.
- **Passthrough surround options.** Choose between a dark cinema room (**Black**), Virtual Desktop chroma-key passthrough (**Green**), or native headset alpha (**Transparent**, where supported).
- **Custom in-headset VR menu.** Hold both thumbsticks (**L3 + R3**) for half a second — or press **Insert** or **F10** — to pause the game and tune stage size, distance, world scale, sharpening, surround, and panel placement live. Settings are saved to `ReplacedVR\ReplacedVR.ini`.

![Left and right eye stereo pair](images/stereo-pair.jpg)
*Left and right eye views captured from the same moment of gameplay.*

![REPLACED VR in-headset panel](images/vr-panel.jpg)
*The in-headset REPLACED VR settings panel (L3 + R3 or Insert / F10).*

## What you need

- **REPLACED** on PC (Direct3D 11, x64).
- A **PC VR headset** and the software you use for PC VR games (for example Virtual Desktop, SteamVR, or the Meta Quest Link app). Tested on a **Meta Quest 3 through Virtual Desktop (VDXR)** on an **RTX 4070 Ti** at 90 fps.
- A **gamepad** (Xbox-style) or keyboard + mouse, played the same way as the flat game (no motion controls).

## Install

1. Download **ReplacedVR-1.0.0.zip** from the [latest release](../../releases/latest) and unpack it (right-click > Extract All, or 7-Zip).
2. Double-click **Install-ReplacedVR.bat**. If Windows SmartScreen asks, choose *More info* > *Run anyway*.
   The installer finds your game folder (or asks you to select it) and puts everything into place for you. No game files are modified.
3. Make sure your headset software is set as your PC's active OpenXR runtime (Virtual Desktop VDXR, SteamVR, or Meta Quest Link).
4. Start your headset software, then launch **REPLACED** normally. VR starts automatically.

If you already have another mod using `winhttp.dll` in the game folder, the installer renames it to `winhttp_chain.dll` and loads it alongside REPLACED VR.

To launch flat while your VR software is running, add `-novr` to the game's launch options.

## Controls (VR menu)

| Input | Action |
|---|---|
| Hold **L3 + R3** (0.5 s) or **Insert** / **F10** | Open / close VR menu (pauses game) |
| **LB / RB** (or **Q / E**, **Page Up / Page Down**) | Switch sections |
| **D-Pad / Left Stick** (or **Arrow keys**) | Navigate rows & adjust sliders |
| **A** (or **Enter**) | Select / toggle |
| **B** (or **Esc**) | Close menu and save settings |

## Uninstall

Run **Uninstall-ReplacedVR.bat** in the game folder (or *Uninstall REPLACED VR* in the Start menu). It removes all mod files and restores any chained `winhttp.dll`.

## Troubleshooting

| Problem | What to do |
|---|---|
| The game starts flat on the monitor | Start Virtual Desktop (VDXR) or SteamVR first and make sure it is set as your active OpenXR runtime, then launch the game again. Check `ReplacedVR\ReplacedVR.log` for details. |
| Stage sits too high, low, or off-centre | Open the VR menu (**L3 + R3**) and press **Re-centre the stage** (or use your headset's own recenter button). |
| Thin 1–2 px green edge line in Virtual Desktop passthrough | Virtual Desktop compresses video before chroma-keying on the headset. In Quest **Virtual Desktop > Streaming > VR Passthrough > Configure**, nudge **Similarity** and **Smoothness** slightly and keep VD's video sharpening low (or use HEVC / AV1 10-bit). |
| Background feels too deep or strains eyes | Raise **World scale** in **01 STAGE** (or lower **Stage width**). |

## Credits & Licence

MIT licensed — see [LICENSE](LICENSE) and [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).
Built with Dear ImGui, MinHook, and the Khronos OpenXR Loader.
