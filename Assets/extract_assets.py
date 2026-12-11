#!/usr/bin/env python3
"""NuFinish face assets (Victor). Finish metalwork follows the approved
stills; every live element (title, waveforms, chips, pills, buttons,
report text) stays code-drawn and typeset clean.
  loaded: face--nufinish-v1.png        (2096x1184)
  empty:  face--nufinish-v1--empty.png (2096x1184, same geometry)
Assets:
  screw.png     top-left corner screw head, centre (84,66), r=17 in the
                still — tight crop so the silver head fills the asset.
  face_bg.png   REBUILT (Nia send-back, Dec 11 2026): the first pass's
                row-profile stretch rendered as flat charcoal with a
                mid-height horizontal band. The approved finish is a
                deep BLUE-BLACK brushed metal with fine horizontal
                brush grain, depth and light fall-off. It is now
                SYNTHESIZED to the stills' measured character: a
                blue-black vertical fall-off, long horizontal brush
                streaks, fine per-row grain, a soft top-left light and
                darkened corners. No tiling, no seams, no band.
  panel_tex.png Same rebuild for the panel interiors: deep-black
                insets with their own fall-off and a whisper of grain,
                drawn by drawInsetPanel under a soft corner sheen.
"""
from PIL import Image, ImageDraw, ImageFilter
SRC = "/home/hatch/workspace/your_files/pro-tools-plugin/new-faces-design/"
OUT = __file__.rsplit("/", 1)[0] + "/"
live = Image.open(SRC + "face--nufinish-v1.png").convert("RGB")
empty = Image.open(SRC + "face--nufinish-v1--empty.png").convert("RGB")
duke_v5 = Image.open(SRC + "face--nufinish--duke-control-detail-v5.png").convert("RGB")
assert duke_v5.size == (2096, 1184)
assert empty.size == (2096, 1184)
assert live.size == (2096, 1184)
def save(img, name):
    img.save(OUT + name); print(name, img.size)
def circle_crop(img, cx, cy, r, pad=2):
    S = (r + pad) * 2
    crop = img.crop((cx - r - pad, cy - r - pad, cx + r + pad, cy + r + pad)).convert("RGBA")
    mask = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(mask)
    d.ellipse([pad, pad, pad + 2 * r, pad + 2 * r], fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(1.2))
    crop.putalpha(mask)
    return crop
save(circle_crop(live, 84, 66, 17), "screw.png")
# Duke's portrait medallion, from the APPROVED v5 detail sheet (at-rest
# panel): one fixed portrait for the whole app, gold rim included.
# Centre (485, 355), r=170 in the 2096x1184 sheet.
save(circle_crop(duke_v5, 485, 355, 170), "duke_portrait.png")

def brushed_metal(W, H, top_rgb, bottom_rgb, seed, streak_amp, grain_amp):
    """Deep blue-black brushed metal: vertical fall-off + long
    horizontal brush streaks + fine grain + soft top-left light +
    vignette. Deterministic (seeded)."""
    import numpy as np
    rng = np.random.default_rng(seed)
    t = np.linspace(0.0, 1.0, H, dtype=np.float32)[:, None, None]
    top = np.array(top_rgb, dtype=np.float32)[None, None, :]
    bot = np.array(bottom_rgb, dtype=np.float32)[None, None, :]
    a = top * (1.0 - t) + bot * t
    a = np.repeat(a, W, axis=1)
    # Long horizontal brush streaks: low-res noise stretched wide.
    streak = rng.uniform(-1.0, 1.0, size=(H, 48)).astype(np.float32)
    s_img = Image.fromarray(((streak * 0.5 + 0.5) * 255).astype(np.uint8))
    s_full = np.asarray(s_img.resize((W, H), Image.BICUBIC)).astype(np.float32) / 255.0 * 2.0 - 1.0
    a += (s_full * streak_amp)[:, :, None] * np.array([0.9, 1.0, 1.1], dtype=np.float32)
    # Fine per-row grain (the brush lines themselves).
    grain = rng.uniform(-grain_amp, grain_amp, size=(H, 1)).astype(np.float32)
    a += grain[:, :, None] * np.array([0.9, 1.0, 1.1], dtype=np.float32)
    # Soft light from the top-left + corner vignette.
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    light = np.clip(1.0 - (xx / W * 0.7 + yy / H * 0.9), 0.0, 1.0) ** 2 * 7.0
    a += light[:, :, None] * np.array([0.85, 0.95, 1.1], dtype=np.float32)
    vig = 1.0 - 0.16 * (((xx / W - 0.5) * 2) ** 2 + ((yy / H - 0.5) * 2) ** 2)
    a *= vig[:, :, None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).convert("RGBA")

# Face: deep blue-black (blue channel clearly above red, as the stills),
# lighter at the top, falling off to near-black at the bottom.
save(brushed_metal(2048, 1152, (17, 24, 34), (6, 8, 13),
                   seed=20261211, streak_amp=2.6, grain_amp=1.6), "face_bg.png")
# Panels: deep-black insets, tighter fall-off, fainter grain.
save(brushed_metal(800, 500, (13, 18, 25), (3, 4, 7),
                   seed=20261212, streak_amp=1.6, grain_amp=1.1), "panel_tex.png")
print("done")
