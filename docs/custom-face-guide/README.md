# Custom `*.face` 3D Morph & 2K Skin Creation Guide

<p align="center">
  <b>English</b> | <a href="README.zh-CN.md">简体中文</a>
</p>

This guide explains how to convert **any external 3D character head model** (`.glb`, `.fbx`, `.blend`, `.obj`, etc.) into a single-file **`*.face` (`LFSM` v2)** pack for `LuciaFaceSculpt`—**zero archive patching required**, instant live GPU hot-swapping from the in-game dropdown, and **100% preservation of Lucia's native micro-expressions, lip-sync, cutscenes, and Mirror makeup**.

> **New to Blender or Python?** Jump straight to the [🤖 Copy-Paste AI Prompt Template](#-copy-paste-ai-prompt-template) at the bottom and let an AI coding assistant build the `.face` file for you automatically.

---

## 1. How It Works

1. **Same 8,983-Vertex Topology = 100% Native Animations**:
   - Lucia's LOD0 head mesh has **8,983 vertices** bound to her facial rig, blendshapes, and UVs.
   - A `.face` file stores `(orig_xyz, delta_xyz)` per vertex. At runtime, `LuciaFaceSculpt` matches each vertex by `orig_xyz` and applies `delta_xyz * blend` to the GPU vertex buffer—preserving all native expressions and cutscenes.
2. **Embedded 2K Skin Textures (`LFSM` v2)**:
   - `LFSM` v2 optionally appends a `1024×1024` 9-mip **BC1 albedo** (`699,048` bytes) and `1024×1024` 9-mip **BC5 tangent-space normal** (`1,398,096` bytes) directly inside the same `.face` file.
   - Selecting the character in the in-game dropdown swaps both the 3D head shape and 2K facial skin simultaneously via D3D12.

---

## 2. Lucia Head Coordinate System & Safe-Mask Rules

All coordinates are in **meters** in Lucia's local LOD0 head space:

| Axis | Positive Direction | Reference |
| :--- | :--- | :--- |
| **`X`** | Left / Right symmetry (`X = 0` is midline) | Cheeks `±0.055 .. ±0.075 m`, mouth corners `±0.025 m` |
| **`Y`** | Depth (**`-Y` = forward toward nose tip**, `+Y` = back of head) | Nose tip `≈ -0.10 m` |
| **`Z`** | Height (**`+Z` = up toward crown**, `-Z` = down toward chin/neck) | Chin `≈ -0.08 m` → lips → nose → eyes → brows → forehead |

### Regions That Must Fade to `delta = 0`
- **Neck seam & back of head**: Must remain `0` so the head connects seamlessly to Lucia's body.
- **Inner eyelids & eyeballs**: Avoid pushing eyelids inward into the eyeballs during blinks.
- **Inner mouth cavity (teeth / tongue / lip interior)**: Keep internal mouth geometry undisturbed for clean lip-sync.
- **Hairline & behind ears**: Taper smoothly to `0` so hairstyles never clip.
- **Symmetry & smoothing**: Mirror-average `delta_xyz` across `X = 0` and apply 2–3 passes of Laplacian smoothing.

---

## 3. `LFSM` `.face` Binary Specification (Little-Endian)

```c
// 1. 16-byte Header
struct LfsmHeader {
    char     magic[4]; // "LFSM"
    uint32_t ver;      // 1 = morph only; 2 = morph + embedded BC1/BC5 skin
    uint32_t count;    // 8983 for Lucia LOD0 (valid range: 1000..200000)
    uint32_t flags;    // v1: 0; v2 bitmask: bit0 (1)=Albedo BC1, bit1 (2)=Normal BC5
};

// 2. Vertex Array: count * 24 bytes
struct LfsmVert {
    float orig_x, orig_y, orig_z;
    float delta_x, delta_y, delta_z;
};

// 3. Optional Skin Blocks (only when ver == 2, raw mip0..mip8 WITHOUT DDS header):
// if (flags & 1): uint32_t len (699048)  + uint8_t bc1_srgb_mips[699048];
// if (flags & 2): uint32_t len (1398096) + uint8_t bc5_unorm_mips[1398096];
```

> **Tip — Getting Lucia's Exact 8,983 Reference Vertices**: Read `orig_x, orig_y, orig_z` directly from [`assets/face/lara_croft.face`](../../assets/face/lara_croft.face) or [`assets/face/ellie_tlou2.face`](../../assets/face/ellie_tlou2.face). No in-game dump needed!

---

## 4. 5-Step Creation Pipeline

1. **Prepare Source Model**: Obtain a realistic 3D head mesh (`.glb` / `.fbx` / `.blend` / `.obj`) with its diffuse/albedo (and optional normal) textures. Isolate the head skin mesh (remove hair, lashes, eyeballs, mouth interior).
2. **Align & Non-Rigidly Fit (`delta_xyz`)**:
   - Rigidly align the source head to Lucia's 8,983-vertex reference point cloud (eye centers, nose tip, mouth center, chin).
   - Fit Lucia's vertices to the target surface using TPS landmarks + non-rigid ICP / Shrinkwrap.
   - Multiply by the safe-region mask (neck, scalp, inner eye, mouth interior → `0`), symmetrize, and smooth.
3. **Bake Skin onto Lucia's Native UV (Optional but Recommended)**:
   - Project/bake the source albedo & normal maps onto Lucia's `1024×1024` head UV.
   - **Important polish**: Paint out baked-in eyebrows (GTA VI uses real 3D eyebrows), clean dark baked eye-socket shadows, **re-align nostril shading to Lucia's exact nostril UV** (`x=456..568, y=400..462` in `1024×1024`) by transferring the luminance ratio of `vanilla_lucia.skin` onto the character's nose skin tone (prevents dark smudges spilling onto the outer nostril rim!), feather neck/scalp edges to match Lucia's vanilla skin tone, and **keep the vanilla teeth region intact**.
4. **Encode BC1/BC5 & Pack `LFSM` v2**:
   ```powershell
   texconv -f BC1_UNORM_SRGB -m 9 -y face_albedo.png   # 699,048 B after DDS header
   texconv -f BC5_UNORM      -m 9 -y face_normal.png   # 1,398,096 B after DDS header
   ```
   ```python
   import struct, numpy as np

   def pack_lfsm_v2(out_path, orig_xyz, delta_xyz, alb_dds_path=None, nrm_dds_path=None):
       count = orig_xyz.shape[0]
       alb, nrm, flags = b"", b"", 0
       if alb_dds_path:
           raw = open(alb_dds_path, "rb").read()
           alb = raw[148:] if raw[84:88] == b"DX10" else raw[128:]
           assert len(alb) == 699048
           flags |= 1
       if nrm_dds_path:
           raw = open(nrm_dds_path, "rb").read()
           nrm = raw[148:] if raw[84:88] == b"DX10" else raw[128:]
           assert len(nrm) == 1398096
           flags |= 2
       data = np.hstack([orig_xyz.astype("<f4"), delta_xyz.astype("<f4")])
       with open(out_path, "wb") as f:
           f.write(struct.pack("<4sIII", b"LFSM", 2 if flags else 1, count, flags))
           f.write(data.tobytes())
           if flags & 1: f.write(struct.pack("<I", len(alb)) + alb)
           if flags & 2: f.write(struct.pack("<I", len(nrm)) + nrm)
   ```
5. **Drop & Play**: Copy `<name>.face` into `mods\LuciaFaceSculpt\face\`, press **`F6`** / **`RB + Down`** in-game, and select it from the Tab 1 dropdown.

---

## 🤖 Copy-Paste AI Prompt Template

```text
Please convert <path-to-character-model> into a single-file LFSM v2 .face pack (<name>.face) for LuciaFaceSculpt, following docs/custom-face-guide/README.md:
1. Read Lucia's exact 8,983-vertex LOD0 head reference (orig_xyz) from assets/face/lara_croft.face and her vanilla head skin base from assets/vanilla_lucia.skin.
2. Rigidly align the target head to Lucia's coordinate system, perform non-rigid fitting with safe-region masking (fade neck, back of head, hairline, inner eyelids, and mouth interior to 0), symmetrize across X=0, and Laplacian-smooth delta_xyz.
3. Project/bake the target head's albedo and normal maps onto Lucia's 1024x1024 UV: remove painted-on eyebrows and dark eye-socket shadows, re-align nostril shading (x=456..568, y=400..462) using vanilla_lucia.skin's exact nostril luminance ratio so no dark smudge appears on the outer nostril rim, preserve Lucia's vanilla teeth area, and feather neck edges cleanly into the vanilla base skin.
4. Encode 9-mip BC1_UNORM_SRGB (699,048 B) and BC5_UNORM (1,398,096 B), pack into <name>.face (LFSM v2), and render a front/side preview image for me to verify.
```
