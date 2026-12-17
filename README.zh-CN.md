# 露西亚 3D 全点位捏脸系统 (`LuciaFaceSculpt`)

<p align="center">
  <a href="README.md">English</a> | <b>简体中文</b>
</p>

<p align="center">
  <img src="docs/preview.jpg" alt="露西亚 3D 全点位捏脸系统界面预览" width="560" />
</p>

一款专为 **GTA VI（Xbox Series `1.0.2.1` + VODKA）** 打造的**极简独立 3D 面部实时捏脸模组（无需安装 VISE）**。支持在游戏内实时微调露西亚的 3D 头部网格并永久锁死，**不影响健身身材、保留全部原版面部表情动画、不修改存档、零帧数损耗**。

---

## ✨ 核心特性

- **29 项 3D 头部网格实时精修（5 大部位分页）**
  - **脸颊颧骨**：脸颊丰满度（完美解决健身瘦下来后的两颊凹陷）、鼻唇沟/嘴角两侧饱满、苹果肌饱满度、颧骨外扩/内收、颧骨高度
  - **鼻子精修**：**鼻头大小（3D 球面整体缩放，解决只缩鼻翼不缩鼻头的问题）**、鼻翼宽度、鼻长/前翘、鼻尖高度、鼻梁/山根挺度、鼻梁粗细
  - **嘴唇嘴型**：嘴部前突/内收（收嘴突）、嘴唇整体厚薄、上唇/下唇独立调节、嘴巴宽度、嘴角微笑上扬
  - **下颌下巴**：整体脸型宽窄（瓜子脸/圆脸）、下颌宽度（收方腮）、下颌大小、下颌长度、下巴前后、下巴宽度、下巴高度
  - **眉眼额头**：额头饱满度、眉骨立体度、眉弓高度、眼尾/眉尾上扬（避开眼球绝不穿模）、太阳穴饱满度
- **纯独立运行 · 零冲突 · 不碰存档**
  - 只需将单个 `LuciaFaceSculpt.dll` 放进 `vodka\mods\` 目录，不依赖 VISE，不与其他 RPF 模组冲突，不修改存档文件。
  - 原版说话、眨眼、笑等面部表情动画 100% 保留。
- **零性能损耗**
  - 不 Hook 游戏 DX12/Vulkan 渲染管线；仅在拖动滑条或读档重新加载头部时计算一次（8,983 个顶点耗时不到 0.5 毫秒）并直刷显存，平时游玩 0 掉帧。
- **高分屏暗黑美化界面 + 中英双语 + 完整手柄适配**
  - 支持键盘 **`F6`** 或手柄 **`RB + 十字键下`** 随时呼出/隐藏。
  - 标题栏一键 **`EN / 中文`** 实时切换界面语言。
  - **全界面 2D 网格手柄导航**，内置四层防透传拦截（`XInput` / `XInputEx` / `RawInput HID` / 游戏 `PAD::` 原生输入），打开面板时绝不误触背后的游戏菜单；同时**保留右摇杆**可随时转动镜头看侧脸。
  - **3 套独立方案槽位（方案 1 / 2 / 3）**，支持一键保存锁死、随时切换对比、手动恢复当前方案已存数值、二次确认恢复全部原版。

---

## 📦 安装方法

1. 前往 [Releases](../../releases) 下载最新版的 `LuciaFaceSculpt-v*.zip`。
2. 解压并将其中的 **`LuciaFaceSculpt.dll`** 复制到你的 VODKA 模组目录：
   ```text
   <你的 VODKA 目录>\mods\LuciaFaceSculpt.dll
   ```
3. 建议使用**无边框窗口模式**启动游戏（以便半透明浮窗正常置顶显示在游戏画面上方）。
4. 进游戏读档看到露西亚后，按 **`F6`** 或手柄 **`RB + 十字键下`** 即可呼出捏脸系统。

> **适配版本**：GTA VI Xbox Series `1.0.2.1`（`SizeOfImage = 184995840`，`TimeDateStamp = 0x6AF783D4`）+ VODKA。

---

## 🎮 操作说明

### 手柄操作（Xbox / XInput）
| 按键 | 功能 |
| :--- | :--- |
| **`RB + 十字键下`** | 开启 / 隐藏捏脸面板 |
| **`十字键 / 左摇杆`** | 全界面上下左右移动焦点；焦点在滑条上时，**左右键**为精细微调（支持长按连发） |
| **`LB / RB`** | 快捷切换 5 个部位分页 |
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
.\build.ps1 -Version "v1.0.0"
```

编译产物位于 `dist\` 目录：
- `dist\LuciaFaceSculpt.dll`
- `dist\LuciaFaceSculpt-v1.0.0.zip`

本项目已配置 GitHub Actions 自动编译发布流（`.github/workflows/build-release.yml`），只要推送 `v*` 标签（如 `git tag v1.0.0 && git push origin v1.0.0`），GitHub 会自动编译 DLL 并发布 Release 压缩包。

---

## 🙏 致谢

- **[Modmee/modmee-character-editor](https://github.com/Modmee/modmee-character-editor)**（GPL-3.0）—— 感谢其对 GTA VI 1.0.2.1 LOD0 头部网格内存结构（`0x4042` 顶点流编码）与 VODKA 显存顶点刷新机制的开源研究。
- **[TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook)**（BSD-2-Clause）—— 轻量级 x86/x64 API Hook 库。

---

## 📄 开源协议

本项目基于 **GNU General Public License v3.0 (GPL-3.0)** 开源，详见 [LICENSE](LICENSE)。
