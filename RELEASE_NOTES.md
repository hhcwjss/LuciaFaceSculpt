## 🆕 v1.2.4 紧急热修 / Hotfix

### 简体中文
- **修复 v1.2.3 镜子内商品显示「当前已售罄」的问题**：
  - 移除导致商店界面误判为无购买途径的 `ITEMDATABASE` 价格查询归零钩子，恢复全部发型、发色、妆容正常可选状态。
  - **完整保留现金防扣保护**：在 `INVENTORY_APPLY_ITEM_COLLECTION` 底层继续拦截未拥有商品的付费交易，直接走零成本入库+装备路径，**既不显示已售罄，也绝不扣除一分钱**。

---

### English
- **Fixed "Sold Out" (`当前已售罄`) Tiles in the Safehouse Mirror Introduced in v1.2.3**:
  - Removed the `ITEMDATABASE` cost-count zeroing hooks that caused the UI to treat items as unpurchasable / sold out.
  - **Kept full cash protection**: `INVENTORY_APPLY_ITEM_COLLECTION` still intercepts unowned Mirror items and bypasses the vanilla paid transaction via zero-cost `_INVENTORY_ADD_ITEM_BY_GUID` booking + equip—no "Sold Out" locks and zero cash deducted.
