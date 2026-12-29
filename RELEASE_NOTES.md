## 🆕 v1.4.0 更新说明 / Release Notes

### 简体中文
- **全 LOD（`1024` / `512` / `256` / `128`）零毫秒实时换肤通道（彻底根治拉远/转角/摄影模式闪皮）**：
  - 重构 D3D12 贴图热替换通道为统一的多实例资源池（12 MB 独立上传缓冲），同时覆盖 **`1024×1024`、`512×512`、`256×256`、`128×128`** 全部 4 级 Mipmap 的漫反射（BC1）与法线（BC5）贴图，并同步兼容**角色本体、安全屋镜子、摄影模式克隆体**。
  - **0 ms 即时匹配 + 自动重覆写**：GPU 写出 16 字节特征码后立刻匹配并写入目标表皮（实测 0~16 ms 完成），且对游戏流式重载复用的同一显存资源自动瞬时覆写，彻底消除拉远镜头、旋转视角、进出镜子或切换方案后多套脸皮来回闪烁的问题。
  - **眼瞳外巩膜精准签名**：改用双眼球共通的外巩膜特征码捕获，彻底解决不同视角/存档下眼瞳漏捕的问题。
  - 自动为内置 `vanilla_lucia.skin` 及 `face\` 目录下所有 `.face` 文件注册全 4 级 LOD 特征码；`.face` 文件格式与制作规范 **100% 保持兼容**（无需重新制作）。
- **纯事件驱动全 4 级 LOD 3D 头部网格 + 牙齿同步（彻底移除后台定时轮询）**：
  - 取消一切后台定时扫描循环，改为仅在**露西亚生成/重载时触发一次**（及用户拖动滑条、切换 `.face`、切槽位或手动重扫时按需执行），瞬间锁定并同步全 4 级头部网格（`LOD0`~`LOD3`）与双 LOD 牙齿，刚进游戏即 100% 完整还原所有捏脸点位，零后台开销。
  - 无需外部烘焙工具、无需占用额外磁盘空间、无需重启游戏，点击保存 **0.001 秒即时完成**。
- **修复服装与发型偶发回退为初始背心短裤的严重 Bug**：
  - 为启动时的眉毛同步加入 4.5 秒安全等待窗口，确保游戏完整加载存档服装与发型后再同步眉毛，绝不在初始过渡帧提前快照覆盖玩家当前穿搭。
  - 关闭面板时的眉毛缓存释放改为安全失效机制，彻底消除频繁切换眉毛后的偶发崩溃。

---

### English
- **0 ms All-LOD (`1024` / `512` / `256` / `128`) Multi-Instance D3D12 Skin Channel**:
  - Replaced fixed texture slots with a unified multi-instance D3D12 target pool (12 MB upload buffer) covering **all 4 mip LODs (`1024×1024`, `512×512`, `256×256`, `128×128`)** for both BC1 Albedo and BC5 Normal maps across the player ped, Safehouse Mirror, and Photo Mode clones.
  - **0 ms immediate probe matching + automatic re-apply**: matches the instant GPU readback lands (`0–16 ms`) and automatically re-applies whenever a reused GPU texture receives a fresh streaming upload—completely eliminating zoom, camera-angle, Mirror, and Photo Mode skin flickering.
  - **Outer-sclera eyeball signature**: cleanly captures both eyeballs regardless of camera angle or save state.
  - Automatically registers all 4 mip signatures for `vanilla_lucia.skin` and every `.face` pack in `face\`; **100% compatible with all existing `LFSM` v1/v2 `.face` files**.
- **Pure Event-Driven All-LOD 3D Head & Teeth Engine (Zero Periodic Polling)**:
  - Eliminated all background periodic scanning loops. Head (`LOD0–LOD3`) and dual-LOD teeth patching now triggers **once on Lucia spawn** and on demand when editing sliders, switching `.face` packs, or changing slots—applying every sculpt point immediately on load with zero idle overhead and instant saving (zero external baking or game restarts).
- **Fixed Outfit & Hairstyle Resetting to Initial Tank-Top/Shorts**:
  - Added a 4.5 s boot safety delay before startup eyebrow sync so the player's saved outfit and hairstyle finish loading first and are never overwritten by the initial boot ped state.
  - Replaced bulk outfit-collection GC on panel close with safe cache invalidation, preventing crashes during rapid eyebrow switching.
