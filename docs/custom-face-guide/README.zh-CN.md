# 自定义 `*.face` 3D 脸模 + 皮肤制作完整教程

<p align="center">
  <a href="README.md">English</a> | <b>简体中文</b>
</p>

本教程说明如何把**任意外部 3D 角色头部模型**（如 `.glb` / `.fbx` / `.blend` / `.obj`）制作成 `LuciaFaceSculpt` 可直接热切换的单文件 **`*.face`（`LFSM` v2）** 脸模包——**无需任何解包工具，放进 `mods\LuciaFaceSculpt\face\` 即可在游戏面板下拉框秒切 3D 脸型 + 2K 皮肤，并 100% 保留露西亚原版微表情、口型动画与镜子妆容**。

> **不会 Blender / 不会写代码？** 直接跳到文末的 [🤖 直接交给 AI 制作的提示词模板](#-直接交给-ai-制作的提示词模板)，把你下载好的角色模型文件和本教程路径发给 AI 即可自动完成！

---

## 一、核心原理（为什么不会破坏表情和过场动画？）

1. **只移动顶点位置，不改拓扑顺序**：
   - GTA VI 中露西亚的 LOD0 头部网格共有 **8,983 个顶点**，骨骼蒙皮权重、面部微表情（BlendShapes / 骨骼驱动）和 UV 全部绑定在这 8,983 个顶点上。
   - `.face` 文件记录的是每个顶点的 `(原始坐标 orig_xyz, 目标偏移 delta_xyz)`。加载时模组按原始坐标自动匹配对应顶点，并把偏移量平滑叠加到显存顶点缓冲上，因此**微表情、说话口型、过场动画 100% 保持原版**。
2. **单文件打包皮肤贴图（`LFSM` v2）**：
   - `LFSM` v2 允许把烘焙好的 **颜色贴图（BC1，1024×1024，9 级 mip）** 和 **法线贴图（BC5，1024×1024，9 级 mip）** 直接打包在同一个 `.face` 文件末尾。
   - 游戏内下拉框切换角色时，模组自动通过 D3D12 把这两张贴图实时上传到露西亚头部贴图显存，实现 **3D 脸型 + 表皮同步秒切**。

---

## 二、露西亚头部坐标系与关键部位约束

制作 3D 脸型偏移（`delta_xyz`）时，必须严格遵守露西亚 LOD0 头部网格的局部坐标系（单位：**米**）：

| 坐标轴 | 正方向含义 | 典型参考范围 |
| :--- | :--- | :--- |
| **`X`** | 左右对称轴（`X = 0` 为鼻梁正中面） | 脸颊约 `±0.055 ~ ±0.075 m`，嘴角约 `±0.025 m` |
| **`Y`** | 前后深度轴（**`-Y` 朝脸前方 / 鼻尖方向**，`+Y` 朝后脑勺） | 鼻尖约 `-0.10 m`，耳根/后脑逐渐增大 |
| **`Z`** | 上下高度轴（**`+Z` 朝头顶**，`-Z` 朝下巴/颈部） | 下巴底约 `-0.08 m` → 嘴缝 → 鼻尖 → 眼心 → 眉弓 → 额头 |

### 必须保留的“安全归零区域”（否则会穿模或接缝撕裂）
在拟合目标角色脸型并生成 `delta_xyz` 后，务必对以下区域做平滑权重衰减（`delta → 0`）：
1. **颈部边界与后脑勺**：与身体网格相接的颈部一圈顶点必须严格 `delta = 0`，否则脖子和身体会出现裂缝。
2. **眼眶内缘 & 眼球区域**：避免眼皮过度向内挤压，防止眨眼或转眼时眼球穿出眼皮。
3. **上下唇内缝 & 口腔内部（牙齿/舌头）**：只移动外露的脸部表皮，保持口腔内腔和嘴缝闭合线平滑，避免说话时穿帮。
4. **发际线外侧 & 耳后**：发际线边缘平缓衰减到 `0`，避免和游戏内各款发型穿模。
5. **左右对称性**：建议对最终偏移场做左右对称镜像平均（`dx(-x) = -dx(x)`, `dy(-x) = dy(x)`, `dz(-x) = dz(x)`）并做轻量拉普拉斯平滑，确保面部光滑无褶皱。

---

## 三、`LFSM` `.face` 二进制文件格式规范

模组支持 **v1（仅 3D 脸型）** 和 **v2（3D 脸型 + 内嵌皮肤，推荐）**，全部采用 **小端序（Little-Endian）**：

### 1. 文件头（16 字节）
```c
struct LfsmHeader {
    char     magic[4]; // 固定 "LFSM"
    uint32_t ver;      // 1 = 仅顶点偏移; 2 = 顶点偏移 + 内嵌 BC1/BC5 贴图
    uint32_t count;    // 顶点数（露西亚 LOD0 为 8983，合法范围 1000..200000）
    uint32_t flags;    // v1 填 0；v2 按位组合：bit0 (1) = 含 Albedo BC1，bit1 (2) = 含 Normal BC5
};
```

### 2. 顶点偏移区（`count × 24` 字节）
连续存放 `count` 个顶点，每个顶点 6 个 `float32`：
```c
struct LfsmVert {
    float orig_x, orig_y, orig_z;    // 露西亚原版 LOD0 头部顶点坐标（用于精确匹配）
    float delta_x, delta_y, delta_z; // 目标角色相对原版露西亚的位移量 (target - orig)
};
```

### 3. 可选内嵌皮肤区（仅 `ver == 2`）
紧跟在顶点区之后，按 `flags` 顺序存放（**不含 DDS 文件头**，纯 mip0..mip8 原始块数据拼接）：
- 若 `(flags & 1) != 0`（Albedo 颜色贴图）：
  - `uint32_t alb_len`：必须等于 **`699048`**（`1024×1024` `BC1_UNORM_SRGB`，mip 0~8，共 9 级）
  - `uint8_t alb_data[699048]`
- 若 `(flags & 2) != 0`（Normal 切线空间法线贴图）：
  - `uint32_t nrm_len`：必须等于 **`1398096`**（`1024×1024` `BC5_UNORM`，mip 0~8，共 9 级，仅 RG 双通道）
  - `uint8_t nrm_data[1398096]`

> **如何获取露西亚原版 8,983 顶点参考坐标？**
> 直接读取本仓库自带的 [`assets/face/lara_croft.face`](../../assets/face/lara_croft.face) 或 [`assets/face/ellie_tlou2.face`](../../assets/face/ellie_tlou2.face) 中每个顶点的前 3 个 float（`orig_x, orig_y, orig_z`），那就是 100% 精确的露西亚原版 LOD0 头部点云，无需进游戏二次导出！

---

## 四、完整 5 步制作流程

### 第 1 步：准备源角色模型与贴图
- 在 Sketchfab / DeviantArt / ArtStation 等平台寻找高质量写实头部模型（格式不限：`.glb` / `.fbx` / `.blend` / `.obj` / XPS 均可）。
- 需要提取：头部网格（建议仅保留脸部皮肤网格，去掉头发/睫毛/眼球/口腔）+ 脸部颜色贴图（Diffuse / Albedo）+ 法线贴图（Normal，可选）。

### 第 2 步：3D 脸型对齐与非刚性配准（生成 `delta_xyz`）
1. 将目标角色头部缩放并刚性对齐到露西亚原版点云（对齐两眼中心间距、鼻尖、嘴中心、下巴底）。
2. 使用 **TPS（薄板样条）关键点形变 + 最近表面投影（Shrinkwrap / Non-rigid ICP）**，将露西亚 8,983 个面部顶点平滑贴合到目标角色表面。
3. 叠加第 2 节的安全区域遮罩（颈部、后脑、发际线外侧、眼眶内缘、口腔内部权重衰减至 `0`）。
4. 对位移场做左右对称化与 2~3 轮拉普拉斯平滑，避免局部尖刺或拧巴。

### 第 3 步：烘焙 2K 皮肤贴图到露西亚原版 UV（可选，但大幅提升还原度）
1. 在 Blender（或 Python 光栅化脚本）中，将源角色的颜色贴图和法线贴图通过 3D 曲面投射烘焙到露西亚原版头部 UV 上（`1024×1024`）。
2. **关键细节处理（直接决定游戏内观感）**：
   - **去掉画死的眉毛**：因为 GTA VI 使用独立的 3D 眉毛模型，如果皮肤贴图里自带深色画死眉毛，会导致“双层眉”重影。可用邻近额头肤色把原贴图眉毛区域修淡/擦除。
   - **鼻孔阴影必须对齐露西亚原皮 UV**：外部 3D 模型烘焙出来的鼻孔黑洞往往比露西亚实际 3D 鼻孔位置偏低或偏宽，直接上游戏会在鼻孔外缘出现明显黑斑。正确做法是在 `1024×1024` 贴图的鼻孔区域（约 `x=456..568, y=400..462`）提取 `vanilla_lucia.skin` 的**原版鼻孔明暗比例**，乘到目标角色的鼻头肤色上并羽化融合，确保鼻孔阴影像素级落回真实鼻孔内腔。
   - **去掉眼窝暗影与唇缝黑线**：只保留肤质、毛孔、雀斑、腮红与唇色，避免阴影和游戏实时光照叠加发黑，并清理唇缝处的 1~2px 烘焙黑线。
   - **颈部接缝平滑过渡**：在 UV 边缘（颈部、耳后、头皮）做羽化融合到露西亚原版皮肤色，确保脖颈无接缝。
   - **口腔/牙齿 UV 区域保持原版**：露西亚头部贴图 `1024×1024` 中左下/牙齿区域用于模型识别签名和牙齿渲染，**务必保留原版露西亚贴图的牙齿区域不被覆盖**（可直接从 `assets/vanilla_lucia.skin` 读取原版贴图作为底图，只把脸部前景皮肤羽化叠加上去）。

### 第 4 步：压缩为 BC1 / BC5 并打包成 `.face` v2
- 用 `texconv`（DirectXTex）或 `Compressonator` / `Pillow + bcdec/bcenc` 将两张 `1024×1024` PNG 转换为带 9 级 mipmap（`1024 → 4`）的 DDS：
  ```powershell
  # 颜色贴图 -> BC1_UNORM_SRGB (9 mips -> 去掉 128B DDS 头后正好 699,048 字节)
  texconv -f BC1_UNORM_SRGB -m 9 -y face_albedo.png

  # 法线贴图 -> BC5_UNORM (9 mips -> 去掉 128B DDS 头后正好 1,398,096 字节)
  texconv -f BC5_UNORM -m 9 -y face_normal.png
  ```
- 用下面这段 Python 脚本即可一键打包成单文件 `.face` v2：
  ```python
  import struct, numpy as np

  def pack_lfsm_v2(out_path, orig_xyz, delta_xyz, alb_dds_path=None, nrm_dds_path=None):
      # orig_xyz, delta_xyz: shape (8983, 3), dtype float32
      assert orig_xyz.shape == delta_xyz.shape and orig_xyz.shape[1] == 3
      count = orig_xyz.shape[0]
      alb = b""
      nrm = b""
      flags = 0
      if alb_dds_path:
          raw = open(alb_dds_path, "rb").read()
          alb = raw[148:] if raw[84:88] == b"DX10" else raw[128:]
          assert len(alb) == 699048, f"Expected 699048 B BC1, got {len(alb)}"
          flags |= 1
      if nrm_dds_path:
          raw = open(nrm_dds_path, "rb").read()
          nrm = raw[148:] if raw[84:88] == b"DX10" else raw[128:]
          assert len(nrm) == 1398096, f"Expected 1398096 B BC5, got {len(nrm)}"
          flags |= 2

      interleaved = np.hstack([orig_xyz.astype("<f4"), delta_xyz.astype("<f4")])
      with open(out_path, "wb") as f:
          f.write(struct.pack("<4sIII", b"LFSM", 2 if flags else 1, count, flags))
          f.write(interleaved.tobytes())
          if flags & 1:
              f.write(struct.pack("<I", len(alb)))
              f.write(alb)
          if flags & 2:
              f.write(struct.pack("<I", len(nrm)))
              f.write(nrm)
  ```

### 第 5 步：放入游戏测试
1. 把生成的 `my_character.face` 复制到 `mods\LuciaFaceSculpt\face\` 目录。
2. 进游戏按 **`F6`**（或手柄 **`RB + ↓`**），在第一页「脸颊颧骨」顶部下拉框直接选中 `my_character` 即可实时查看效果。
3. 可配合「脸模融合强度（`0% ~ 120%`）」和其它 36 项精修滑条进一步微调，满意后点 **【保存】** 锁死。

---

## 🤖 直接交给 AI 制作的提示词模板

如果你不会 Blender 或编程，直接把下载好的角色 3D 模型（`.glb` / `.fbx` / `.blend` / `.obj`）和本仓库放到同一个工作目录，把下面这段话发给你的 AI 编程助手即可：

```text
请帮我把模型文件 <你的角色模型路径> 制作成 LuciaFaceSculpt 的单文件 LFSM v2 脸模 (<角色名>.face)，严格按照仓库里 docs/custom-face-guide/README.zh-CN.md 的规范执行：
1. 从仓库 assets/face/lara_croft.face 中读取露西亚原版 8,983 个 LOD0 头部顶点坐标 (orig_xyz) 作为参考底模，从 assets/vanilla_lucia.skin 读取露西亚原版皮肤作为底图。
2. 将目标角色头部刚性对齐到露西亚坐标系，再做非刚性拟合 + 安全区域遮罩（颈部、后脑、发际线、眼眶内缘、口腔内部平滑衰减到 0）+ 左右对称与拉普拉斯平滑，生成 delta_xyz。
3. 将目标角色的脸部颜色贴图和法线贴图烘焙投影到露西亚原版 1024x1024 UV 上：去除画死眉毛与眼窝暗影、将鼻孔区域 (x=456..568, y=400..462) 用 vanilla_lucia.skin 的原版鼻孔明暗比例精准对齐到露西亚鼻孔内腔（消除鼻孔外缘黑斑）、保留原版牙齿区域、颈部边缘羽化融合到原版肤色。
4. 编码为 9 级 mipmap 的 BC1 (699,048 B) 和 BC5 (1,398,096 B)，按 LFSM v2 格式打包为 <角色名>.face，并渲染一张正脸/侧脸预览图给我确认。
```
