## 🆕 v1.2.3 重要修复 / Critical Bugfix

### 简体中文
- **修复镜子使用未购买发型 / 发色 / 妆容导致角色现金被扣光（清零）的严重 Bug**：
  - **原因**：之前镜子全解锁将安全屋镜子映射到了美容院商品树，但未拦截价格查询与付费交易；当玩家在镜子里应用尚未在美容院购买过的发型/发色/妆容时，游戏底层仍会执行付费扣除逻辑，导致身上的钱被扣掉甚至归零。
  - **双重防护修复**：
    1. 新增 3 个价格查询钩子（`_ITEMDATABASE_GET_ACQUIRE_COSTS_COUNT` / `_ITEMDATABASE_GET_ITEM_SHOP_COST` / `_ITEMDATABASE_FILLOUT_BUY_AWARD_ACQUIRE_COSTS`），安全屋镜子内所有商品价格统一返回 **`$0`**（不影响外界正常商店价格）。
    2. 在 `INVENTORY_APPLY_ITEM_COLLECTION` 中对镜子内未拥有商品**直接拦截并跳过游戏原版付费交易**，改由零成本入库+装备路径处理，**彻底杜绝任何扣钱或清零风险**。
- **包含 v1.2.2 全部特性**：通用 GPU 显存刷新自动识别（VODKA / LMB / LARP / Zen5 即插即用）+ 29 项 3D 捏脸 + 全身无断层渐变肤色 + 3D 眉毛变色/明暗 + 内置安全屋镜子全解锁 + 可选纯净无瑕原皮贴图包。

---

### English
- **Fixed Critical Bug Where Unowned Hairstyles / Hair Colors / Makeup in the Safehouse Mirror Could Drain / Wipe Player Cash**:
  - **Root Cause**: Redirecting the safehouse Mirror to the Barber catalog exposed paid Barber items without zeroing their acquire costs or bypassing the vanilla paid purchase transaction, causing cash deductions (or draining cash to `$0`) when applying unowned styles in the Mirror.
  - **Two-Layer Fix**:
    1. Hooked `_ITEMDATABASE_GET_ACQUIRE_COSTS_COUNT`, `_ITEMDATABASE_GET_ITEM_SHOP_COST`, and `_ITEMDATABASE_FILLOUT_BUY_AWARD_ACQUIRE_COSTS` to return **`$0` cost** for Mirror items while the Mirror is active (open-world shops remain unaffected).
    2. Intercepted `INVENTORY_APPLY_ITEM_COLLECTION` for unowned items in the Mirror to **bypass the vanilla paid transaction completely**, booking and equipping directly via `_INVENTORY_ADD_ITEM_BY_GUID` (`$0`, never touches wallet/cash).
- **Includes everything from v1.2.2**: Universal GPU refresh auto-discovery (VODKA / LMB / LARP / Zen5) + 3D face sculpting + seamless whole-body skin tone + live 3D eyebrow color/brightness + built-in Mirror unlock + optional clean bare-skin texture pack.
