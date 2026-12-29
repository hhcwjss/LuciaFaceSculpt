#pragma once
#include <cstdint>
#include <vector>

namespace d3d12_tex_swap {

// Initializes D3D12 hooks (CopyTextureRegion / ExecuteCommandLists).
// Safe to call once from worker_thread after d3d12.dll is loaded.
void init(void (*log_fn)(const char*, ...), void (*on_skin_swapped_cb)());

// Request a live GPU hot-swap of Lucia's 1024x1024 BC1 albedo and/or BC5 normal textures.
// Passing nullptr or empty vector for albedo/normal restores the captured/registered vanilla texture.
void request_swap(const uint8_t* albedo_bc1, size_t albedo_len,
                  const uint8_t* normal_bc5, size_t normal_len);

// Optional: register known-good vanilla Lucia BC1/BC5 payloads (used if game launched with a vicerpf skin mod).
void set_vanilla_fallback(const uint8_t* albedo_bc1, size_t albedo_len,
                          const uint8_t* normal_bc5, size_t normal_len);

// Register mip-0..3 (1024/512/256/128) signatures for any custom .face skin so that even when
// that .face is statically baked in ttdb_peds_*.ttpf, EVERY streamed mip LOD is recognized & swapped!
void register_skin_signatures(const uint8_t* albedo_bc1, size_t albedo_len,
                              const uint8_t* normal_bc5, size_t normal_len);

// Load LFE2 512x512 BC7 live eye iris pack (`lucia_eyes.bin`):
// Contains bit-exact clean vanilla sclera DDS + official 2K TLOU2 Ellie eye + Rockstar Ice Blue/Silver Grey
// + 256x256 iris fiber/mask template for real-time 360-deg custom BC7 Mode 6 synthesis (<1 ms)!
bool load_eye_pack(const wchar_t* path);

// Set live eye iris appearance:
//   hue_val: 0 = Vanilla, 1 = Authentic TLOU2 Ellie, 2 = Official Ice Blue, 3 = Official Silver Grey,
//            5..360 = full 360-degree live custom iris hue!
//   light_delta: -0.50 .. +0.50 brightness / translucency adjustment (works on Ellie, Ice/Silver, and all 360-deg hues!)
void set_eye_appearance(int hue_val, float light_delta);

// Enable/disable passive capture-only mode (used in Pure Static mode: passively tracks
// Lucia's GPU texture handles at ~0% overhead without performing any GPU uploads until Live Edit).
void set_passive_capture_only(bool passive);

bool is_albedo_captured();
bool is_normal_captured();
bool is_eye_captured();

} // namespace d3d12_tex_swap
