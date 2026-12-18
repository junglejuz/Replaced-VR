cmake_minimum_required(VERSION 3.20)
project(ReplacedVR LANGUAGES C CXX ASM_MASM)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(MINHOOK_DIR "D:/Documents/Antigravity/VR_Modding/references/minhook")
set(IMGUI_DIR   "D:/Documents/Antigravity/VR_Modding/references/imgui")
set(OPENXR_INC  "D:/Documents/Antigravity/VR_Modding/build_openxr/include")

# MinHook static library
add_library(minhook STATIC
    "${MINHOOK_DIR}/src/buffer.c"
    "${MINHOOK_DIR}/src/hook.c"
    "${MINHOOK_DIR}/src/trampoline.c"
    "${MINHOOK_DIR}/src/hde/hde64.c"
)
target_include_directories(minhook PUBLIC "${MINHOOK_DIR}/include")

# Dear ImGui static library (DX11 backend only — driven by XInput/keyboard)
add_library(imgui STATIC
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
)
target_include_directories(imgui PUBLIC "${IMGUI_DIR}")

# 1. winhttp.dll proxy (x64)
set(WINHTTP_ASM_OBJ "${CMAKE_CURRENT_BINARY_DIR}/winhttp_proxy.obj")
add_custom_command(
    OUTPUT "${WINHTTP_ASM_OBJ}"
    COMMAND "${CMAKE_ASM_MASM_COMPILER}" /c /nologo "/Fo${WINHTTP_ASM_OBJ}" "${CMAKE_CURRENT_SOURCE_DIR}/src/winhttp_proxy.asm"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/winhttp_proxy.asm"
    COMMENT "Assembling winhttp_proxy.asm"
)
add_library(winhttp SHARED
    src/winhttp_proxy.cpp
    "${WINHTTP_ASM_OBJ}"
    src/winhttp_proxy.def
)
set_target_properties(winhttp PROPERTIES
    OUTPUT_NAME "winhttp"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/out"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/out"
)

# 2. ReplacedVRNative.dll (OpenXR native stereo diorama + ImGui VR menu)
add_library(ReplacedVRNative SHARED
    src/main.cpp
    src/xr_host.cpp
    src/vr_menu.cpp
)
target_include_directories(ReplacedVRNative PRIVATE "${OPENXR_INC}")
target_link_libraries(ReplacedVRNative PRIVATE
    minhook
    imgui
    d3d11
    dxgi
)
set_target_properties(ReplacedVRNative PROPERTIES
    OUTPUT_NAME "ReplacedVRNative"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/out/ReplacedVR"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/out/ReplacedVR"
)
