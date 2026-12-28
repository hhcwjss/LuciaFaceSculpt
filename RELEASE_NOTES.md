## 🆕 v1.3.1 更新说明 / Release Notes

### 简体中文
- **下面部/口周整体前后收放 + 口腔 3D 牙齿同步后移**：
  - 自动锁定游戏显存中的露西亚 3D 牙齿与牙龈网格（`LOD0` 3,628 顶点 + `LOD1` 1,359 顶点），在调整 **`下面部/口周整体前后 (含牙齿)`** 与 **`嘴唇凸度微调 (含牙齿同步)`** 时同步平移口腔牙齿模型，彻底消除收嘴突时穿出牙齿的问题；同时去掉鼻翼挖孔，整块下面部平顺统一收放，鼻翼两侧绝不凹陷。
- **鼻子精修全面升级（锥形隔离蒙版，绝不拉扯眼睛）**：
  - 新增 **`鼻子整体前后 (平顺收放)`**、**`鼻子整体上下 (鼻位高低)`** 与 **`鼻梁弧度 (负微翘/正驼峰)`** 三项精细滑条，同时为缩短鼻尖加入中下段鼻梁平滑联动（不再顶出折角）。
  - 采用上窄下宽的锥形鼻子蒙版 + 眼眶/内眼角零权重保护，只平滑微调鼻子本身，绝不牵连拉伸眼睛与眼角。
- **修复镜子内打开面板时右摇杆被屏蔽**：
  - 打开捏脸面板时，在保持所有按键、扳机与左摇杆 100% 防穿透拦截的前提下，放行右摇杆模拟轴，现在照镜子捏脸时也能随时用右摇杆自由转脸看正侧脸。
- **修复退出镜子拉远镜头后皮肤偶发闪烁 / 跳回问题**：
  - D3D12 热换肤引擎新增 **`512×512` 远景 LOD 贴图同步捕获与上传**（与 `1024×1024` 近景贴图同时更新），退出镜子、拉远镜头或跑图切换 LOD 时皮肤始终稳定锁定。
- **精修内置 `lara_croft.face` & `ellie_tlou2.face` 鼻孔贴图对齐**：
  - 以露西亚原版鼻孔 UV 为基准重新对齐鼻孔阴影，彻底消除仰视角度下鼻孔外缘的黑斑错位问题，并已同步更新 [`docs/custom-face-guide/`](docs/custom-face-guide/README.zh-CN.md) 制作教程。

---

### English
- **Unified Lower-Face / Mouth Retraction + Synchronized 3D Teeth Mesh Shift**:
  - Automatically locates Lucia's 3D teeth & gums meshes in GPU memory (`LOD0` 3,628 verts + `LOD1` 1,359 verts) and translates them in lockstep with **`Lower Face + Teeth Depth`** and **`Lip Protrusion (Smooth)`**—completely eliminating teeth clipping while keeping the paranasal/cheek area smooth and dent-free.
- **Upgraded Nose Sculpting (Tapered Eye-Safe Mask)**:
  - Added **`Whole Nose Forward/Back`**, **`Whole Nose Height`**, and **`Nose Bridge Arch`** (smooth mid-dorsum hump/scoop control), plus smooth bridge follow-through when shortening the nose tip.
  - Uses a tapered nose pyramid mask with strict inner-eye-corner zero-weight exclusion so eyes and eyelids never stretch.
- **Fixed Right-Stick Camera Rotation in Mirror**:
  - Allows the Right Stick analog axes through when deflected while keeping all buttons, triggers, and Left Stick 100% blocked from the Mirror menu behind the overlay.
- **Multi-LOD (`1024×1024` + `512×512`) Live Skin Sync**:
  - Captures and updates both close-up `1024×1024` and distance `512×512` Lucia face textures simultaneously via D3D12, eliminating skin flickering after exiting the Mirror.
- **Pixel-Aligned Nostril Shading on Bundled `.face` Packs**:
  - Re-aligned nostril shading on `lara_croft.face` and `ellie_tlou2.face` to Lucia's exact nostril cavity UV (removing dark outer-rim smudges) and documented the technique in [`docs/custom-face-guide/`](docs/custom-face-guide/README.md).
