# Optional: Lara Croft 3D Face Morph & 2K Baked Skin Pack

将露西亚的 3D 脸型与表皮融合为 **古墓丽影·劳拉** 风格，同时 **100% 保留露西亚原版 8,983 顶点拓扑、所有原生微表情、口型动画、过场动画与镜子发型/妆容**。

Transforms Lucia's 3D facial structure and facial skin into a **Lara Croft (Tomb Raider)** look while preserving **100% of Lucia's native 8,983-vertex topology, micro-expressions, lip-sync, cutscenes, and Mirror hairstyles/makeup**.

---

## 📦 包含文件 / Contents
1. **`lara_croft.face`**（215 KB）：3D 脸部顶点偏移模（放进 `mods\` 即生效，在面板滑条实时融合 `0% ~ 120%`）。
2. **`lara-croft-skin/`**：从 2K 劳拉模型精确 3D 曲面烘焙到露西亚 UV 的表皮颜色贴图 + 切线空间法线贴图（已去除画死眉毛与眼窝杂色，并做颈部零接缝匹配，可选通过 `vicerpf` 安装）。

---

## 🛠️ 安装方法 / Installation

### 1. 安装 3D 脸模（必选 / Required for 3D shape）
将 **`lara_croft.face`** 复制到你的 `mods` 目录（与 `LuciaFaceSculpt.dll` 同目录）：
```text
<your-vodka-or-lmb-folder>\mods\lara_croft.face
```
进游戏按 **`F6`**（或手柄 **`RB + ↓`**），在第一页「脸颊颧骨」最上方拉动 **`自定义脸模融合 (*.face)`** 到 **`80% ~ 100%`** 即可。

### 2. 安装劳拉 2K 烘焙表皮贴图（可选，强烈推荐 / Optional, Highly Recommended）
使用 [vicerpf](https://github.com/vicerpf/vicerpf) 安装 `lara-croft-skin` 文件夹（如使用 `lmb` 请把 `--mods` 路径改为你的 `lmb\mods`）：
```powershell
vicerpf.exe --layer vodka mod install "<path-to>\lara-croft-skin" "<your-gta6-game-folder>" --mods "<your-vodka-folder>\mods"
```
> 提示：表皮外圈已无缝匹配露西亚原版颈部肤色；在捏脸面板「肤色眉色」页将 **`全身肤色深浅`** 往负值调（约 `-30% ~ -50%`），即可让脸部与全身无色差同步变白。

---

## 📜 版权署名 / Credits & License
- 3D head reference & 2K skin textures derived from **"Lara croft"** by **MDUtsho** on Sketchfab, licensed under **CC Attribution (CC-BY 4.0)**.
