// Newer Direct3D 12 runtime for the game (experimental, off by default; RE2DLSS.ini AgilitySdkUpgrade=1).
//
// FSR 4 comes from the AMD driver (amdxcffx64.dll), and on Windows 10 the driver's FSR 4 path can
// crash with the Direct3D 12 runtime Windows 10 ships (a user report; OptiScaler's
// FsrAgilitySDKUpgrade addresses the same). Resident Evil 2 doesn't name a DirectX 12 Agility SDK
// runtime of its own, so it gets Windows' built-in one. With this setting on, RE2DLSS asks
// Direct3D 12 to use the D3D12Core.dll in RE2DLSS_D3D12\ next to re2.exe instead (Agility SDK
// 1.615 or newer, which the user copies there: Microsoft's licence lets it ship only inside an
// application, so RE2DLSS doesn't include it).
//
// How: ID3D12SDKConfiguration::SetSDKVersion(version, path relative to the exe), before anything
// has loaded D3D12Core.dll (REFramework loads plugins before the game makes its device). Windows
// only accepts SetSDKVersion with Developer Mode on; when it's off, kernelbase's
// IsDeveloperModeEnabled is made to answer "on" for the duration of that one call (as OptiScaler
// does) and put back straight after.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d12.h>

#include <string>

#include "common.hpp"
#include "version.h"

namespace {

constexpr UINT kMinSdk = 615;
// CLSID_D3D12SDKConfiguration (d3d12.h declares it; d3d12.lib doesn't define it)
constexpr GUID kSdkConfigClsid = {0x7cda6aca, 0xa03e, 0x49c8, {0x94, 0x58, 0x03, 0x34, 0xd2, 0x0e, 0x07, 0xce}};
constexpr wchar_t kFolder[] = L"RE2DLSS_D3D12";

// File version a.b.c.d of <file>: b is the Agility SDK version (1.619.0.0 -> 619). 0 if unreadable.
UINT SdkOfFile(const std::wstring& file, std::string* full = nullptr) {
    DWORD h = 0;
    const DWORD size = GetFileVersionInfoSizeW(file.c_str(), &h);
    if (!size) return 0;
    std::string buf(size, '\0');
    if (!GetFileVersionInfoW(file.c_str(), 0, size, buf.data())) return 0;
    VS_FIXEDFILEINFO* fi = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(buf.data(), L"\\", reinterpret_cast<void**>(&fi), &len) || !fi) return 0;
    if (full) {
        char v[64];
        snprintf(v, sizeof(v), "%u.%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
                 HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
        *full = v;
    }
    return LOWORD(fi->dwFileVersionMS);
}

using IsDevModeFn = HRESULT(WINAPI*)(BOOL*);

// Makes IsDeveloperModeEnabled answer TRUE until Restore(): mov dword ptr [rcx], 1 / xor eax, eax / ret.
struct DevModePatch {
    uint8_t* fn = nullptr;
    uint8_t saved[9] = {};
    bool applied = false;

    bool Apply(uint8_t* f) {
        static const uint8_t stub[9] = {0xC7, 0x01, 0x01, 0x00, 0x00, 0x00, 0x31, 0xC0, 0xC3};
        DWORD old;
        if (!VirtualProtect(f, sizeof(stub), PAGE_EXECUTE_READWRITE, &old)) return false;
        memcpy(saved, f, sizeof(saved));
        memcpy(f, stub, sizeof(stub));
        VirtualProtect(f, sizeof(stub), old, &old);
        FlushInstructionCache(GetCurrentProcess(), f, sizeof(stub));
        fn = f;
        applied = true;
        return true;
    }
    void Restore() {
        if (!applied) return;
        DWORD old;
        VirtualProtect(fn, sizeof(saved), PAGE_EXECUTE_READWRITE, &old);
        memcpy(fn, saved, sizeof(saved));
        VirtualProtect(fn, sizeof(saved), old, &old);
        FlushInstructionCache(GetCurrentProcess(), fn, sizeof(saved));
        applied = false;
    }
};

bool g_tried = false;
UINT g_wanted = 0;

}  // namespace

// From DllMain, before rdx_InstallEarly.
void rd_AgilityUpgrade() {
    bool on = false;
    reshade::get_config_value(nullptr, RD_PRODUCT, "AgilitySdkUpgrade", on);
    if (!on) return;
    g_tried = true;
    const std::wstring dir = rd::ExeDir();
    const std::wstring core = dir + kFolder + L"\\D3D12Core.dll";
    std::string full;
    const UINT sdk = SdkOfFile(core, &full);
    if (!sdk) {
        rd::Log("Direct3D 12 runtime upgrade: on, but %ls\\D3D12Core.dll isn't there (or has no version): Windows' "
                "own runtime is used", kFolder);
        return;
    }
    if (sdk < kMinSdk) {
        rd::Log("Direct3D 12 runtime upgrade: %ls\\D3D12Core.dll is %s (Agility SDK 1.%u), older than 1.%u: not used",
                kFolder, full.c_str(), sdk, kMinSdk);
        return;
    }
    // The game naming a newer runtime itself (exports D3D12SDKVersion): nothing to do.
    if (auto* v = reinterpret_cast<const UINT*>(GetProcAddress(GetModuleHandleW(nullptr), "D3D12SDKVersion"))) {
        if (*v >= sdk) {
            rd::Log("Direct3D 12 runtime upgrade: the game already asks for Agility SDK 1.%u: left alone", *v);
            return;
        }
    }
    if (GetModuleHandleW(L"D3D12Core.dll")) {
        rd::Log("Direct3D 12 runtime upgrade: Direct3D 12 was already started before RE2DLSS loaded: too late, not "
                "upgraded");
        return;
    }
    wchar_t sys[MAX_PATH];
    GetSystemDirectoryW(sys, MAX_PATH);
    HMODULE d3d12 = LoadLibraryW((std::wstring(sys) + L"\\d3d12.dll").c_str());
    auto getInterface =
        d3d12 ? reinterpret_cast<PFN_D3D12_GET_INTERFACE>(GetProcAddress(d3d12, "D3D12GetInterface")) : nullptr;
    if (!getInterface) {
        rd::Log("Direct3D 12 runtime upgrade: this Windows has no D3D12GetInterface (too old): not upgraded");
        return;
    }
    ID3D12SDKConfiguration* cfg = nullptr;
    HRESULT hr = getInterface(kSdkConfigClsid, IID_PPV_ARGS(&cfg));
    if (FAILED(hr) || !cfg) {
        rd::Log("Direct3D 12 runtime upgrade: SDK configuration unavailable (0x%08lx): not upgraded",
                static_cast<unsigned long>(hr));
        return;
    }
    // Developer Mode: SetSDKVersion is refused without it.
    DevModePatch patch;
    BOOL devMode = FALSE;
    auto* isDev = reinterpret_cast<IsDevModeFn>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "IsDeveloperModeEnabled"));
    if (isDev && SUCCEEDED(isDev(&devMode)) && devMode) {
        // on already
    } else if (isDev) {
        if (!patch.Apply(reinterpret_cast<uint8_t*>(isDev)))
            rd::Log("Direct3D 12 runtime upgrade: couldn't stand in for Developer Mode; trying anyway");
    }
    std::string rel = ".\\";
    for (const wchar_t* p = kFolder; *p; ++p) rel += static_cast<char>(*p);
    rel += "\\";
    hr = cfg->SetSDKVersion(sdk, rel.c_str());
    patch.Restore();
    cfg->Release();
    if (FAILED(hr)) {
        rd::Log("Direct3D 12 runtime upgrade: SetSDKVersion(1.%u, %s) failed (0x%08lx): Windows' own runtime is used",
                sdk, rel.c_str(), static_cast<unsigned long>(hr));
        return;
    }
    g_wanted = sdk;
    rd::Log("Direct3D 12 runtime upgrade: asked for %ls\\D3D12Core.dll %s (Agility SDK 1.%u)%s", kFolder, full.c_str(),
            sdk, devMode ? "" : " (Developer Mode stood in for during the call)");
}

// After the game's device exists: which D3D12Core.dll it really runs on (logged once).
void rd_AgilityReport() {
    static bool done = false;
    if (done) return;
    done = true;
    HMODULE core = GetModuleHandleW(L"D3D12Core.dll");
    if (!core) return;
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(core, path, MAX_PATH);
    std::string full;
    const UINT sdk = SdkOfFile(std::wstring(path, n), &full);
    rd::Log("Direct3D 12 runtime in use: %ls (%s)%s", path, full.c_str(),
            !g_tried ? "" : g_wanted && sdk == g_wanted ? ": upgrade worked" : ": NOT the upgraded one");
}

bool rd_AgilityOn() {
    bool on = false;
    reshade::get_config_value(nullptr, RD_PRODUCT, "AgilitySdkUpgrade", on);
    return on;
}
