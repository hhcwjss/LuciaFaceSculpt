#pragma once

#include <cstdint>

namespace mirror_unlock {

using LogFn = void (*)(const char* msg);
using PanelOpenFn = bool (*)();

// Install MirrorUnlock hooks onto the already-initialized MinHook & GTA VI 1.0.2.1 image.
void init(uintptr_t game_base, LogFn log_fn, PanelOpenFn is_panel_open);

// Called on the GTA VI script thread from LuciaFaceSculpt's MISC::GET_FRAME_COUNT hook.
void on_script_frame();

} // namespace mirror_unlock
