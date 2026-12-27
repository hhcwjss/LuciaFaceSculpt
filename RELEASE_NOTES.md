## 🆕 v1.3.0 更新说明 / Release Notes

### 简体中文
- **全免 `vicerpf` 单文件脸模 + 2K 表皮热切换（`LFSM` v2）**：
  - 脸模下拉框支持扫描 `mods\LuciaFaceSculpt\face\` 目录内全部 `*.face` 文件，支持键鼠点击与手柄 `A`/`↑↓` 下拉秒切，**一个 `.face` 文件同时打包 3D 脸型与 2K 烘焙表皮（颜色 + 法线）**，游戏内直接通过 D3D12 贴图上传实时热切换（含 `vanilla_lucia.skin` 一键秒切回露西亚原皮）。
  - 压缩包已按 `LuciaFaceSculpt.dll` + `LuciaFaceSculpt\`（含 `face\` 子目录）统一目录打包，内置 **`ellie_tlou2.face`** 与 **`lara_croft.face`**，解压即用，完全无需 `vicerpf` 打补丁。
- **新增 360° 实时自定义眼瞳 + 眼瞳明暗调节（`lucia_eyes.bin`）**：
  - 内置纯净原版眼白（无发黑/血丝杂纹）+ **美末 2 艾莉同款 2K 眼瞳** + **冰晶蓝 / 冷雾灰** + **360° 全色相实时合成（内置硬件规格 BC7 Mode 6 编码器，耗时 `< 0.8 ms`）** + 独立眼瞳明暗滑条。
- **新增全 12 款女性 3D 眉毛零延迟实时切换**：
  - 支持游戏内全部 12 款女性 3D 眉毛（含多种平眉、圆眉、挑眉）在面板内预缓存后 **0 ms 纯同步实时切换**（主角与镜子双同步），关闭面板自动释放多余缓存，保存时自动持久化并在重新照镜子/换装时保持一致。
- **新增「嘴角缝隙」独立精调滑条**：
  - 位于「嘴唇嘴型」分页，精准作用于嘴角两侧暗缝区域（负值淡化收短、正值自然拉宽），完全不影响嘴唇中部形态，也不会拉扯两颊产生凹陷。
- **支持自定义开关面板快捷键（键盘 + 手柄组合键）**：
  - 点击面板右上角 **`F6 / RB+↓`** 按钮可直接游戏内改键（按键盘键改键盘热键，或同时按两个手柄键改手柄组合），也可在 `mods\LuciaFaceSculpt\LuciaFaceSculpt.ini` 中手动配置 `ToggleKey` 和 `ToggleGamepad`，避免与其他 Mod 键位冲突。
- **D3D12 显存贴图安全生命周期接管**：
  - 彻底修复游戏流式卸载/重新载入露西亚贴图后，不保存关闭面板或切皮/换瞳可能触发 D3D12 崩溃的问题；贴图被游戏换新时自动安全释放并重新捕获套用。

---

### English
- **Zero-`vicerpf` Single-File Face + 2K Skin Hot-Swapping (`LFSM` v2)**:
  - Added a real clickable & gamepad-navigable dropdown in Tab 1 (**Cheeks**) that scans all `*.face` files in `mods\LuciaFaceSculpt\face\`. Each v2 `.face` file bundles both the 3D head morph and 2K-baked skin (albedo + normal) and hot-swaps live on the GPU via D3D12 texture upload—with `vanilla_lucia.skin` for instant vanilla restore.
  - Organized cleanly into `LuciaFaceSculpt.dll` + `LuciaFaceSculpt\` (with `face\` subfolder containing **`ellie_tlou2.face`** and **`lara_croft.face`**)—just extract to `mods/` and play, zero `vicerpf` patching required.
- **Live 360° Custom Eye Iris & Brightness (`lucia_eyes.bin`)**:
  - Preserves 100% bit-exact clean vanilla sclera (zero dark eye-white artifacts) with **TLOU2 Ellie's 2K eye**, **Ice Blue**, **Silver Grey**, **full 360° live custom iris hue** (built-in C++ BC7 Mode 6 encoder, `< 0.8 ms`), and an independent Eye Brightness slider.
- **All 12 Female 3D Eyebrows — Zero-Delay Pre-Cached Live Switching**:
  - Pre-caches all 12 female 3D eyebrow styles in GTA VI on Tab 6 for **0 ms synchronous switching** on both gameplay Lucia and the Mirror clone, automatically releases unused cached collections on panel close, and pins your saved eyebrow across Mirror re-entry and outfit swaps.
- **Targeted Mouth-Corner Slit Slider**:
  - Added to Tab 3 (**Lips**): adjusts the recessed mouth-corner slit cleanly (`-50%` softens/shortens, `+50%` extends along the facial arc) with zero central-lip distortion and zero cheek pinching.
- **Customizable Panel Toggle Hotkeys (Keyboard + Gamepad Combo)**:
  - Click the top-right **`F6 / RB+↓`** button inside the overlay to rebind on the fly (any keyboard key or 2-button gamepad combo), or edit `ToggleKey` / `ToggleGamepad` in `mods\LuciaFaceSculpt\LuciaFaceSculpt.ini` to avoid conflicts with other mods.
- **Safe D3D12 Texture Lifetime Management**:
  - Fixed GPU use-after-free crashes when GTA VI streams out and reloads Lucia's face/eye textures during gameplay or unsaved panel reverts; automatically drops streamed-out resources and re-captures fresh ones cleanly.
