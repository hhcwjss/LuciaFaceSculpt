## 🆕 v1.2.6 更新说明 / Release Notes

### 简体中文
- **修复嘴唇调薄干瘪起皱**：嘴唇厚薄（整体/上唇/下唇）改为围绕嘴缝中心的等比例缩放，彻底消除调到最低时顶点交叉折叠与干瘪起皱问题。
- **修复抬高鼻头出现鼻孔暗影**：扩大鼻头高度/鼻尖长度/鼻头缩小/鼻翼宽度的前后深度覆盖范围，抬高鼻头时整个鼻孔内腔同步上移，不再拉扯出内部暗影。
- **修复缩小宽度导致两侧凹陷（“嗦嘴”）与不协调**：为**嘴巴宽度、鼻翼宽度、鼻头大小、颧骨宽窄、全脸瘦脸、下颌宽度、下巴宽度**加入沿人脸弧面的曲面滑移补偿与更柔和的过渡衰减，收窄时脸颊与颌面顺滑连贯，不再凹陷或出现断层。
- **新增 3 轮接缝感知拉普拉斯平滑**：对滑条位移场做 3 轮空间拉普拉斯平滑（自动避开嘴缝与眼睑缝），多滑条叠加过渡更自然协调；仅在拖动滑条时运行（耗时 `< 0.15 ms`），正常游玩零性能开销。
- **支持自定义 3D 脸模融合 (`*.face`) + 附带可选「劳拉完整脸模与 2K 烘焙表皮包」**：
  - 将 `.face` 脸模文件放入 `mods` 目录后，可在「脸颊颧骨」顶部滑条实时按比例融合（`0% ~ 120%`），完整保留原版微表情与口型动画。
  - 可选下载附件 **`LaraCroft-FacePack-v1.2.6.zip`**（含 `lara_croft.face` + 2K 烘焙表皮 `vicerpf` 包与安装说明；衍生自 Sketchfab 作者 MDUtsho 的 CC Attribution 作品）。

---

### English
- **Fixed lip thinning crumpling/wrinkling**: Replaced fixed-mm lip pull with proportional Z-scaling around the mouth seam so thinning lips to minimum values stays smooth and never self-folds.
- **Fixed nostril inner-wall shadow when lifting nose tip**: Extended depth falloff across the full nostril cavity so lifting or sculpting the nose tip carries the nostril interior cleanly with it.
- **Fixed cheek hollowing & uncoordinated narrowing**: Added curved-surface glide compensation and softer falloffs to Mouth Width, Nostril Width, Nose Tip Size, Cheekbone Width, Face Slim, Jaw Width, and Chin Width.
- **Added 3-pass seam-aware Laplacian delta smoothing**: Smooths stacked slider displacements across all 8,983 vertices (preserving crisp lip/eyelid seams) in `< 0.15 ms` on slider drag only — zero gameplay overhead.
- **Added custom 3D face morph (`*.face`) support + Optional Complete Lara Croft Face Pack**:
  - Drop any compatible `.face` file into `mods/` and blend it smoothly (`0% ~ 120%`) while preserving all vanilla micro-expressions.
  - Optional attachment **`LaraCroft-FacePack-v1.2.6.zip`** includes `lara_croft.face` + 2K-baked Lara skin `vicerpf` pack (derived from *"Lara croft"* by MDUtsho, CC Attribution).
