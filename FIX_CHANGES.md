# Third-Party File Changes (`replacedvr`)

No game files or third-party binaries are modified by `replacedvr`.

- `G:\Games\Trial\REPLACED\winhttp.dll` — our own thin proxy DLL (chains `winhttp_chain.dll` if present; otherwise forwards all 91 exports directly to `System32\winhttp.dll`).
- `G:\Games\Trial\REPLACED\ReplacedVR\` — our own mod DLL, logs, commands, and captures.
- Third-party static library built from source: MinHook (`d:\Documents\Antigravity\VR_Modding\references\minhook`, BSD 2-Clause).
