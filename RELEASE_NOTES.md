## 🆕 v1.2.4 更新说明 / Release Notes

### 简体中文
- **修复「死亡 / 重新读档后肤色变回原版且无法再调白」Bug**：
  - 皮肤预设表与眉毛着色表在游戏读档重建或基址迁移时自动检测并重新注册，同时校验当前露西亚外观是否已正确应用自定义皮肤，读档后无需重启即可自动恢复且继续实时调节（日常游玩仍保持零池扫描、零帧率开销）。
  - 人物外观重建（如死亡读档）时自动重新扫描头部网格，确保 3D 捏脸同步稳定生效。
- **修复「恢复当前方案 / 全部原版」按钮不生效与肤色冷暖残留 Bug**：
  - 修复 `||` 短路导致同时变动肤色深浅与冷暖时冷暖值未同步的问题。
  - 修复鼠标快速双击「全部原版」确认时第二次点击被窗口双击事件吞掉的问题，并将待确认提示改为黄色 `!` 标识。
  - 恢复、重置、切方案改为强制刷新实时人物（含镜子克隆体）并自动重试，确保原版与已保存方案均可可靠还原。
- **优化保存逻辑与底部按钮布局**：
  - **未保存退出自动还原**：调整滑条、按 X 归零、点「全部原版」或切到空方案均为实时预览，不会自动覆盖配置；未点击「保存」直接关闭面板（`F6` / `RB+↓` / `×`）将自动还原回上次保存的方案，并新增当前方案 `*` 号与底栏未保存提示。
  - **按钮布局更直观**：将醒目的粉色 **「保存并永久锁死当前方案」** 移至滑条下方第一排最左侧，右侧依次为 **「方案 1 / 2 / 3」**；第二排整合 **「恢复当前方案」「全部原版」「重新扫描头部」** 三个辅助操作。

---

### English
- **Fixed "Skin Tone Reverts to Vanilla & Cannot Be Whitened After Death / Save Reload" Bug**:
  - Automatically detects skin preset table & eyebrow color table rebuild/relocation after death or save reload, re-allocates/re-registers presets cleanly, and verifies that Lucia's live appearance holds the custom skin stack—restoring immediately and staying editable with zero ped-pool scans or FPS overhead during normal gameplay.
  - Triggers a one-shot head mesh rescan when Lucia's appearance object reloads so 3D face sculpting stays in sync after save reload.
- **Fixed "Restore Slot / Reset All" Buttons & Skin Warmth Desync**:
  - Fixed a `||` short-circuit bug where changing both skin tone and skin warmth skipped updating skin warmth.
  - Fixed fast mouse double-click on "Reset All" confirmation being swallowed by `WM_LBUTTONDBLCLK`, and switched confirmation prompts to amber `!` warnings.
  - Forced live ped refresh (including Mirror preview clone) with automatic retry and vanilla leftover-skin cleanup on Restore / Reset / Slot Switch.
- **Improved Save Semantics & Button Layout**:
  - **Auto-Revert Unsaved Edits on Close**: Adjusting sliders, resetting with `X`, clicking "Reset All", or switching to an empty slot now acts as a live preview only (marked with `*` and an amber footer notice). Closing the panel (`F6` / `RB+↓` / `×`) without clicking **Save** automatically reverts to the last saved slot.
  - **Cleaner Layout**: Moved the primary pink **Save & Lock Current Slot** button to the top-left position right below the sliders, followed by **Slot 1 / 2 / 3** on Row 1, and grouped **Restore Slot**, **Reset All**, and **Rescan Head** cleanly on Row 2.
