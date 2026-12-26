# Lucia 3D Face Sculptor (`LuciaFaceSculpt`)

<p align="center">
  <b>English</b> | <a href="README.zh-CN.md">简体中文</a>
</p>

<p align="center">
  <img src="docs/preview.png" alt="Lucia 3D Face Sculptor UI" width="560" />
</p>

A lightweight, **standalone real-time 3D face sculpting mod** built for **GTA VI VODKA / LMB (`larp-more-better`)**. It lets you sculpt Lucia's 3D head mesh in real time, blend custom `*.face` 3D head morphs, and permanently lock your preferred facial proportions—without affecting her body physique, facial animations, or save files. If it doesn't work on other game/runner versions, you can easily ask AI to adapt the offsets/signatures from the included source code.

---

## ✨ Features

- **Real-Time 3D Head Mesh Sculpting & Appearance (34 Sliders across 6 Categories)**
  - **Cheeks**: **Custom 3D Face Morph (`*.face`, `0% ~ 120%`)**, Cheek Fullness (fills hollow cheeks when lean/fit), Nasolabial Fill, Apple Cheeks, Cheekbones Out/In, Cheekbone Height
  - **Nose**: **3D Spherical Nose Tip Size**, Nostril Width, Nose Length, Nose Tip Height (carries full nostril cavity cleanly with zero inner-wall shadow), Nose Bridge Height, Nose Bridge Width
  - **Lips**: Mouth Forward/Back (reduces mouth protrusion), Lip Fullness, Upper Lip, Lower Lip (proportional scaling prevents lip folding/wrinkling), Mouth Width (curved-surface glide prevents cheek hollowing), Mouth Corner Smile
  - **Jaw & Chin**: Face Slim/Wide, Jaw Width, Jaw Size, Jaw Length, Chin Forward/Back, Chin Width, Chin Height
  - **Brow & Eye**: Forehead Fullness, Brow Ridge Depth, Brow Height, Outer Eye Tilt (eyeball-safe), Temple Fullness
  - **Skin / Color**: **Seamless Whole-Body Skin Tone & Warmth** (unified face/neck/body/legs gradient shader, no neck seam) + **Real-Time 3D Eyebrow Color & Independent Brightness** (updates live in both gameplay and the Mirror)
- **Studio-Grade Deformation Smoothness**
  - Built-in **3-pass seam-aware spatial Laplacian smoothing** (preserving crisp lip and eyelid seams) + **curved facial-surface glide compensation**, keeping stacked sliders and narrow facial contours organic and cohesive with zero pinching or creases.
- **Built-In Safehouse Mirror Salon & Makeup Unlock**
  - Unlocks all story-mode Barber hairstyles, hair colors, and full makeup looks directly inside the safehouse bathroom mirror—100% free with zero cash or BuckMe bank interaction.
  - Full **save/reload persistence**, **hat & outfit makeup retention**, and **strict Lucia/Jason isolation**.
- **Zero FPS Overhead & Zero Stutter**
  - Does not hook DX12/Vulkan rendering. Vertex recalculation + smoothing (`< 0.5 ms` for 8,983 vertices) only runs when dragging a slider or when Lucia's appearance reloads—zero background threads or ped-pool scans during normal gameplay.
- **Modern Bilingual Overlay + Full Gamepad Support**
  - Toggle anytime with **`F6`** (keyboard) or **`RB + D-Pad Down`** (Xbox/XInput controller), with one-click **`EN / 中文`** switch in the title bar.
  - Full 2D grid gamepad navigation with 4-layer input blocking (`XInput`, `XInputEx`, `RawInput HID`, and GTA VI `PAD::` natives)—while keeping the **Right Stick** free to rotate the camera.
  - **3 Persistent Save Slots (`Slot 1 / 2 / 3`)**: Live slider edits are preview-only until you click **Save & Lock Current Slot**; closing the panel without saving automatically reverts unsaved edits.

---

## 📦 Installation

### 1. Core Sculptor Mod (Required)
1. Download the latest `LuciaFaceSculpt-v*.zip` from [Releases](../../releases).
2. Extract **`LuciaFaceSculpt.dll`** into your mods folder:
   ```text
   # VODKA
   <your-vodka-folder>\mods\LuciaFaceSculpt.dll

   # LMB (larp-more-better)
   <your-lmb-folder>\mods\LuciaFaceSculpt.dll
   ```
3. Launch the game in **Borderless Windowed** mode (recommended so the floating overlay displays cleanly on top of the game).
4. Once Lucia is loaded in-game, press **`F6`** or **`RB + D-Pad Down`** to open the sculptor.

---

### 2. Optional: Complete Lara Croft 3D Face Morph & 2K Baked Skin Pack (`optional/lara-croft`)

Included in the repo (`optional/lara-croft/`) and the `LaraCroft-FacePack-v*.zip` release attachment, this optional pack transforms Lucia's 3D facial proportions and facial skin into a **Lara Croft (Tomb Raider)** look while preserving **100% of Lucia's native 8,983-vertex topology, micro-expressions, lip-sync, cutscenes, and Mirror hairstyles/makeup**:

- **`lara_croft.face` (215 KB)**: Smooth symmetric 3D head morph fitted to Lucia's LOD0 head mesh—drop into `mods/` and blend live (`0% ~ 120%`).
- **`lara-croft-skin/` (`vicerpf` 2K-baked skin pack)**: 3D-projected Lara 2K skin albedo (fine pores, subtle freckles, rosy blush, lip contour) and tangent-space normal map baked onto Lucia's native head UV with painted brows/eye-socket artifacts cleaned and seamless neck tone matching.

#### How to Use
1. **Install the 3D Face Morph**: Copy `lara_croft.face` into your `mods\` folder next to `LuciaFaceSculpt.dll`:
   ```text
   <your-vodka-or-lmb-folder>\mods\lara_croft.face
   ```
2. **Install the 2K Baked Skin (Recommended)**: Install `lara-croft-skin` with [vicerpf](https://github.com/vicerpf/vicerpf):
   ```powershell
   # VODKA
   vicerpf.exe --layer vodka mod install "<path-to>\optional\lara-croft\lara-croft-skin" "<your-gta6-game-folder>" --mods "<your-vodka-folder>\mods"

   # LMB
   vicerpf.exe --layer larp mod install "<path-to>\optional\lara-croft\lara-croft-skin" "<your-gta6-game-folder>" --mods "<your-lmb-folder>\mods"
   ```
3. **Enable & Tune In-Game**:
   - Press **`F6`** (or **`RB + D-Pad Down`**) to open the sculptor;
   - On Tab 1 (**Cheeks**), drag **`Custom Face Morph (*.face)`** at the top to **`80% ~ 100%`**;
   - On Tab 6 (**Skin / Color**), optionally lower **`Whole-Body Skin Tone`** (around **`-30% ~ -50%`**) to lighten face and body together seamlessly;
   - Click **Save & Lock Current Slot** to persist your look.

> **Custom `*.face` Support**: You can drop any compatible `LFSM`-format `.face` file into `mods/` (`LuciaCustomFace.face` takes priority; otherwise the first `*.face` file found is loaded automatically).

> **Tested Build**: GTA VI VODKA / LMB (`1.0.2.1`, `SizeOfImage = 184995840`, `TimeDateStamp = 0x6AF783D4`). Other versions may require minor offset/signature updates using the open-source code.

---

## 🎮 Controls

### Gamepad (Xbox / XInput)
| Input | Action |
| :--- | :--- |
| **`RB + D-Pad Down`** | Open / Hide overlay |
| **`D-Pad / Left Stick`** | Navigate all buttons & sliders (`Left/Right` adjusts value on slider rows, hold to repeat) |
| **`LB / RB`** | Quick switch category tabs |
| **`A`** | Confirm focused button (Tabs, Language, Slots, Save, Restore, Rescan) |
| **`X`** | Reset focused slider to `0` |
| **`Right Stick`** | Rotate in-game camera while sculpting |

### Keyboard & Mouse
| Input | Action |
| :--- | :--- |
| **`F6`** | Open / Hide overlay |
| **Drag Header** | Move overlay window |
| **Drag Track / Click `−` `+`** | Adjust slider smoothly or step by `1%` / `0.2mm` (hold `−`/`+` to repeat) |

---

## 🛠️ Building from Source

Requires **MinGW-w64** (`x86_64-w64-mingw32-gcc` / `g++`, e.g. [w64devkit](https://github.com/skeeto/w64devkit)) and PowerShell. MinHook is vendored in `third_party/minhook/`.

```powershell
.\build.ps1 -Version "v1.2.6"
```

Outputs:
- `dist\LuciaFaceSculpt.dll`
- `dist\LuciaFaceSculpt-v1.2.6.zip`

Pushing a Git tag matching `v*` automatically triggers `.github/workflows/build-release.yml` to build and publish a GitHub Release using `RELEASE_NOTES.md`.

---

## 🙏 Credits & Acknowledgments

- **[Modmee/modmee-character-editor](https://github.com/Modmee/modmee-character-editor)** (GPL-3.0) — Research and documentation of GTA VI 1.0.2.1's LOD0 head mesh layout (`0x4042` vertex stream), whole-body skin LUT shader presets, strand hair color tables, and VODKA GPU vertex-range refresh mechanism.
- **[TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook)** (BSD-2-Clause) — Minimalistic x86/x64 API hooking library.
- **MDUtsho (Sketchfab)** — The optional `optional/lara-croft/` 3D face morph and 2K-baked skin textures are derived from *"Lara croft"* on Sketchfab under **CC Attribution (CC-BY 4.0)**.

---

## 📄 License

This project's source code is licensed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE) for details.
