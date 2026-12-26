# 露西亚 3D 全点位捏脸系统 (`LuciaFaceSculpt`)

<p align="center">
  <a href="README.md">English</a> | <b>简体中文</b>
</p>

<p align="center">
  <img src="docs/preview.png" alt="露西亚 3D 全点位捏脸系统界面预览" width="560" />
</p>

一款基于 **GTA VI VODKA / LMB (`larp-more-better`)** 打造的极简独立 3D 面部实时捏脸模组（其他版本如无效可直接拿源码让 AI 调整偏移/签名）。支持在游戏内实时微调露西亚的 3D 头部网格、加载自定义 `*.face` 3D 脸模并永久锁死，**不影响健身身材、100% 保留原版面部微表情与口型动画、不修改存档、零帧数损耗**。

---

## ✨ 核心特性

- **34 项 3D 捏脸与外观实时精修（6 大部位分页）**
  - **脸颊颧骨**：**自定义 3D 脸模融合 (`*.face`，`0% ~ 120%`)**、脸颊丰满度（解决健身瘦下来后的两颊凹陷）、鼻唇沟/嘴角两侧饱满、苹果肌饱满度、颧骨外扩/内收、颧骨高度
  - **鼻子精修**：**鼻头大小（3D 球面整体缩放）**、鼻翼宽度、鼻长/前翘、鼻尖高度（鼻孔内腔同步上移，绝不拉出鼻孔暗影）、鼻梁/山根挺度、鼻梁粗细
  - **嘴唇嘴型**：嘴部前突/内收（收嘴突）、嘴唇整体厚薄、上唇/下唇独立调节（等比例缩放防起皱）、嘴巴宽度（曲面滑移防“嗦嘴”凹陷）、嘴角微笑上扬
  - **下颌下巴**：整体脸型宽窄（瓜子脸/圆脸）、下颌宽度（收方腮）、下颌大小、下颌长度、下巴前后、下巴宽度、下巴高度
  - **眉眼额头**：额头饱满度、眉骨立体度、眉弓高度、眼尾/眉尾上扬（避开眼球绝不穿模）、太阳穴饱满度
  - **肤色眉色**：**全身无断层渐变肤色深浅 / 冷暖**（脸部、脖子、躯干、四肢一体渐变，绝无脖颈色差）+ **3D 眉毛实时变色与独立明暗调节**（支持在安全屋镜子内实时预览生效）
- **专业级 3D 变形平滑算法**
  - 内置 **3 轮接缝感知空间拉普拉斯平滑**（自动避开上下唇缝与眼睑缝）+ **面部弧面滑移补偿**，多滑条叠加或大幅收窄宽度时面部轮廓依然自然连贯，无折痕、无凹陷、无穿插。
- **内置安全屋镜子全解锁（美容院发型 / 发色 / 全套妆容）**
  - 在安全屋浴室镜子直接免费解锁全部剧情模式美容院发型、发色与全套妆容，0 消费且完全不触碰现金与 BuckMe 银行。
  - 完整支持**存读档持久保存**、**换帽子/头饰或套装不卸妆**，以及**露西亚与杰森独立隔离**（绝不串模）。
- **零性能损耗 · 平时游玩零卡顿**
  - 不 Hook 游戏 DX12/Vulkan 渲染管线；顶点变形与平滑仅在拖动滑条那一帧执行（耗时 `< 0.5 ms`），平时跑图零后台线程、零角色池扫描、真正 0 掉帧。
- **高分屏暗黑界面 + 中英双语 + 完整手柄适配**
  - 支持键盘 **`F6`** 或手柄 **`RB + 十字键下`** 随时呼出/隐藏，标题栏一键 **`EN / 中文`** 切换。
  - **全界面 2D 网格手柄导航** + 四层防透传拦截（打开面板绝不误触背后的游戏菜单），同时**保留右摇杆**随时转视角看正侧脸。
  - **3 套独立方案槽位（方案 1 / 2 / 3）**：拖动滑条仅实时预览，点击 **【保存并永久锁死当前方案】** 才写入 `LuciaFaceSculpt.ini` 永久生效；未保存直接关闭面板会自动还原至已存方案。

---

## 📦 安装方法

### 1. 安装核心捏脸模组（必选）
1. 前往 [Releases](../../releases) 下载最新版的 `LuciaFaceSculpt-v*.zip`。
2. 解压并将其中的 **`LuciaFaceSculpt.dll`** 复制到你的模组目录：
   ```text
   # VODKA 用户
   <你的 VODKA 目录>\mods\LuciaFaceSculpt.dll

   # LMB (larp-more-better) 用户
   <你的 LMB 目录>\mods\LuciaFaceSculpt.dll
   ```
3. 建议使用**无边框窗口模式**启动游戏（以便半透明浮窗置顶显示）。
4. 进游戏看到露西亚后，按 **`F6`** 或手柄 **`RB + 十字键下`** 即可呼出捏脸系统。

---

### 2. 可选配套：劳拉 3D 脸模 + 2K 烘焙表皮完整包（`optional/lara-croft`）

仓库的 [`optional/lara-croft/`](optional/lara-croft/) 目录及 Release 附件 **`LaraCroft-FacePack-v*.zip`** 附带了完整的 **古墓丽影·劳拉** 3D 脸模与 2K 烘焙表皮贴图包，**100% 保留露西亚原版 8,983 顶点拓扑、全部原生微表情、口型、过场动画与镜子发型/妆容**：

- **`lara_croft.face`（3D 脸部顶点偏移模，215 KB）**：基于劳拉 3D 头部非刚性拟合生成的对称平滑顶点偏移，直接放入 `mods\` 目录即可在面板滑条实时调节融合度。
- **`lara-croft-skin/`（2K 烘焙表皮 `vicerpf` 贴图包）**：将劳拉 2K 颜色贴图（肤质毛孔、淡雀斑、腮红、唇形唇色）与切线空间法线贴图经 3D 曲面精确投影烘焙到露西亚原版 UV，已去除画死眉毛与眼窝杂色，并做了颈部零接缝肤色匹配。

#### 使用步骤
1. **放置 3D 脸模**：将 `lara_croft.face` 复制到与 `LuciaFaceSculpt.dll` 同级的 `mods\` 目录：
   ```text
   <你的 VODKA 或 LMB 目录>\mods\lara_croft.face
   ```
2. **安装 2K 烘焙表皮贴图（推荐，配合 3D 脸模还原度最高）**：使用 [vicerpf](https://github.com/vicerpf/vicerpf) 一键安装 `lara-croft-skin` 文件夹：
   ```powershell
   # VODKA 用户
   vicerpf.exe --layer vodka mod install "<解压路径>\optional\lara-croft\lara-croft-skin" "<GTA6游戏目录>" --mods "<VODKA目录>\mods"

   # LMB 用户
   vicerpf.exe --layer larp mod install "<解压路径>\optional\lara-croft\lara-croft-skin" "<GTA6游戏目录>" --mods "<LMB目录>\mods"
   ```
3. **进游戏启用与调色**：
   - 按 **`F6`**（或手柄 **`RB + 十字键下`**）打开面板；
   - 在第一页「脸颊颧骨」最上方将 **`自定义脸模融合 (*.face)`** 拉到 **`80% ~ 100%`**；
   - 可在「肤色眉色」页将 **`全身肤色深浅`** 往负值微调（约 **`-30% ~ -50%`**），让脸部与全身同步无色差变白；
   - 调好后点击左下角粉色的 **【保存并永久锁死当前方案】** 即可永久生效。

> **自定义扩展**：你也可以把任意符合 `LFSM` 格式的 `.face` 脸模文件放入 `mods\` 目录，程序会自动识别加载（优先加载 `LuciaCustomFace.face`，否则自动加载目录内第一个 `*.face` 文件）。

> **实测版本**：基于 GTA VI VODKA / LMB（`1.0.2.1`）开发测试；其他游戏或模拟器版本如果无效，可以直接拿本仓库源码让 AI 调整偏移/签名后重新编译。

---

## 🎮 操作说明

### 手柄操作（Xbox / XInput）
| 按键 | 功能 |
| :--- | :--- |
| **`RB + 十字键下`** | 开启 / 隐藏捏脸面板 |
| **`十字键 / 左摇杆`** | 全界面上下左右移动焦点；焦点在滑条上时，**左右键**为精细微调（支持长按连发） |
| **`LB / RB`** | 快捷切换 6 个部位分页 |
| **`A`** | 确认当前高亮按钮（分页 / 中英文 / 方案 / 保存 / 恢复 / 扫描） |
| **`X`** | 将当前选中的滑条归零 |
| **`右摇杆`** | 捏脸时自由转动游戏视角看正脸与侧脸 |

### 键鼠操作
| 按键 | 功能 |
| :--- | :--- |
| **`F6`** | 开启 / 隐藏捏脸面板 |
| **按住顶部标题栏拖动** | 自由移动面板位置 |
| **拖动滑条 / 点击 `−` `+`** | 拖动实时变形，点击 `−` `+` 按 `1%` 或 `0.2mm` 精细微调（支持长按连发） |

---

## 🛠️ 从源码编译打包

环境需求：**MinGW-w64**（`x86_64-w64-mingw32-gcc` / `g++`，推荐 [w64devkit](https://github.com/skeeto/w64devkit)）+ PowerShell。MinHook 源码已内置于 `third_party/minhook/`，开箱即编译。

```powershell
.\build.ps1 -Version "v1.2.6"
```

编译产物位于 `dist\` 目录：
- `dist\LuciaFaceSculpt.dll`
- `dist\LuciaFaceSculpt-v1.2.6.zip`

本项目已配置 GitHub Actions 自动编译发布流（`.github/workflows/build-release.yml`），只要先更新 `RELEASE_NOTES.md` 再推送 `v*` 标签，GitHub 会自动编译 DLL 并发布 Release 压缩包。

---

## 🙏 致谢

- **[Modmee/modmee-character-editor](https://github.com/Modmee/modmee-character-editor)**（GPL-3.0）—— 感谢其对 GTA VI 1.0.2.1 LOD0 头部网格内存结构（`0x4042` 顶点流编码）、全身肤色 LUT 着色器、发丝着色表与 VODKA 显存顶点刷新机制的开源研究。
- **[TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook)**（BSD-2-Clause）—— 轻量级 x86/x64 API Hook 库。
- **MDUtsho (Sketchfab)** —— 可选配套 `optional/lara-croft/` 中的 3D 脸型参考与 2K 烘焙表皮贴图衍生自其 Sketchfab 作品 *"Lara croft"*（**CC Attribution / CC-BY 4.0**）。

---

## 📄 开源协议

本项目代码基于 **GNU General Public License v3.0 (GPL-3.0)** 开源，详见 [LICENSE](LICENSE)。
