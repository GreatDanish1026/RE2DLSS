// Lighting mode switch: see lighting.hpp. The choice lives in RE2DLSS.ini [RE2DLSS] Lighting; the
// REFramework script (reframework/autorun/RE2DLSS.lua) applies it. Same file mechanism as the render scale
// (upscaler.cpp): the wanted mode goes to reframework/data/RE2DLSS_lighting.txt, the script's
// report comes back in reframework/data/RE2DLSS_lighting_status.txt.
#include <windows.h>

#include "common.hpp"
#include "lighting.hpp"
#include "version.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace lighting {

const char* const kModeNames[kModeCount] = {"Raster", "Ray tracing", "Path tracing"};
const char* const kPtQualityNames[kPtQualityCount] = {"Fast (1 bounce, 1 sample)", "Balanced (2 bounces, 1 sample)",
                                                      "High (2 bounces, 2 samples)", "Ultra (3 bounces, 2 samples)"};
static const int kPtBounce[kPtQualityCount] = {1, 2, 2, 3};
static const int kPtSpp[kPtQualityCount] = {1, 1, 2, 2};

namespace {

std::atomic<int> g_mode{kLeave};
std::atomic<int> g_ptQuality{2};  // High
std::mutex g_fileMutex;  // the two files below
int g_written = -2;      // last mode written to RE2DLSS_lighting.txt (-2: never)

std::wstring DataDir() { return rd::ExeDir() + L"reframework\\data\\"; }

Mode Clamp(int v) {
    if (v < kRaster || v >= kModeCount) return kLeave;
    return static_cast<Mode>(v);
}

// Tells the script the wanted mode. Retried by Status() while the file hasn't been written (the
// REFramework folder may appear after the add-on starts).
void WriteWanted(bool force) {
    std::lock_guard<std::mutex> lock(g_fileMutex);
    const int want = g_mode.load();
    if (!force && want == g_written) return;
    const std::wstring fw = rd::ExeDir() + L"reframework";
    if (GetFileAttributesW(fw.c_str()) == INVALID_FILE_ATTRIBUTES) return;  // no REFramework
    CreateDirectoryW((fw + L"\\data").c_str(), nullptr);
    const int q = g_ptQuality.load();
    if (FILE* f = _wfopen((DataDir() + L"RE2DLSS_pt.txt").c_str(), L"w")) {
        fprintf(f, "%d %d\n", kPtBounce[q], kPtSpp[q]);
        fclose(f);
    }
    if (FILE* f = _wfopen((DataDir() + L"RE2DLSS_lighting.txt").c_str(), L"w")) {
        fprintf(f, "%d\n", want);
        fclose(f);
        if (want != g_written)
            rd::Log("lighting for RE2DLSS.lua: %s", want == kLeave ? "the game's own" : kModeNames[want]);
        g_written = want;
    }
}

}  // namespace

void LoadSettings() {
    int v = kLeave;
    reshade::get_config_value(nullptr, RD_PRODUCT, "Lighting", v);
    g_mode = Clamp(v);
    int q = 2;
    reshade::get_config_value(nullptr, RD_PRODUCT, "PathTracingQuality", q);
    g_ptQuality = q < 0 || q >= kPtQualityCount ? 2 : q;
    WriteWanted(false);
}

int GetPtQuality() { return g_ptQuality.load(); }

void SetPtQuality(int q) {
    if (q < 0 || q >= kPtQualityCount || g_ptQuality.exchange(q) == q) return;
    reshade::set_config_value(nullptr, RD_PRODUCT, "PathTracingQuality", q);
    rd::Log("path tracing quality: %s", kPtQualityNames[q]);
    WriteWanted(true);
}

Mode Get() { return static_cast<Mode>(g_mode.load()); }

void Set(Mode m) {
    m = Clamp(static_cast<int>(m));
    if (g_mode.exchange(m) == m) return;
    reshade::set_config_value(nullptr, RD_PRODUCT, "Lighting", static_cast<int>(m));
    WriteWanted(false);
}

bool NeedsRayReconstruction(Mode m) { return m == kRayTracing || m == kPathTracing; }

const char* Status() {
    // The overlay calls this every frame: read the file at most twice a second.
    static std::mutex m;
    static std::string text;
    static ULONGLONG last = 0;
    std::lock_guard<std::mutex> lock(m);
    const ULONGLONG now = GetTickCount64();
    if (last && now - last < 500) return text.c_str();
    last = now;

    WriteWanted(false);  // retry if REFramework's folder wasn't there before

    if (g_mode.load() == kLeave) {
        text = "Not managed (the game's own settings)";
        return text.c_str();
    }
    if (GetFileAttributesW((rd::ExeDir() + L"reframework").c_str()) == INVALID_FILE_ATTRIBUTES) {
        text = "REFramework not found";
        return text.c_str();
    }
    const std::wstring path = DataDir() + L"RE2DLSS_lighting_status.txt";
    WIN32_FILE_ATTRIBUTE_DATA a;
    bool fresh = false;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) {
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        const uint64_t t = (uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime;
        const uint64_t n = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        fresh = !(n > t && n - t > 50000000ull);  // not older than 5 s
    }
    if (!fresh) {
        text = "Waiting for the REFramework script";
        return text.c_str();
    }
    char line[256] = {};
    if (FILE* f = _wfopen(path.c_str(), L"r")) {
        if (!fgets(line, sizeof(line), f)) line[0] = 0;
        fclose(f);
    }
    size_t len = strlen(line);
    while (len && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' ')) line[--len] = 0;
    text = len ? line : "Waiting for the REFramework script";
    return text.c_str();
}

}  // namespace lighting
