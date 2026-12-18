## 🆕 v1.2.1 更新内容 / What's New

### 简体中文
- **新增配套「露西亚纯净无瑕原皮」贴图包（`optional/lucia-clean-skin`）**：
  - **保持原版自然肤色基调**（不漂白、不画死腮红和口红），外围平滑过渡到原版脖子，与第 6 页「全身肤色深浅 / 冷暖」滑条完美配合，镜子内化任何妆均可正常叠加。
  - **高低频分离无瑕修图**：去除原皮痘印与痣、抹平眼下黑眼圈 / 鼻翼两侧暗影 / 法令纹暗带（保留细腻毛孔微纹理），并附带柔化后的法令纹法线贴图。
  - **彻底去除原版烟熏妆**：仅保留极细的自然上睫毛根部线条。
  - 同时开源了生成脚本 `tools/compose_clean_bare.py`，可直接按需微调。
- **包含 v1.2.0 全部特性**：单文件整合 `LuciaFaceSculpt.dll`（29 项 3D 捏脸 + 全身无断层渐变肤色 + 3D 眉毛实时变色/明暗 + 内置安全屋镜子美容院/妆容全解锁 + 平时游玩零卡顿优化）。

---

### English
- **Added Optional Clean Bare Skin Texture Pack (`optional/lucia-clean-skin`)**:
  - **Vanilla skin tone preserved**: Zero artificial whitening or baked lipstick/blush, with seamless smoothstep neck transition—pairs cleanly with Tab 6's whole-body skin tone sliders and all Mirror makeup looks.
  - **Frequency-separated blemish & shadow cleanup**: Removes baked moles/blemishes, under-eye dark circles, nose-side & nasolabial dark shadows while keeping natural fine skin pores, plus a smoothed nasolabial normal map.
  - **Vanilla smoky eyeshadow removed**: Leaves only a subtle thin natural upper lashline.
  - Includes the Python generator script (`tools/compose_clean_bare.py`).
- **Includes everything from v1.2.0**: All-in-one `LuciaFaceSculpt.dll` (29 3D face sculpt sliders + seamless whole-body skin tone/warmth + live 3D eyebrow color/brightness + built-in safehouse Mirror salon/makeup unlock + zero-stutter gameplay).

---

### 📦 安装 / Installation
1. **核心模组**：将 `LuciaFaceSculpt.dll` 复制到 `<VODKA目录>\mods\`（如之前装过旧版独立 `MirrorUnlock.dll` 请删除）。
2. **可选无瑕原皮**：使用 `vicerpf` 安装压缩包内的 `optional\lucia-clean-skin` 文件夹：
   ```powershell
   vicerpf.exe --layer vodka mod install "<path>\optional\lucia-clean-skin" "<GTA6目录>" --mods "<VODKA目录>\mods"
   ```
