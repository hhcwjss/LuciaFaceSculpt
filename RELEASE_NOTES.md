## 🆕 v1.2.3 更新说明 / Release Notes

### 简体中文
- **彻底修复「BuckMe（元交）账户被冻结 / 余额归零」严重 Bug**：
  - 全部解锁与屏蔽钩子改为严格白名单隔离，**仅对安全屋镜子里的发型、发色、妆容生效**，绝不触碰任何剧情解锁标记、BuckMe 银行状态或其他系统（注：若旧存档已被旧版触发冻结，请读取冻结前的干净存档）。
- **严格仅在安全屋镜子内生效，零影响美容院**：
  - 打开真实美容院 / 理发店时自动立即关闭镜子钩子；镜子内同时解除长发「当前毛发太短」小锁限制，美容院保持原版体验。
- **\$0 免费应用全部发型、发色、创意风格与妆容**：
  - 拦截商店扣款事务并走零成本入库 + 装备 + `PERSCHAR` 持久化套装写入，**既不扣现金也不动元交**，退镜子与存读档完整保留。
- **交互与显示体验大幅优化**：
  - 彻底移除后台按键轮询线程与延迟定时器，发型/发色 100% 走原生应用事件；妆容严格隔离一级/二级菜单，进入二级菜单绝不误触发自动应用。
  - 预加载已应用外观句柄，退回镜子主界面即时同步新造型，同时离开镜子自动释放资源，**日常游玩零性能开销**。

---

### English
- **Fixed Critical "BuckMe Account Frozen / Balance Zeroed" Bug**:
  - Strictly whitelisted all unlock/block hooks to verified safehouse Mirror appearance items (hairstyles, hair colors, and makeup) ONLY—never touching story flags, BuckMe/bank flags, or any other game system. *(Note: if an existing save was saved while already frozen by an earlier build, please load a clean save from before the freeze.)*
- **Strict Safehouse Mirror Isolation (Zero Impact on Beauty Salons)**:
  - Opening any real Barber / Beauty Salon immediately deactivates all Mirror hooks. Also removes the "Current hair is too short" padlock lock inside the Mirror ONLY while keeping Beauty Salons 100% vanilla.
- **\$0 Free Apply for All Hairstyles, Hair Colors, Creative Styles & Makeup**:
  - Cancels paid shop transactions and applies via zero-cost inventory booking + equip + `PERSCHAR` outfit persistence—**zero cash or BuckMe balance touched**, fully preserved after exiting the mirror and saving/reloading.
- **Zero-Delay Controls, Instant Mirror Display & Zero Gameplay Overhead**:
  - Removed the legacy background input-polling thread and delay timers; Hairstyles/Hair Colors use native UI apply events, and Makeup strictly separates Level-1 and Level-2 menus so entering Makeup never auto-applies slot #1.
  - Keeps the applied appearance pre-loaded during the Mirror session for instant Mirror main-menu display and releases it cleanly upon exit, with **zero CPU/FPS impact during normal gameplay**.
