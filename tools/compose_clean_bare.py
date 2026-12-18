import os
from PIL import Image, ImageDraw, ImageFilter, ImageChops

ALB_IN = r'E:\GAME\GTA6\tools\lucia_work\lucia_maps\ttdb_peds_2_3.ttpf\8edb5664da38c47e.png'
NRM_IN = r'E:\GAME\GTA6\tools\lucia_work\composed_lara\953715153d75447c.png'
OUT_DIR = r'E:\GAME\GTA6\tools\lucia_work\composed_clean_bare'
os.makedirs(OUT_DIR, exist_ok=True)

alb = Image.open(ALB_IN).convert('RGB')
nrm_out = Image.open(NRM_IN).convert('RGB')
W, H = alb.size  # 1024 x 1024

def make_poly_mask(polys, blur=10, val=255):
    m = Image.new('L', (W, H), 0)
    d = ImageDraw.Draw(m)
    for p in polys:
        d.polygon(p, fill=val)
    if blur > 0:
        m = m.filter(ImageFilter.GaussianBlur(blur))
    return m

def make_line_mask(lines, width=10, blur=8, val=255):
    m = Image.new('L', (W, H), 0)
    d = ImageDraw.Draw(m)
    for pts in lines:
        d.line(pts, fill=val, width=width, joint='curve')
    if blur > 0:
        m = m.filter(ImageFilter.GaussianBlur(blur))
    return m

def blend_color(base_rgb, color_rgb, mask_l, opacity=1.0):
    col_img = Image.new('RGB', (W, H), color_rgb)
    m = mask_l.point(lambda p: int(p * opacity))
    return Image.composite(col_img, base_rgb, m)

# Sample Lucia's own clean natural midtone skin (forehead/upper cheek + neck)
# so there is ZERO artificial whitening and 100% seamless match with her vanilla neck/body!
px = alb.load()
sample_boxes = [
    (465, 255, 540, 285),  # center forehead clean tone
    (360, 390, 405, 425),  # left clean cheek
    (605, 390, 650, 425),  # right clean cheek
    (460, 610, 545, 650),  # upper neck tone
]
sr = sg = sb = sc = 0
for x0, y0, x1, y1 in sample_boxes:
    for y in range(y0, y1):
        for x in range(x0, x1):
            r, g, b = px[x, y]
            sr += r; sg += g; sb += b; sc += 1
TARGET_SKIN = (int(round(sr / sc)), int(round(sg / sc)), int(round(sb / sc)))
print(f"Sampled Lucia natural vanilla skin midtone: {TARGET_SKIN}")

# High/low frequency separation: smooth out blemishes, moles, dark circles,
# nasolabial dark bands, and smoky eyeshadow while preserving 46% fine skin pores!
alb_low = alb.filter(ImageFilter.GaussianBlur(12))
low_px = alb_low.load()

uniform_face = Image.new('RGB', (W, H))
upx = uniform_face.load()
tr, tg, tb = TARGET_SKIN
for y in range(H):
    for x in range(W):
        or_, og_, ob_ = px[x, y]
        lr, lg, lb = low_px[x, y]
        r = int(tr + (or_ - lr) * 0.46)
        g = int(tg + (og_ - lg) * 0.46)
        b = int(tb + (ob_ - lb) * 0.46)
        upx[x, y] = (
            0 if r < 0 else (255 if r > 255 else r),
            0 if g < 0 else (255 if g > 255 else g),
            0 if b < 0 else (255 if b > 255 else b),
        )

# Smooth radial face mask + smoothstep vertical neck gradient (0% at y>=615)
face_oval = Image.new('L', (W, H), 0)
ImageDraw.Draw(face_oval).ellipse((295, 215, 715, 580), fill=255)
face_oval = face_oval.filter(ImageFilter.GaussianBlur(68))

v_ramp = Image.new('L', (W, H), 0)
vpx = v_ramp.load()
for y in range(H):
    if y <= 460:
        val = 255
    elif y >= 615:
        val = 0
    else:
        t = (615 - y) / (615 - 460)
        t = t * t * (3 - 2 * t)
        val = int(255 * t)
    for x in range(W):
        vpx[x, y] = val

grad_mask = ImageChops.multiply(face_oval, v_ramp)

# Preserve nostrils, narrow eye slits, and 100% original bare lips
preserve_mask = Image.new('L', (W, H), 0)
pd = ImageDraw.Draw(preserve_mask)
pd.ellipse((468, 420, 496, 442), fill=230)
pd.ellipse((510, 420, 538, 442), fill=230)
pd.ellipse((392, 319, 464, 333), fill=220)
pd.ellipse((544, 319, 616, 333), fill=220)
lip_poly = [
    (447, 505), (464, 491), (486, 483), (504, 487), (522, 483), (544, 491), (561, 505),
    (548, 524), (528, 535), (504, 537), (480, 535), (460, 524)
]
pd.polygon(lip_poly, fill=255)
preserve_mask = preserve_mask.filter(ImageFilter.GaussianBlur(4.5))

final_wash_mask = ImageChops.subtract(grad_mask, preserve_mask)

# 82% even-tone frequency-separated wash (erases moles/blemishes/blotches/smoky eyes cleanly)
res = Image.composite(uniform_face, alb, final_wash_mask.point(lambda p: int(p * 0.82)))

# Extra targeted pass on under-eye dark circles + nose/mouth nasolabial dark bands
cheek_hollow_l = [(460, 342), (412, 352), (392, 420), (412, 515), (448, 480), (462, 415)]
cheek_hollow_r = [(546, 342), (594, 352), (614, 420), (594, 515), (558, 480), (544, 415)]
hollow_mask = make_poly_mask([cheek_hollow_l, cheek_hollow_r], blur=18, val=255)
hollow_mask = ImageChops.subtract(hollow_mask, preserve_mask)
res = Image.composite(uniform_face, res, hollow_mask.point(lambda p: int(p * 0.55)))

# Ultra-thin, subtle natural upper lashline tightline ONLY (no smoky eyeshadow!)
lash_l = [(392, 322), (416, 319), (442, 319), (462, 323)]
lash_r = [(616, 322), (592, 319), (566, 319), (546, 323)]
lash_mask = make_line_mask([lash_l, lash_r], width=3, blur=1.5, val=255)
res = blend_color(res, (48, 34, 30), lash_mask, opacity=0.35)

# Keep bottom eye/mouth/teeth region (y >= 740) 100% original
res.paste(alb.crop((0, 740, W, H)), (0, 740))

res.save(os.path.join(OUT_DIR, '8edb5664da38c47e.png'))
nrm_out.save(os.path.join(OUT_DIR, '953715153d75447c.png'))
print("Saved clean bare Lucia textures to", OUT_DIR)
