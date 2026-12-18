## 🆕 v1.2.2 更新内容 / What's New

### 简体中文
- **全启动器通用显存刷新自动识别（VODKA / LMB / LARP / Zen5 通用）**：
  - 新增 `LarpMoreBetter (LMB 0.7.0)` 显存刷新回调签名，并加入**通用自动探测机制**——通过运行时验证 `kRvaWinA / kRvaWinSize / kRvaWinB` 窗口地址自动定位任意启动器的 GPU 顶点刷新函数。
  - 以后无论更新到新版 **VODKA、LMB、LARP 还是 Zen5 专用版**，只要游戏仍是 `1.0.2.1`，都**不再需要手动适配签名**，直接拷贝 `LuciaFaceSculpt.dll` 即插即用！
- **包含 v1.2.1 全部特性**：单文件整合 `LuciaFaceSculpt.dll`（29 项 3D 捏脸 + 全身无断层渐变肤色 + 3D 眉毛实时变色/明暗 + 内置安全屋镜子全解锁 + 平时游玩零卡顿）+ 可选纯净无瑕原皮贴图包 `optional/lucia-clean-skin`。

---

### English
- **Universal Auto-Discovery for GPU Vertex Refresh (VODKA / LMB / LARP / Zen5)**:
  - Added `LarpMoreBetter (LMB 0.7.0)` callback support plus a **universal runtime auto-discovery fallback** that locates the runner's GPU vertex refresh function automatically by validating the live `kRvaWinA / kRvaWinSize / kRvaWinB` window globals.
  - Future runner updates (VODKA, LMB, LARP, Zen5 builds, etc.) on GTA VI `1.0.2.1` work **out of the box** without manual signature updates!
- **Includes everything from v1.2.1**: All-in-one `LuciaFaceSculpt.dll` + optional `optional/lucia-clean-skin` `vicerpf` texture pack.
