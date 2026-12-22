## 🆕 v1.2.5 更新说明 / Release Notes

### 简体中文
- **修复「镜子换完发型/发色/妆容后，存档再读档变回更换前样貌」Bug**：
  - 严格按固定哈希 `0xD21B3990DF027728` 校验游戏背包入库记录类型（彻底杜绝误学成移除记录类型），读档后地址迁移时在镜子内按需自动重新定位。
  - 免费入库与装备改用精确外观槽 GUID（`inv_get_guid_under`），并校验引擎物品装备位（`worn=1`）确保真正写入存档背包，同时保持 0 消费、不触碰现金与 BuckMe 银行。
- **修复「镜子化完妆后，切帽子/头饰或换套装就卸妆」Bug**：
  - 在角色穿戴完成后同步写入当前套装 `active_outfit`、游戏持久化外观槽 **`kAppearanceOutfit (0x3DB5F65A)`** 并调用 `PERSCHAR::_UPDATE_PERSCHAR_FROM_PED`，退出镜子后再做一次单次复核，换帽子、换套装及存读档均可完整保留妆容与发型。
- **修复「杰森用镜子会与露西亚合体」Bug**：
  - 将露西亚与杰森的镜子白名单物品彻底隔离，实时绑定当前角色哈希并在切角色时立即清空残留缓存，同时在捕获镜子预览模型与应用外观前严格校验模型哈希一致，杜绝跨角色串模。
- **性能确认**：所有新增逻辑均为镜子内/退出镜子单次事件触发，日常游玩零后台线程、零内存扫描、零帧率损耗。

---

### English
- **Fixed "Mirror Hairstyle / Hair Color / Makeup Reverts After Save & Reload" Bug**:
  - Strictly validates `add_record_type` against hash `0xD21B3990DF027728` (preventing confusion with the remove/use record type) and automatically re-locates it on-demand inside the Mirror if relocated after a save reload.
  - Free-books and equips items into their exact wearable appearance slot GUID (`inv_get_guid_under`) and verifies the engine item's `worn=1` bit while remaining 100% free (zero cash or BuckMe interaction).
- **Fixed "Makeup Disappears When Switching Hats or Outfits" Bug**:
  - Persists the dressed player ped to BOTH `active_outfit` and the game's dedicated **`kAppearanceOutfit (0x3DB5F65A)`** slot plus `PERSCHAR::_UPDATE_PERSCHAR_FROM_PED` after applying and once again on Mirror exit, keeping makeup and hairstyles intact across hat/outfit swaps and save reloads.
- **Fixed "Jason Merging with Lucia When Using the Mirror" Bug**:
  - Strictly isolates Lucia and Jason mirror item sets (`g_lucia_items` / `g_jason_items`), tracks the live player character hash (clearing cached state on character switch), and verifies ped model hashes before capturing or dressing the Mirror preview ped.
- **Zero Gameplay Overhead**: All persistence and verification checks run strictly as one-shot Mirror apply/exit events—zero background threads, zero memory scans, and zero FPS impact during normal gameplay.
