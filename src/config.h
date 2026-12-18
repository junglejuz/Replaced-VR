#pragma once
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

struct VrConfig {
    // Stage (JJ's tested defaults on Quest 3 + Virtual Desktop)
    float stageWidth    = 3.90f;   // metres (21:9 wide cinematic stage)
    float stageDistance = 2.60f;   // metres
    float worldScale    = 1.00f;   // 1.0 = natural; >1.0 makes world feel larger, <1.0 more miniature
    float popOut        = 0.00f;   // 0 = behind screen glass; >0 pulls scene forward out of frame
    bool  screenShake   = false;   // off by default in VR

    // Picture
    float resScale      = 1.00f;   // eye resolution scale (relative to headset pixel density across stage)
    float sharpen       = 0.35f;   // CAS sharpening strength (0..1)
    bool  depthOfField  = false;   // off by default in VR (also disables motion blur)
    int   pictureMode   = 0;       // 0 = Auto (Steady on VD, Floating Panel on SteamVR), 1 = Steady, 2 = Floating Panel
    int   surround      = 0;       // 0 = Black, 1 = Chroma-Key Green (VD passthrough), 2 = Transparent (alpha blend)

    // VR / Runtime
    bool  autoStart     = true;
    bool  desktopMirror = true;
    std::string runtimeJson;       // optional per-process XR_RUNTIME_JSON (e.g. for xrsim)

    // Menu
    float menuSize      = 1.00f;
    float menuDistance  = 1.60f;
    float menuHeight    = 0.00f;

    void ResetDefaults() {
        std::string keepRt = runtimeJson;
        *this = VrConfig{};
        runtimeJson = keepRt;
    }

    static float ReadFloat(const char* sec, const char* key, float def, const char* path) {
        char buf[64] = {};
        GetPrivateProfileStringA(sec, key, "", buf, sizeof(buf), path);
        return buf[0] ? (float)atof(buf) : def;
    }

    static int ReadInt(const char* sec, const char* key, int def, const char* path) {
        return (int)GetPrivateProfileIntA(sec, key, def, path);
    }

    void Load(const std::string& path) {
        if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
            Save(path);
            return;
        }
        const char* p = path.c_str();
        stageWidth    = ReadFloat("Stage", "Width", stageWidth, p);
        stageDistance = ReadFloat("Stage", "Distance", stageDistance, p);
        worldScale    = ReadFloat("Stage", "WorldScale", worldScale, p);
        popOut        = ReadFloat("Stage", "PopOut", popOut, p);
        screenShake   = ReadInt("Stage", "ScreenShake", screenShake ? 1 : 0, p) != 0;

        resScale      = ReadFloat("Picture", "ResolutionScale", resScale, p);
        sharpen       = ReadFloat("Picture", "Sharpen", sharpen, p);
        depthOfField  = ReadInt("Picture", "DepthOfField", depthOfField ? 1 : 0, p) != 0;
        pictureMode   = ReadInt("Picture", "PictureMode", pictureMode, p);
        surround      = ReadInt("Picture", "Surround", surround, p);

        autoStart     = ReadInt("VR", "AutoStart", autoStart ? 1 : 0, p) != 0;
        desktopMirror = ReadInt("VR", "DesktopMirror", desktopMirror ? 1 : 0, p) != 0;
        char rtBuf[512] = {};
        GetPrivateProfileStringA("VR", "RuntimeJson", "", rtBuf, sizeof(rtBuf), p);
        runtimeJson = rtBuf;

        menuSize      = ReadFloat("Menu", "Size", menuSize, p);
        menuDistance  = ReadFloat("Menu", "Distance", menuDistance, p);
        menuHeight    = ReadFloat("Menu", "Height", menuHeight, p);
    }

    void Save(const std::string& path) const {
        FILE* f = nullptr;
        if (fopen_s(&f, path.c_str(), "wb") != 0 || !f) return;
        fprintf(f, "[Stage]\r\n");
        fprintf(f, "Width=%.2f\r\n", stageWidth);
        fprintf(f, "Distance=%.2f\r\n", stageDistance);
        fprintf(f, "WorldScale=%.2f\r\n", worldScale);
        fprintf(f, "PopOut=%.2f\r\n", popOut);
        fprintf(f, "ScreenShake=%d\r\n", screenShake ? 1 : 0);
        fprintf(f, "\r\n[Picture]\r\n");
        fprintf(f, "ResolutionScale=%.2f\r\n", resScale);
        fprintf(f, "Sharpen=%.2f\r\n", sharpen);
        fprintf(f, "DepthOfField=%d\r\n", depthOfField ? 1 : 0);
        fprintf(f, "PictureMode=%d\r\n", pictureMode);
        fprintf(f, "Surround=%d\r\n", surround);
        fprintf(f, "\r\n[VR]\r\n");
        fprintf(f, "AutoStart=%d\r\n", autoStart ? 1 : 0);
        fprintf(f, "DesktopMirror=%d\r\n", desktopMirror ? 1 : 0);
        fprintf(f, "RuntimeJson=%s\r\n", runtimeJson.c_str());
        fprintf(f, "\r\n[Menu]\r\n");
        fprintf(f, "Size=%.2f\r\n", menuSize);
        fprintf(f, "Distance=%.2f\r\n", menuDistance);
        fprintf(f, "Height=%.2f\r\n", menuHeight);
        fclose(f);
    }
};
