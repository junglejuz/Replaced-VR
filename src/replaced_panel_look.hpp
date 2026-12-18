#pragma once
// REPLACED VR panel look — "Phoenix-City 1980 // R.E.A.C.H." (built on the shared vr_panel_kit.hpp).
// Inspired by REPLACED's alternate-1980s retro-futuristic cyberpunk cinematography: rain-soaked wet-slate
// industrial blocks, burning sodium-amber streetlamps & CRT phosphor orange, cold cyan holographic glow,
// wet-asphalt reflection bands, subtle VHS scanlines, and an optical magnetic-tape reel reticle watermark.
// 100% original procedural ImDrawList artwork, zero game assets.
#include "vr_panel_kit.hpp"

namespace replaced::panel_look {
using namespace vrpanel;

inline void replaced_backdrop(ImDrawList* dl, ImVec2 p, ImVec2 s, double t) {
    const float floorY = p.y + s.y * 0.82f;

    // 1. Atmospheric dual-tone cinematic haze (1-alpha concentric rings — zero banding)
    // Cold phosphor-cyan terminal glow behind the title (top-left)
    const ImVec2 cyanCenter(p.x + s.x * 0.20f, p.y + s.y * 0.16f);
    for (int k = 0; k < 34; ++k) {
        dl->AddCircleFilled(cyanCenter, s.x * 0.42f * (1.0f - k / 38.0f), col(kCyan, 1), 80);
    }
    // Warm sodium-amber industrial furnace / neon streetlamp haze along the lower-right horizon
    const ImVec2 amberCenter(p.x + s.x * 0.78f, floorY - 30.0f);
    for (int k = 0; k < 42; ++k) {
        dl->AddCircleFilled(amberCenter, s.x * 0.56f * (1.0f - k / 46.0f), col(kGold, 1), 96);
    }

    // 2. Retro-industrial Phoenix-City skyline silhouette (factories, brutalist blocks, smokestacks, cranes)
    float x = p.x - 12.0f;
    for (int i = 0; x < p.x + s.x + 20.0f; ++i) {
        const float r0 = hash01(i * 19 + 5);
        const float r1 = hash01(i * 19 + 7);
        const float r2 = hash01(i * 19 + 11);
        const float w = 42.0f + 86.0f * r0;
        const float h = 55.0f + 225.0f * r1 * (0.45f + 0.55f * std::sin(i * 0.72f + 0.5f) * std::sin(i * 0.72f + 0.5f));
        const float topY = floorY - h;

        // Main dark industrial block
        dl->AddRectFilled(ImVec2(x, topY), ImVec2(x + w, floorY + 2.0f), rgba(8, 11, 14, 245));
        // Subtle cyan/amber rim highlight on roofline
        dl->AddLine(ImVec2(x, topY), ImVec2(x + w, topY), (i % 3 == 0) ? col(kGold, 36) : col(kCyan, 24), 1.0f);

        // Stepped industrial penthouse, twin smokestacks, or gantry tower
        if (r2 > 0.62f) {
            const float pw = w * 0.48f;
            dl->AddRectFilled(ImVec2(x + w * 0.16f, topY - 26.0f), ImVec2(x + w * 0.16f + pw, topY), rgba(8, 11, 14, 245));
            // Twin smokestacks / antenna mast with blinking red-orange beacon
            const float mx = x + w * 0.52f;
            dl->AddLine(ImVec2(mx, topY - 26.0f), ImVec2(mx, topY - 82.0f), rgba(14, 18, 22, 245), 2.5f);
            const int blink = int(70 + 95 * (0.5f + 0.5f * std::sin(float(t) * 2.1f + i * 1.7f)));
            dl->AddCircleFilled(ImVec2(mx, topY - 83.0f), 2.6f, rgba(255, 84, 38, blink), 10);
            dl->AddCircleFilled(ImVec2(mx, topY - 83.0f), 7.5f, rgba(255, 84, 38, blink / 5), 12);
        } else if (r2 < 0.25f) {
            // Slanted neon billboard / gantry frame
            dl->AddRect(ImVec2(x + 8.0f, topY - 22.0f), ImVec2(x + w - 8.0f, topY - 4.0f),
                        (i & 1) ? col(kGold, 48) : col(kCyan, 42), 0.0f, 0, 1.4f);
            dl->AddRectFilled(ImVec2(x + 11.0f, topY - 19.0f), ImVec2(x + w - 11.0f, topY - 7.0f),
                              (i & 1) ? col(kGold, 16) : col(kCyan, 14));
        }

        // Crisp 2.5D pixel-art lit windows (warm sodium amber + occasional cold CRT cyan)
        for (float wy = topY + 14.0f; wy < floorY - 10.0f; wy += 14.0f) {
            for (float wx = x + 8.0f; wx < x + w - 10.0f; wx += 11.0f) {
                const float wh = hash01(uint32_t(wx * 11 + wy * 17 + i * 31));
                if (wh > 0.87f) {
                    const bool isAmber = (wh > 0.91f);
                    const int alpha = int(42 + 65 * hash01(uint32_t(wx + wy * 3)));
                    dl->AddRectFilled(ImVec2(wx, wy), ImVec2(wx + 5.0f, wy + 4.0f),
                                      isAmber ? col(kGold, alpha) : col(kCyan, alpha * 3 / 4));
                }
            }
        }
        x += w + 3.0f;
    }

    // 3. Horizon mist & wet-asphalt pavement reflections below floorY
    dl->AddRectFilledMultiColor(ImVec2(p.x, floorY - 70.0f), ImVec2(p.x + s.x, floorY),
                                col(kBgLow, 0), col(kBgLow, 0), rgba(14, 19, 22, 165), rgba(14, 19, 22, 165));
    dl->AddRectFilledMultiColor(ImVec2(p.x, floorY), ImVec2(p.x + s.x, p.y + s.y),
                                rgba(10, 14, 17, 235), rgba(10, 14, 17, 235), rgba(6, 8, 10, 250), rgba(6, 8, 10, 250));
    dl->AddLine(ImVec2(p.x, floorY), ImVec2(p.x + s.x, floorY), col(kGold, 72), 1.2f);

    // Shimmering horizontal wet-street reflection streaks (amber & cyan)
    for (uint32_t i = 0; i < 64; ++i) {
        const float u = hash01(i * 9 + 1), v = hash01(i * 9 + 2), w = hash01(i * 9 + 3);
        const float y = floorY + 6.0f + v * v * (p.y + s.y - floorY - 14.0f);
        const float rw = 26.0f + 95.0f * w * (1.0f - v * 0.5f);
        const float rx = p.x + u * s.x + std::sin(float(t) * 0.8f + i) * 6.0f;
        const bool amber = (i % 3 != 0);
        const int a = int((14 + 26 * (1.0f - v)) * (0.7f + 0.3f * std::sin(float(t) * 1.4f + i * 2.1f)));
        dl->AddRectFilled(ImVec2(rx - rw * 0.5f, y), ImVec2(rx + rw * 0.5f, y + 2.0f), amber ? col(kGold, a) : col(kCyan, a));
    }

    // 4. Fine slanted night rain + slowly rising warm industrial embers
    for (uint32_t i = 0; i < 160; ++i) {
        const float u = hash01(i * 5 + 13), v = hash01(i * 5 + 14), w = hash01(i * 5 + 15);
        const float len = 14.0f + 26.0f * w;
        const float sp = 240.0f + 320.0f * w;
        const float y = p.y + float(std::fmod(double(v) * s.y + t * sp, double(s.y)));
        const float rx = p.x + float(std::fmod(double(u) * s.x + (y - p.y) * 0.14, double(s.x)));
        dl->AddLine(ImVec2(rx, y), ImVec2(rx + len * 0.14f, y + len), col(kHair, int(10 + 20 * w)), 1.0f);
    }
    for (uint32_t i = 0; i < 42; ++i) {
        const float u = hash01(i * 11 + 3), v = hash01(i * 11 + 4), w = hash01(i * 11 + 5);
        const float span = s.y * 0.55f;
        const float y = p.y + s.y - float(std::fmod(double(v) * span + t * (12.0 + 18.0 * w), double(span)));
        const float ex = p.x + u * s.x + std::sin(float(t) * 0.9f + i * 1.3f) * 14.0f;
        const float fade = (y - (p.y + s.y - span)) / span;
        dl->AddRectFilled(ImVec2(ex, y), ImVec2(ex + 2.2f + w * 1.4f, y + 2.2f + w * 1.4f),
                          col(kGold, int(24 + 95 * w * (fade > 0.0f ? fade : 0.0f))));
    }

    // 5. Ultra-subtle retro CRT scanlines (low alpha so typography stays razor-sharp in VR)
    for (float sy = p.y + 2.0f; sy < p.y + s.y; sy += 4.0f) {
        dl->AddLine(ImVec2(p.x, sy), ImVec2(p.x + s.x, sy), rgba(0, 0, 0, 18), 1.0f);
    }

    // 6. Industrial CRT / VHS outer frame registration brackets & telemetry micro-tabs
    const float m = 14.0f, c = 22.0f, l = 68.0f;
    const ImU32 ac = col(kGold, 225);
    const ImVec2 a(p.x + m, p.y + m), b(p.x + s.x - m, p.y + s.y - m);
    // Chamfered top-left & bottom-right amber brackets + crisp L-ticks on opposite corners
    dl->AddLine(ImVec2(a.x, a.y + c + l), ImVec2(a.x, a.y + c), ac, 2.2f);
    dl->AddLine(ImVec2(a.x, a.y + c), ImVec2(a.x + c, a.y), ac, 2.2f);
    dl->AddLine(ImVec2(a.x + c, a.y), ImVec2(a.x + c + l, a.y), ac, 2.2f);
    dl->AddLine(ImVec2(b.x, b.y - c - l), ImVec2(b.x, b.y - c), ac, 2.2f);
    dl->AddLine(ImVec2(b.x, b.y - c), ImVec2(b.x - c, b.y), ac, 2.2f);
    dl->AddLine(ImVec2(b.x - c, b.y), ImVec2(b.x - c - l, b.y), ac, 2.2f);
    // Cyan accent ticks on top-right & bottom-left
    dl->AddLine(ImVec2(b.x - l * 0.7f, a.y), ImVec2(b.x, a.y), col(kCyan, 150), 1.6f);
    dl->AddLine(ImVec2(b.x, a.y), ImVec2(b.x, a.y + l * 0.5f), col(kCyan, 150), 1.6f);
    dl->AddLine(ImVec2(a.x, b.y - l * 0.5f), ImVec2(a.x, b.y), col(kCyan, 150), 1.6f);
    dl->AddLine(ImVec2(a.x, b.y), ImVec2(a.x + l * 0.7f, b.y), col(kCyan, 150), 1.6f);

    // Angled industrial header tab above the right content card
    const float cx0 = p.x + kMargin + kNavW + kGap;
    const float cy0 = p.y + kHeadH + 6.0f;
    const ImVec2 tab[4] = {ImVec2(cx0, cy0), ImVec2(cx0, cy0 - 7.0f), ImVec2(cx0 + 184.0f, cy0 - 7.0f), ImVec2(cx0 + 194.0f, cy0)};
    dl->AddConvexPolyFilled(tab, 4, col(kGold, 220));
    const ImVec2 pip[4] = {ImVec2(cx0 + 202.0f, cy0), ImVec2(cx0 + 206.0f, cy0 - 7.0f), ImVec2(cx0 + 232.0f, cy0 - 7.0f), ImVec2(cx0 + 236.0f, cy0)};
    dl->AddConvexPolyFilled(pip, 4, col(kCyan, 175));
}

// Watermark in the open lower-left rail: 1980s VHS magnetic-tape reel & R.E.A.C.H. neural-core reticle.
inline void replaced_watermark(ImDrawList* dl, ImVec2 c, float r, int a) {
    // Outer calibrated ring + cyan inner data ring
    dl->AddCircle(c, r, col(kGold, a), 96, 1.8f);
    dl->AddCircle(c, r * 0.86f, col(kHair, a * 2 / 3), 96, 1.0f);
    dl->AddCircle(c, r * 0.44f, col(kCyan, a), 64, 1.4f);
    dl->AddCircle(c, r * 0.16f, col(kGold, a * 2), 32, 1.6f);

    // 48 precision degree ticks around the outer perimeter
    for (int i = 0; i < 48; ++i) {
        const float ang = i * (6.2831853f / 48.0f);
        const ImVec2 d(std::cos(ang), std::sin(ang));
        const float inner = (i % 6 == 0) ? 0.86f : 0.93f;
        dl->AddLine(ImVec2(c.x + d.x * r * inner, c.y + d.y * r * inner),
                    ImVec2(c.x + d.x * r, c.y + d.y * r),
                    (i % 12 == 0) ? col(kGold, a * 2) : col(kGold, a), (i % 12 == 0) ? 1.6f : 1.0f);
    }

    // 3 classic magnetic-tape / aperture cutouts at 120-degree intervals
    for (int k = 0; k < 3; ++k) {
        const float base = -1.5707963f + k * 2.0943951f;
        const float span = 0.42f;
        const float rIn = r * 0.48f, rOut = r * 0.78f;
        const ImVec2 quad[4] = {
            ImVec2(c.x + std::cos(base - span) * rIn,  c.y + std::sin(base - span) * rIn),
            ImVec2(c.x + std::cos(base - span * 0.75f) * rOut, c.y + std::sin(base - span * 0.75f) * rOut),
            ImVec2(c.x + std::cos(base + span * 0.75f) * rOut, c.y + std::sin(base + span * 0.75f) * rOut),
            ImVec2(c.x + std::cos(base + span) * rIn,  c.y + std::sin(base + span) * rIn)
        };
        dl->AddConvexPolyFilled(quad, 4, col(kGold, a / 3));
        dl->AddPolyline(quad, 4, col(kGold, a), ImDrawFlags_Closed, 1.2f);
    }

    // Crosshair optical registration marks
    dl->AddLine(ImVec2(c.x - r * 1.12f, c.y), ImVec2(c.x - r * 0.96f, c.y), col(kCyan, a * 2), 1.4f);
    dl->AddLine(ImVec2(c.x + r * 0.96f, c.y), ImVec2(c.x + r * 1.12f, c.y), col(kCyan, a * 2), 1.4f);
    dl->AddLine(ImVec2(c.x, c.y - r * 1.12f), ImVec2(c.x, c.y - r * 0.96f), col(kCyan, a * 2), 1.4f);
    dl->AddLine(ImVec2(c.x, c.y + r * 0.96f), ImVec2(c.x, c.y + r * 1.12f), col(kCyan, a * 2), 1.4f);
}

// Selection plate: glowing sodium-amber gradient, solid 5px amber left edge, chamfered top-right outline, cyan micro-pip.
inline void replaced_select(ImDrawList* dl, ImVec2 a, ImVec2 b, float k) {
    dl->AddRectFilledMultiColor(a, b,
                                col(kGold, int(112 * k)), col(kGoldDk, int(34 * k)),
                                col(kGoldDk, int(34 * k)), col(kGold, int(112 * k)));
    // Solid glowing left indicator bar
    dl->AddRectFilled(a, ImVec2(a.x + 5.0f, b.y), col(kGold, int(255 * k)));
    // Subtle cyan top-left telemetry pip
    dl->AddRectFilled(ImVec2(a.x + 5.0f, a.y), ImVec2(a.x + 12.0f, a.y + 3.0f), col(kCyan, int(220 * k)));
    // Chamfered top-right corner industrial frame
    const float ch = 12.0f;
    const ImVec2 outline[5] = {
        ImVec2(a.x, a.y), ImVec2(b.x - ch, a.y), ImVec2(b.x, a.y + ch), ImVec2(b.x, b.y), ImVec2(a.x, b.y)
    };
    dl->AddPolyline(outline, 5, col(kGold, int(215 * k)), ImDrawFlags_Closed, k > 0.7f ? 1.8f : 1.2f);
}

inline void style(ImGuiIO& io,
                  bool (*stepF)(const char*, float*, float, float, const char*),
                  bool (*stepI)(const char*, int*, int, int, const char*)) {
    Look& l = L();
    const int bgTop[3]{7, 10, 13};
    const int bgLow[3]{17, 22, 25};
    const int card[3]{9, 12, 16};
    const int text[3]{242, 238, 228};
    const int dim[3]{144, 158, 160};
    const int hair[3]{120, 174, 178};
    const int amber[3]{245, 146, 48};
    const int amberDk[3]{156, 74, 22};
    const int cyan[3]{56, 198, 206};
    for (int i = 0; i < 3; ++i) {
        l.bgTop[i]    = bgTop[i];
        l.bgLow[i]    = bgLow[i];
        l.card[i]     = card[i];
        l.text[i]     = text[i];
        l.dim[i]      = dim[i];
        l.hair[i]     = hair[i];
        l.accent[i]   = amber[i];
        l.accentDk[i] = amberDk[i];
        l.glow[i]     = cyan[i];
    }
    l.faceFile    = "C:\\Windows\\Fonts\\bahnschrift.ttf";
    l.displayFile = "C:\\Windows\\Fonts\\bahnschrift.ttf";
    l.titleTrack  = 8.0f;
    l.labelTrack  = 5.0f;
    l.navTrack    = 3.5f;
    l.corner      = 0.0f;      // custom chamfered industrial frame drawn in replaced_backdrop
    l.cardAlpha   = 216;
    l.backdrop    = &replaced_backdrop;
    l.watermark   = &replaced_watermark;
    l.select      = &replaced_select;
    l.stepF       = stepF;
    l.stepI       = stepI;
    l.closeHint   = "HOLD BOTH STICKS  CLOSE";
    l.navNumbers  = true;
    vrpanel::apply(io);
}

} // namespace replaced::panel_look
