# Lucia 3D Face Sculptor (`LuciaFaceSculpt`)

<p align="center">
  <b>English</b> | <a href="README.zh-CN.md">简体中文</a>
</p>

<p align="center">
  <img src="docs/preview.png" alt="Lucia 3D Face Sculptor UI" width="560" />
</p>

A lightweight, **standalone real-time 3D face sculpting & appearance studio mod** built for **GTA VI VODKA / LMB (`larp-more-better`)**. Sculpt Lucia's 3D head mesh in real time, **hot-swap single-file `*.face` 3D morph + 2K skin packs with zero `vicerpf`**, **customize 360° live BC7 eye irises**, **switch all 12 female 3D eyebrows at 0 ms**, and unlock the safehouse Mirror salon—without affecting her body physique, micro-expressions, cutscenes, or save files.

> **⚠️ Version Compatibility & Important Notes**:
> - The prebuilt `.dll` targets **GTA VI Xbox Series `1.0.2.1` on VODKA / LMB / `vodka-continued`** (`SizeOfImage = 184995840`, `TimeDateStamp = 0x6AF783D4`).
> - **Not for native PS5 / Xbox consoles.** If the game updates to a new build or launches on PC, hardcoded EXE RVAs will shift and must be re-located before recompiling (see [Porting to Other Game Builds](#%EF%B8%8F-building-from-source) below).
> - **The D3D12 skin/eye channel (`d3d12_tex_swap.cpp`) uses standard DirectX 12 APIs with zero EXE RVAs**, and all `*.face` packs are completely version-independent.

---

## ✨ Features

- **41 Real-Time 3D Sculpting & Appearance Controls (6 Categories)**
  - **Cheeks**: **Custom Face Dropdown (`*.face`, single-file 3D morph + 2K skin live GPU hot-swap)**, Morph Blend (`0% ~ 120%`), Cheek Fullness, Nasolabial Fill, Apple Cheeks, Cheekbones Out/In, Cheekbone Height
  - **Nose**: **Whole Nose Forward/Back & Height** (tapered eye-safe mask), **Nose Bridge Arch**, **3D Spherical Nose Tip Size**, Nostril Width, Nose Tip Length (smooth bridge follow-through), Nose Tip Height, Nose Bridge Height, Nose Bridge Width
  - **Lips**: **Unified Lower-Face / Mouth Retraction (with synchronized 3D teeth mesh shift — zero teeth clipping & zero paranasal dents)**, **Lip Protrusion (Smooth)**, Lip Fullness, Upper Lip, Lower Lip, Mouth Width, **Targeted Mouth-Corner Slit**, Mouth Corner Smile
  - **Jaw & Chin**: Face Slim/Wide, Jaw Width, Jaw Size, Jaw Length, Chin Forward/Back, Chin Width, Chin Height
  - **Brow & Eye**: Forehead Fullness, Brow Ridge Depth, Brow Height, Outer Eye Tilt (eyeball-safe), Temple Fullness
  - **Skin / Eyes / Brows**:
    - **Seamless Whole-Body Skin Tone & Warmth** (unified face/neck/body/legs gradient, zero neck seam)
    - **All 12 Female 3D Eyebrows — 0 ms Pre-Cached Live Switching** (auto-releases unused cache on panel close) + **Independent Eyebrow Color & Brightness**
    - **Live 360° Eye Iris & Brightness**: preserves bit-exact clean vanilla sclera, with **TLOU2 Ellie's 2K eye**, Ice Blue, Silver Grey, and full 360° real-time BC7 Mode 6 synthesis (`< 0.8 ms`)
- **Studio-Grade Deformation Smoothness**
  - Built-in **3-pass seam-aware spatial Laplacian smoothing** (preserving crisp lip and eyelid seams) + **curved facial-surface glide compensation**, keeping stacked sliders organic and cohesive with zero pinching or creases.
- **Built-In Safehouse Mirror Salon & Makeup Unlock**
  - Unlocks all story-mode Barber hairstyles, hair colors, and full makeup looks directly inside the safehouse bathroom mirror—100% free with zero cash or BuckMe bank interaction.
  - Full **save/reload persistence**, **hat & outfit makeup retention**, and **strict Lucia/Jason isolation**.
- **Zero FPS Overhead, Zero Periodic Polling & Zero Shader Injection**
  - Never injects or replaces any game shaders, and runs **zero background periodic scanning loops**.
  - Pure event-driven 3D head (`LOD0–LOD3`) + dual-LOD teeth engine triggers once on Lucia spawn and on demand when sculpting (`< 0.5 ms`); the **0 ms All-LOD (`1024/512/256/128`) multi-instance D3D12 texture channel** keeps skins & eyes locked across zoom levels, Mirror, and Photo Mode with zero frame-rate impact and instant saving.
- **Modern Bilingual Overlay + Full Gamepad Support**
  - Toggle anytime with **`F6`** (keyboard) or **`RB + D-Pad Down`** (Xbox/XInput controller), with one-click **`EN / 中文`** switch in the title bar.
  - Full 2D grid gamepad navigation with 4-layer input blocking (`XInput`, `XInputEx`, `RawInput HID`, and GTA VI `PAD::` natives)—while keeping the **Right Stick** free to rotate the camera.
  - **3 Persistent Save Slots (`Slot 1 / 2 / 3`)**: Live edits are preview-only until you click **Save & Lock Current Slot**; closing the panel without saving automatically reverts all unsaved changes.

---

## 📦 Installation (Zero `vicerpf` — Extract & Play)

1. Download the latest **`LuciaFaceSculpt-v*.zip`** from [Releases](../../releases).
2. Extract **`LuciaFaceSculpt.dll`** and the **`LuciaFaceSculpt\`** folder directly into your `mods` folder:
   ```text
   <VODKA or LMB folder>\mods\
   ├── LuciaFaceSculpt.dll              # Core mod DLL (loaded from mods\ root)
   └── LuciaFaceSculpt\                 # Unified assets, config & logs folder
       ├── lucia_eyes.bin               # Clean sclera + 360° live BC7 eye pack
       ├── vanilla_lucia.skin           # Instant vanilla Lucia skin restore
       ├── LuciaFaceSculpt.ini          # Saved presets (created on first Save)
       └── face\                        # Custom *.face morph & skin packs
           ├── ellie_tlou2.face         # TLOU2 Ellie (3D morph + 2K baked skin)
           └── lara_croft.face          # Tomb Raider Lara Croft (3D morph + 2K baked skin)
   ```
3. Launch the game in **Borderless Windowed** mode (recommended so the floating overlay displays cleanly on top).
4. Once Lucia is loaded in-game, press **`F6`** or **`RB + D-Pad Down`**:
   - Use the **Custom Face dropdown** at the top of Tab 1 (**Cheeks**) to hot-swap between **`Vanilla` / `ellie_tlou2` / `lara_croft`** (3D head + 2K skin together);
   - Open Tab 6 (**Skin / Eyes / Brows**) to live-switch **all 12 female 3D eyebrows** and **Sage Green / Ice Blue / Silver / 360° eye irises**;
   - Click **Save & Lock Current Slot** to persist your look permanently.

> **Custom `*.face` Support & Creation Guide**: Drop any compatible `LFSM` v1/v2 `.face` file into **`mods\LuciaFaceSculpt\face\`** and it will automatically appear in the dropdown (legacy files in `mods\` root are still detected automatically).
> Want to turn any 3D character model into your own `.face` pack (3D head morph + 2K baked skin)? See the **[📖 Custom `*.face` Creation Guide (with binary spec, UV baking tips & copy-paste AI prompt)](docs/custom-face-guide/README.md)**.

> **Tested Build**: GTA VI VODKA / LMB (`1.0.2.1`, `SizeOfImage = 184995840`, `TimeDateStamp = 0x6AF783D4`). Other versions can easily be adapted using the included open-source code.

---

## 🎮 Controls

### Gamepad (Xbox / XInput)
| Input | Action |
| :--- | :--- |
| **`RB + D-Pad Down`** | Open / Hide overlay |
| **`D-Pad / Left Stick`** | Navigate all buttons & sliders (`Left/Right` adjusts value on slider rows, hold to repeat) |
| **`LB / RB`** | Quick switch category tabs |
| **`A`** | Confirm focused button / open & select custom face dropdown |
| **`X`** | Reset focused slider to `0` |
| **`Right Stick`** | Rotate in-game camera while sculpting |

### Keyboard & Mouse
| Input | Action |
| :--- | :--- |
| **`F6`** *(customizable)* | Open / Hide overlay |
| **Click top-right `F6 / RB+↓` pill** | **Live in-game rebind** (press any keyboard key or any 2-button gamepad combo; auto-saved) |
| **Drag Header** | Move overlay window |
| **Drag Track / Click `−` `+`** | Adjust slider smoothly or step finely (hold `−`/`+` to repeat) |

> **Manual Hotkey Config (if conflicting with another mod)**: Edit `[General]` in `mods\LuciaFaceSculpt\LuciaFaceSculpt.ini`: `ToggleKey=F6` (`F1`–`F12`, `Insert`, `Home`, `End`, `PageUp`, `PageDown`, `Numpad0`–`9`, `A`–`Z`, `0`–`9`, `None`, or hex VK like `0x77`) and `ToggleGamepad=RB+Down` (any 2-button combo like `LB+Down`, `RB+Up`, `LB+LS`, `Back+Down`, or `None`).

---

## 🛠️ Building from Source

Requires **MinGW-w64** (`x86_64-w64-mingw32-gcc` / `g++`, e.g. [w64devkit](https://github.com/skeeto/w64devkit)) and PowerShell. MinHook is vendored in `third_party/minhook/`.

```powershell
.\build.ps1 -Version "v1.4.0"
```

Outputs:
- `dist\LuciaFaceSculpt.dll`
- `dist\LuciaFaceSculpt-v1.4.0.zip`

Pushing a Git tag matching `v*` automatically triggers `.github/workflows/build-release.yml` to build and publish a GitHub Release using `RELEASE_NOTES.md`.

### 🔍 Porting to Other Game Builds (EXE Reverse-Engineering Notes)
If you want to adapt this source code to a **different game build** or a future **native PC release**, check the following two layers:

1. **Version-Independent (No Changes Needed)**:
   - `src/d3d12_tex_swap.cpp`: Hooks standard DirectX 12 (`CopyTextureRegion` / `ExecuteCommandLists`) with GPU readback texture signatures — **zero hardcoded EXE RVAs**.
   - `assets/face/*.face`, `lucia_eyes.bin`, `vanilla_lucia.skin`: Pure asset formats, reusable across builds.
2. **Version-Dependent (Requires Updating EXE RVAs via Reverse Engineering)**:
   - **Image Fingerprint** (top of `src/lucia_face_sculpt.cpp`): Update `kTargetTimestamp` and the `SizeOfImage` check in `find_game_image()` so the DLL attaches to the new executable.
   - **Sculpting, Input Blocking & Color Tables** (top of `src/lucia_face_sculpt.cpp`, `kRva*`):
     - `kRvaGetFrameCount`, `kRvaPad*` (gamepad input blocking)
     - `kRvaPlayerPed`, `kRvaPedPool` (player ped discovery)
     - `kRvaSk*` / `kRvaHc*` (whole-body skin LUT & strand hair/brow color ramps)
     - `kRvaFill0`, `kRvaWinA` / `kRvaWinSize` / `kRvaWinB` (GPU vertex-buffer dirty-range flush)
     - If vertex counts change in a future build, also verify `kFmSigL0..L3`, `kLuciaNrm*`, and `kTeethSigL0..L1`.
   - **Mirror Unlock & 3D Eyebrow Swapping** (top of `src/mirror_unlock.cpp`, `kRva*`):
     - Inventory, unlock-flag, outfit-application, and persistent-character (`PERSCHAR`) native RVAs.
   - **Tip**: Use IDA Pro / Ghidra to match AOB patterns or string xrefs from `1.0.2.1` against the new EXE, update the `kRva*` constants at the top of both files, and re-run `.\build.ps1`.

---

## 🙏 Credits & Acknowledgments

- **[Modmee/modmee-character-editor](https://github.com/Modmee/modmee-character-editor)** (GPL-3.0) — Research and documentation of GTA VI 1.0.2.1's LOD0 head mesh layout (`0x4042` vertex stream), whole-body skin LUT presets, strand hair color tables, and VODKA GPU vertex-range refresh mechanism.
- **[TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook)** (BSD-2-Clause) — Minimalistic x86/x64 API hooking library.
- **MDUtsho (Sketchfab)** — The bundled `lara_croft.face` 3D morph and 2K-baked skin textures are derived from *"Lara croft"* on Sketchfab under **CC Attribution (CC-BY 4.0)**.

---

## 📄 License

This project's source code is licensed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE) for details.
