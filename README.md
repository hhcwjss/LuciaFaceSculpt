# Lucia 3D Face Sculptor (`LuciaFaceSculpt`)

<p align="center">
  <b>English</b> | <a href="README.zh-CN.md">简体中文</a>
</p>

<p align="center">
  <img src="docs/preview.png" alt="Lucia 3D Face Sculptor UI" width="560" />
</p>

A lightweight, **standalone real-time 3D face sculpting mod** built for the **GTA VI VODKA** version. It lets you sculpt Lucia's 3D head mesh in real time and permanently lock your preferred facial proportions—without affecting her body physique, facial animations, or save files. If it doesn't work on other game/runner versions, you can easily ask AI to adapt the offsets/signatures from the included source code.

---

## ✨ Features

- **Real-Time 3D Head Mesh Sculpting & Appearance (33 Sliders across 6 Categories)**
  - **Cheeks**: Cheek Fullness (fills hollow cheeks when lean/fit), Nasolabial Fill, Apple Cheeks, Cheekbones Out/In, Cheekbone Height
  - **Nose**: **3D Spherical Nose Tip Size**, Nostril Width, Nose Length, Nose Tip Height, Nose Bridge Height, Nose Bridge Width
  - **Lips**: Mouth Forward/Back (reduces mouth protrusion), Lip Fullness, Upper Lip, Lower Lip, Mouth Width, Mouth Corner Smile
  - **Jaw & Chin**: Face Slim/Wide, Jaw Width, Jaw Size, Jaw Length, Chin Forward/Back, Chin Width, Chin Height
  - **Brow & Eye**: Forehead Fullness, Brow Ridge Depth, Brow Height, Outer Eye Tilt (eyeball-safe), Temple Fullness
  - **Skin / Color**: **Seamless Whole-Body Skin Tone & Warmth** (unified face/neck/body/legs gradient shader, no neck seam) + **Real-Time 3D Eyebrow Color & Independent Brightness** (updates live in both gameplay and the Mirror)
- **Built-In Safehouse Mirror Salon & Makeup Unlock**
  - Unlocks all story-mode Barber hairstyles, hair colors, and full makeup looks directly inside the safehouse bathroom mirror—no need to drive to a salon.
  - Properly equips selected makeup onto Lucia and persists it to her stored outfit, with a crisp confirmation sound cue and main-menu revert protection.
- **100% Standalone & Save-Safe**
  - Drop a single `LuciaFaceSculpt.dll` into `vodka\mods\`—no RPF conflicts, no save file modifications.
  - Preserves all vanilla facial expressions, speech animations, and body fitness/weight mechanics.
- **Zero FPS Overhead & Zero Stutter**
  - Does not hook DX12/Vulkan rendering. Vertex recalculation (~0.5 ms for 8,983 vertices) and skin/brow updates only run when you drag a slider or when Lucia's appearance reloads—no periodic ped-pool scans or background GPU rebuilds during normal gameplay.
- **Modern Bilingual Overlay + Full Gamepad Support**
  - Toggle anytime with **`F6`** (keyboard) or **`RB + D-Pad Down`** (Xbox/XInput controller).
  - One-click **`EN / 中文`** UI switch in the title bar.
  - Full 2D grid gamepad navigation across all buttons and sliders, with multi-layer input blocking (`XInput`, `XInputEx`, `RawInput HID`, and GTA VI `PAD::` natives) so menu navigation never leaks into the game—while keeping the **Right Stick** free to rotate the camera.
  - **3 Persistent Save Slots (`Slot 1 / 2 / 3`)** stored in `LuciaFaceSculpt.ini`, automatically re-applied across game restarts, save loads, and gym weight changes.

---

## 📦 Installation

1. Download the latest `LuciaFaceSculpt-v*.zip` from [Releases](../../releases).
2. Extract **`LuciaFaceSculpt.dll`** into your VODKA mods folder:
   ```text
   <your-vodka-folder>\mods\LuciaFaceSculpt.dll
   ```
3. Launch the game in **Borderless Windowed** mode (recommended so the floating overlay displays cleanly on top of the game).
4. Once Lucia is loaded in-game, press **`F6`** or **`RB + D-Pad Down`** to open the sculptor.

### Optional: Clean Bare Skin Texture Pack (`optional/lucia-clean-skin`)
Included in the release ZIP and repo (`optional/lucia-clean-skin/`), this lightweight `vicerpf` texture package cleans up Lucia's base face texture while **keeping her exact vanilla skin tone and seamless neck transition** (so you have full control via Tab 6's whole-body skin tone sliders, and all Mirror makeup layers cleanly on top):
- Removes baked blemishes/moles, under-eye dark circles, nose-side & nasolabial dark shadows (via high/low frequency separation preserving fine skin pores)
- Removes vanilla smoky eyeshadow (leaving only a subtle thin natural upper lashline)
- Smooths nasolabial fold normal map

Install with [vicerpf](https://github.com/vicerpf/vicerpf) (`--layer vodka`):
```powershell
vicerpf.exe --layer vodka mod install "<path-to>\optional\lucia-clean-skin" "<your-gta6-game-folder>" --mods "<your-vodka-folder>\mods"
```

> **Tested Build**: GTA VI VODKA version (`1.0.2.1`, `SizeOfImage = 184995840`, `TimeDateStamp = 0x6AF783D4`). Other versions may require minor offset/signature updates using the open-source code (easily adjustable with AI).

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
.\build.ps1 -Version "v1.0.0"
```

Outputs:
- `dist\LuciaFaceSculpt.dll`
- `dist\LuciaFaceSculpt-v1.0.0.zip`

Pushing a Git tag matching `v*` (e.g. `git tag v1.0.0 && git push origin v1.0.0`) automatically triggers the GitHub Actions workflow (`.github/workflows/build-release.yml`) to build and publish a GitHub Release.

---

## 🙏 Credits & Acknowledgments

- **[Modmee/modmee-character-editor](https://github.com/Modmee/modmee-character-editor)** (GPL-3.0) — Research and documentation of GTA VI 1.0.2.1's LOD0 head mesh layout (`0x4042` vertex stream), whole-body skin LUT shader presets, strand hair color tables, and VODKA GPU vertex-range refresh mechanism.
- **[TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook)** (BSD-2-Clause) — Minimalistic x86/x64 API hooking library.

---

## 📄 License

This project is licensed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE) for details.
