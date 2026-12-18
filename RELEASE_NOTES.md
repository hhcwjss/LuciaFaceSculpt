## 🆕 v1.2.0 更新内容 / What's New

### 简体中文
- **整合安全屋镜子全解锁（All-in-One 单文件）**：将原独立 `MirrorUnlock.dll` 完整融合进 `LuciaFaceSculpt.dll`，现在只需单个 DLL 即可同时使用捏脸 + 镜子全解锁全部美容院发型、发色与妆容（含应用提示音与主菜单防回退保护，且打开 F6 捏脸面板时不会误触镜子应用）。
- **新增第 6 页「肤色眉色」**：
  - **全身无断层渐变肤色深浅 / 冷暖**：头部、脖子、躯干、四肢同步着色器渐变，无脖颈色差。
  - **3D 眉毛实时变色与独立明暗调节**：支持在「原版色」下独立调暗/调浅，也支持任意色相实时着色。
- **镜子内实时预览同步**：遍历露西亚实体池，在安全屋镜子内拖动肤色与眉色滑条即可实时看到变化，无需退出镜子。
- **平时游玩零卡顿优化**：移除平时跑图期间的定时角色池扫描与后台皮肤贴图重建，关掉面板后真正 0 帧数损耗。

---

### English
- **All-in-One Integration (Built-In Safehouse Mirror Unlock)**: Merged the standalone `MirrorUnlock` module into `LuciaFaceSculpt.dll`. One single DLL now unlocks all story-mode Barber hairstyles, hair colors, and full makeup looks inside the safehouse bathroom mirror (with confirmation sound cue, main-menu revert blocker, and F6 overlay isolation).
- **New Tab 6 — Skin & Eyebrow Color**:
  - **Seamless Whole-Body Skin Tone & Warmth**: Unified LUT shader gradient across face, neck, upper body, and legs with zero neck seam.
  - **Real-Time 3D Eyebrow Color & Independent Brightness**: Adjust eyebrow brightness even when hue is set to Original, or tint to any 1°–360° color.
- **Live Mirror Preview Sync**: Synchronizes skin tone and eyebrow color live onto the Mirror/Salon preview ped as well as the player ped.
- **Zero-Stutter Gameplay Optimization**: Eliminated periodic background ped-pool scans and skin texture rebuilds during normal gameplay for zero FPS overhead.

---

### 📦 安装 / Installation
将压缩包内的 `LuciaFaceSculpt.dll` 复制到 `<VODKA目录>\mods\` 即可（如果之前装过旧版独立的 `MirrorUnlock.dll`，请先删除以免重复挂钩）。
Extract `LuciaFaceSculpt.dll` into `<your-vodka-folder>\mods\` (remove any older standalone `MirrorUnlock.dll` to avoid duplicate hooks).
