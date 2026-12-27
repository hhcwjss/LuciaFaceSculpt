#pragma once

#include <cstdint>

namespace mirror_unlock {

using LogFn = void (*)(const char* msg);
using PanelOpenFn = bool (*)();

// Install MirrorUnlock hooks onto the already-initialized MinHook & GTA VI 1.0.2.1 image.
void init(uintptr_t game_base, LogFn log_fn, PanelOpenFn is_panel_open);

// Called on the GTA VI script thread from LuciaFaceSculpt's MISC::GET_FRAME_COUNT hook.
// Returns true if APPLY_INVENTORY_ITEM_TO_PED ran on this frame (so skin rebuild runs on next frame).
bool on_script_frame();

// Pure event-driven, zero-timer, pre-cached synchronous 3D eyebrow switcher (all 12 female brows):
// - prepare_lucia_brow_cache(): called when user opens Tab 5 (preloads all 12 brows once into cache).
// - request_lucia_brow_style(idx): switches INSTANTLY (0ms synchronous) once cached; zero timers.
// - commit_lucia_brow_style(): called ONLY when user clicks [Save] (persists once to PERSCHAR).
// - release_lucia_brow_cache(): called when user closes panel (releases all unused cached collections).
void prepare_lucia_brow_cache();
void request_lucia_brow_style(int style_idx);
void commit_lucia_brow_style();
void release_lucia_brow_cache();
int  lucia_brow_cache_ready_count();

// Optional callback invoked after Lucia's 3D eyebrow mesh finishes swapping (re-applies brow color/brightness).
void set_on_brow_swapped_cb(void (*cb)());

} // namespace mirror_unlock
