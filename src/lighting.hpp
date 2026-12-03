// Lighting mode switch (contract shared by the lighting back end and the overlay UI).
//
// The add-on owns the choice (RE2DLSS.ini [RE2DLSS] Lighting); the REFramework companion script
// (reframework/autorun/RE2DLSS.lua) applies it in the game, the same way the render scale is
// applied: the add-on writes the wanted mode to reframework/data/RE2DLSS_lighting.txt and the
// script reports what is active in reframework/data/RE2DLSS_lighting_status.txt.
#pragma once

namespace lighting {

enum Mode : int {
    kLeave = -1,       // don't touch: the game's options and REFramework's own tweaks decide
    kRaster = 0,       // no ray tracing (game's raster lighting, screen-space effects)
    kRayTracing = 1,   // the game's own ray traced reflections (in-game option), RR denoises them
    kPathTracing = 2,  // pure path tracing (via.render.ExperimentalRayTrace), RR denoises it
    kModeCount = 3
};

// Display names for kRaster..kPathTracing (index = Mode).
extern const char* const kModeNames[kModeCount];

void LoadSettings();               // read RE2DLSS.ini [RE2DLSS] Lighting (call once at start)
Mode Get();                        // the chosen mode
void Set(Mode m);                  // choose (saves to RE2DLSS.ini and tells the script)
const char* Status();              // one line for the overlay: what the game reports is active
bool NeedsRayReconstruction(Mode m);  // true for kRayTracing / kPathTracing

// Path tracing quality (RE2DLSS.ini [RE2DLSS] PathTracingQuality): light bounces and samples per
// pixel, written to reframework/data/RE2DLSS_pt.txt for the script. Each pair is its own shader in
// the game; upscaler.cpp knows all of them so Ray Reconstruction keeps running.
constexpr int kPtQualityCount = 4;
extern const char* const kPtQualityNames[kPtQualityCount];
int GetPtQuality();
void SetPtQuality(int q);

}  // namespace lighting
