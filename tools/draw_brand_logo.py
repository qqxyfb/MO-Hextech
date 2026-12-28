"""Render the MO-Hextech emblem, multi-size icon, and horizontal logo with Pillow."""
from __future__ import annotations

import argparse
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[1]
BRAND_DIR = ROOT / "assets" / "brand"
FONT_DIR = Path("C:/Windows/Fonts")

PRISM = [(0.0, "#63F2FF"), (0.24, "#8B7CFF"), (0.48, "#E25BFF"), (0.72, "#FFD166"), (1.0, "#63F2FF")]
CYAN_VIOLET = [(0.0, "#64F0FF"), (0.48, "#8D7BFF"), (1.0, "#E45BFF")]
ICE_METAL = [(0.0, "#FFFFFF"), (0.45, "#DCE8FF"), (0.55, "#A995FF"), (1.0, "#F4F7FF")]
RARITY = {
    "common": [(0.0, "#4BC8FF"), (0.55, "#78F2FF"), (1.0, "#4D8DFF")],
    "rare": [(0.0, "#A65CFF"), (0.5, "#EE6BFF"), (1.0, "#8A5CFF")],
    "prismatic": PRISM,
}


def rgba(hex_color: str, alpha: int = 255) -> tuple[int, int, int, int]:
    h = hex_color.lstrip("#")
    return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), alpha


def font_bahn(size: int, weight: int = 700, width: int = 90) -> ImageFont.FreeTypeFont:
    f = ImageFont.truetype(str(FONT_DIR / "bahnschrift.ttf"), size)
    try:
        f.set_variation_by_axes([weight, width])
    except Exception:
        pass
    return f


def font_cn(size: int, bold: bool = True) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(FONT_DIR / ("msyhbd.ttc" if bold else "msyh.ttc")), size)


def linear_gradient(size: tuple[int, int], stops, angle: float = 45.0, metallic: bool = False) -> Image.Image:
    w, h = size
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    a = math.radians(angle)
    proj = (xx / max(w - 1, 1) - 0.5) * math.cos(a) + (yy / max(h - 1, 1) - 0.5) * math.sin(a)
    t = (proj - proj.min()) / max(float(proj.max() - proj.min()), 1e-6)
    pos = np.array([p for p, _ in stops], dtype=np.float32)
    cols = np.array([rgba(c)[:3] for _, c in stops], dtype=np.float32)
    arr = np.zeros((h, w, 4), dtype=np.uint8)
    for ch in range(3):
        arr[:, :, ch] = np.interp(t, pos, cols[:, ch]).astype(np.uint8)
    arr[:, :, 3] = 255
    if metallic:
        sheen = 1.0 + 0.16 * np.exp(-((t - 0.34) / 0.035) ** 2) + 0.12 * np.exp(-((t - 0.78) / 0.025) ** 2)
        arr[:, :, :3] = np.clip(arr[:, :, :3].astype(np.float32) * sheen[:, :, None], 0, 255).astype(np.uint8)
    return Image.fromarray(arr, "RGBA")


def radial_glow(size: tuple[int, int], center: tuple[float, float], radius: float, color: str, strength: float = 0.5) -> Image.Image:
    w, h = size
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    dist = np.sqrt((xx - center[0]) ** 2 + (yy - center[1]) ** 2) / radius
    alpha = np.clip(1.0 - dist, 0, 1) ** 2 * strength
    r, g, b, _ = rgba(color)
    arr = np.zeros((h, w, 4), dtype=np.uint8)
    arr[:, :, 0], arr[:, :, 1], arr[:, :, 2] = r, g, b
    arr[:, :, 3] = (alpha * 255).astype(np.uint8)
    return Image.fromarray(arr, "RGBA")


def bevel_hex(cx: float, cy: float, r: float, cut: float = 0.1, rotation: float = -90.0) -> list[tuple[float, float]]:
    verts = [(cx + r * math.cos(math.radians(rotation + i * 60)), cy + r * math.sin(math.radians(rotation + i * 60))) for i in range(6)]
    pts = []
    for i, v in enumerate(verts):
        prev, nxt = verts[(i - 1) % 6], verts[(i + 1) % 6]
        pts.append((v[0] + (prev[0] - v[0]) * cut, v[1] + (prev[1] - v[1]) * cut))
        pts.append((v[0] + (nxt[0] - v[0]) * cut, v[1] + (nxt[1] - v[1]) * cut))
    return pts


def cut_rect(x: float, y: float, w: float, h: float, cut: float) -> list[tuple[float, float]]:
    return [(x + cut, y), (x + w - cut, y), (x + w, y + cut), (x + w, y + h - cut),
            (x + w - cut, y + h), (x + cut, y + h), (x, y + h - cut), (x, y + cut)]


def poly_mask(size: tuple[int, int], pts, fill: int = 255) -> Image.Image:
    m = Image.new("L", size, 0)
    ImageDraw.Draw(m).polygon(pts, fill=fill)
    return m


def ring_mask(size: tuple[int, int], center: tuple[float, float], radius: float, width: float,
              start: float | None = None, end: float | None = None) -> Image.Image:
    m = Image.new("L", size, 0)
    d = ImageDraw.Draw(m)
    box = (center[0] - radius, center[1] - radius, center[0] + radius, center[1] + radius)
    if start is None:
        d.ellipse(box, outline=255, width=max(1, round(width)))
    else:
        d.arc(box, start=start, end=end, fill=255, width=max(1, round(width)))
    return m


def add_glow(base: Image.Image, mask: Image.Image, color: str, blur: float, opacity: float = 0.7) -> None:
    b = mask.filter(ImageFilter.GaussianBlur(blur))
    b = b.point(lambda v: min(255, int(v * opacity)))
    layer = Image.new("RGBA", base.size, rgba(color))
    layer.putalpha(b)
    base.alpha_composite(layer)


def draw_tracked(draw: ImageDraw.ImageDraw, xy: tuple[float, float], text: str, font, fill, tracking: float = 0) -> float:
    x, y = xy
    for ch in text:
        draw.text((x, y), ch, font=font, fill=fill)
        x += draw.textlength(ch, font=font) + tracking
    return x - tracking


def tracked_width(draw: ImageDraw.ImageDraw, text: str, font, tracking: float = 0) -> float:
    if not text:
        return 0
    return sum(draw.textlength(ch, font=font) for ch in text) + tracking * (len(text) - 1)


def gradient_tracked_text(base: Image.Image, xy: tuple[float, float], text: str, font, stops, tracking: float = 0, angle: float = 0) -> float:
    d = ImageDraw.Draw(base)
    w = int(math.ceil(tracked_width(d, text, font, tracking)) + font.size * 0.4)
    h = int(font.size * 1.6)
    m = Image.new("L", (w, h), 0)
    draw_tracked(ImageDraw.Draw(m), (font.size * 0.1, font.size * 0.1), text, font, 255, tracking)
    g = linear_gradient((w, h), stops, angle=angle, metallic=True)
    base.paste(g, (int(xy[0] - font.size * 0.1), int(xy[1] - font.size * 0.1)), m)
    return tracked_width(d, text, font, tracking)


def make_card(w: int, h: int, rarity: str, s: int) -> Image.Image:
    W, H = w * s, h * s
    pad = 48 * s
    tw, th = W + pad * 2, H + pad * 2
    tile = Image.new("RGBA", (tw, th), (0, 0, 0, 0))
    stops = RARITY[rarity]
    outer = cut_rect(pad, pad, W, H, 22 * s)
    inner = cut_rect(pad + 8 * s, pad + 8 * s, W - 16 * s, H - 16 * s, 16 * s)
    shadow = poly_mask((tw, th), [(x + 5 * s, y + 10 * s) for x, y in outer])
    add_glow(tile, poly_mask((tw, th), outer), stops[len(stops) // 2][1], 14 * s, 0.55)
    sh = Image.new("RGBA", (tw, th), (0, 0, 0, 0))
    sh.paste((1, 3, 12, 210), (0, 0, tw, th), shadow)
    tile.alpha_composite(sh)

    body_mask = poly_mask((tw, th), inner)
    body = linear_gradient((tw, th), [(0, "#18203D"), (0.45, "#0E142A"), (1, "#090D1D")], angle=90)
    tile.paste(body, (0, 0), body_mask)

    border = ImageChops.subtract(poly_mask((tw, th), outer), poly_mask((tw, th), inner))
    grad = linear_gradient((tw, th), stops, angle=35, metallic=True)
    tile.paste(grad, (0, 0), border)

    d = ImageDraw.Draw(tile)
    inset = cut_rect(pad + 20 * s, pad + 20 * s, W - 40 * s, H - 40 * s, 10 * s)
    d.line(inset + [inset[0]], fill=rgba(stops[0][1], 145), width=max(1, 2 * s), joint="curve")

    sheen = Image.new("RGBA", (tw, th), (0, 0, 0, 0))
    sd = ImageDraw.Draw(sheen)
    for k in range(-2, 5):
        x0 = pad + k * 72 * s
        sd.polygon([(x0, pad), (x0 + 34 * s, pad), (x0 - 120 * s, pad + H), (x0 - 154 * s, pad + H)], fill=(255, 255, 255, 11))
    sheen.putalpha(ImageChops.multiply(sheen.getchannel("A"), body_mask))
    tile.alpha_composite(sheen)

    cx, cy = pad + W / 2, pad + H * 0.31
    col = rgba(stops[1][1], 255)
    glow = Image.new("RGBA", (tw, th), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse((cx - 48 * s, cy - 48 * s, cx + 48 * s, cy + 48 * s), outline=col, width=5 * s)
    tile.alpha_composite(glow.filter(ImageFilter.GaussianBlur(10 * s)))
    d = ImageDraw.Draw(tile)
    d.ellipse((cx - 48 * s, cy - 48 * s, cx + 48 * s, cy + 48 * s), outline=col, width=3 * s)

    if rarity == "common":
        pts = [(cx + (26 if i % 2 == 0 else 10) * s * math.cos(math.radians(-90 + i * 45)),
                cy + (26 if i % 2 == 0 else 10) * s * math.sin(math.radians(-90 + i * 45))) for i in range(8)]
        d.polygon(pts, fill=rgba("#BDF7FF"))
        d.ellipse((cx - 7 * s, cy - 7 * s, cx + 7 * s, cy + 7 * s), fill=rgba("#5BDFFF"))
    elif rarity == "rare":
        d.line([(cx - 8 * s, cy - 31 * s), (cx - 25 * s, cy - 2 * s), (cx - 5 * s, cy - 2 * s),
                (cx - 14 * s, cy + 30 * s), (cx + 25 * s, cy - 8 * s), (cx + 5 * s, cy - 8 * s),
                (cx + 14 * s, cy - 31 * s)], fill=rgba("#F3B5FF"), width=5 * s, joint="curve")
    else:
        star = [(cx + (34 if i % 2 == 0 else 10) * s * math.cos(math.radians(-90 + i * 45)),
                 cy + (34 if i % 2 == 0 else 10) * s * math.sin(math.radians(-90 + i * 45))) for i in range(8)]
        d.polygon(star, fill=rgba("#FFE49A"))
        d.polygon(bevel_hex(cx, cy, 14 * s, 0.12), fill=rgba("#FFFFFF"))

    pip_y = pad + 40 * s
    count = {"common": 1, "rare": 2, "prismatic": 3}[rarity]
    for i in range(count):
        px = cx + (i - (count - 1) / 2) * 28 * s
        r = 8 * s
        pcol = rgba(stops[min(i, len(stops) - 1)][1], 255)
        d.polygon([(px, pip_y - r), (px + r, pip_y), (px, pip_y + r), (px - r, pip_y)], fill=pcol)
    d.line((pad + 42 * s, pad + H * 0.54, pad + W - 42 * s, pad + H * 0.54), fill=rgba(stops[0][1], 110), width=2 * s)
    return tile


def load_orb(source: Path, diameter: int) -> Image.Image:
    src = Image.open(source).convert("RGBA")
    bbox = src.getchannel("A").point(lambda a: 255 if a > 20 else 0).getbbox()
    if bbox:
        src = src.crop(bbox)
    side = min(src.size)
    left, top = (src.width - side) // 2, (src.height - side) // 2
    src = src.crop((left, top, left + side, top + side)).resize((diameter, diameter), Image.Resampling.LANCZOS)
    rgb = src.convert("RGB")
    rgb = ImageEnhance.Color(rgb).enhance(1.06)
    rgb = ImageEnhance.Contrast(rgb).enhance(1.03)
    rgb = ImageEnhance.Brightness(rgb).enhance(0.96)
    out = rgb.convert("RGBA")
    m = Image.new("L", (diameter, diameter), 0)
    ImageDraw.Draw(m).ellipse((2, 2, diameter - 3, diameter - 3), fill=255)
    m = m.filter(ImageFilter.GaussianBlur(max(1, diameter // 180)))
    out.putalpha(ImageChops.multiply(src.getchannel("A"), m))
    return out


def render_emblem(source: Path, size: int = 1024, tiny: bool = False) -> Image.Image:
    s = max(1, round(size * 2 / 1024))
    N = 1024 * s
    im = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    c = (512 * s, 512 * s)

    outer_pts = bevel_hex(c[0], c[1], 462 * s, 0.085)
    inner_pts = bevel_hex(c[0], c[1], 428 * s, 0.085)
    outer_m = poly_mask((N, N), outer_pts)
    inner_m = poly_mask((N, N), inner_pts)
    rim_m = ImageChops.subtract(outer_m, inner_m)

    add_glow(im, outer_m, "#8B3DFF", 34 * s, 0.46)
    add_glow(im, outer_m, "#42D8FF", 12 * s, 0.25)

    plate = linear_gradient((N, N), [(0, "#171B35"), (0.45, "#0E1328"), (1, "#070A17")], angle=105)
    im.paste(plate, (0, 0), inner_m)
    im.alpha_composite(radial_glow((N, N), (512 * s, 525 * s), 470 * s, "#6D22C9", 0.34))

    grid = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    gd = ImageDraw.Draw(grid)
    for row in range(-3, 12):
        for col in range(-3, 12):
            gx = (col * 92 + (row % 2) * 46) * s
            gy = row * 80 * s
            hp = bevel_hex(gx, gy, 48 * s, 0.05, rotation=-90)
            gd.line(hp + [hp[0]], fill=(116, 128, 220, 22), width=1 * s)
    grid.putalpha(ImageChops.multiply(grid.getchannel("A"), inner_m))
    im.alpha_composite(grid)

    traces = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    td = ImageDraw.Draw(traces)
    for i in range(6):
        ang = math.radians(-90 + i * 60)
        col = ["#5AE6FF", "#B26BFF", "#FFD166", "#B26BFF", "#5AE6FF", "#E45BFF"][i]
        p1 = (512 * s + 310 * s * math.cos(ang), 535 * s + 310 * s * math.sin(ang))
        p2 = (512 * s + 392 * s * math.cos(ang), 535 * s + 392 * s * math.sin(ang))
        td.line((p1, p2), fill=rgba(col, 115), width=3 * s)
        p3 = (512 * s + 408 * s * math.cos(ang + 0.035), 512 * s + 408 * s * math.sin(ang + 0.035))
        td.line((p2, p3), fill=rgba(col, 85), width=2 * s)
    traces.putalpha(ImageChops.multiply(traces.getchannel("A"), inner_m))
    im.alpha_composite(traces)

    rim_grad = linear_gradient((N, N), [(0, "#6CEBFF"), (0.22, "#657DFF"), (0.48, "#C25BFF"), (0.72, "#FFD166"), (1, "#6CEBFF")], angle=32, metallic=True)
    im.paste(rim_grad, (0, 0), rim_m)
    d = ImageDraw.Draw(im)
    inner_edge = bevel_hex(c[0], c[1], 421 * s, 0.085)
    d.line(inner_edge + [inner_edge[0]], fill=rgba("#A9B8FF", 95), width=2 * s)
    outer_edge = bevel_hex(c[0], c[1], 468 * s, 0.085)
    d.line(outer_edge + [outer_edge[0]], fill=rgba("#C8C4FF", 80), width=2 * s)

    for i in range(6):
        ang = math.radians(-90 + i * 60)
        nx, ny = 512 * s + 445 * s * math.cos(ang), 512 * s + 445 * s * math.sin(ang)
        gem_col = ["#76F2FF", "#CF6BFF", "#FFD36B", "#CF6BFF", "#76F2FF", "#FF8CE8"][i]
        gm = poly_mask((N, N), bevel_hex(nx, ny, 16 * s, 0.05))
        add_glow(im, gm, gem_col, 9 * s, 0.8)
        d.polygon(bevel_hex(nx, ny, 13 * s, 0.05), fill=rgba(gem_col), outline=rgba("#FFFFFF", 200), width=max(1, s))

    tech_ring = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    for i in range(72):
        a0 = i * 5.0 + 1.0
        a1 = a0 + (2.6 if i % 6 == 0 else 1.0)
        rm = ring_mask((N, N), (512 * s, 545 * s), (325 if i % 6 == 0 else 320) * s, (5 if i % 6 == 0 else 2) * s, a0, a1)
        layer = Image.new("RGBA", (N, N), rgba("#7ECBFF" if i % 3 else "#D77BFF", 85 if i % 6 == 0 else 48))
        tech_ring.alpha_composite(Image.composite(layer, Image.new("RGBA", (N, N)), rm))
    im.alpha_composite(tech_ring)

    cards = [
        (make_card(198, 310, "common", s), (362, 414), 21),
        (make_card(198, 310, "rare", s), (662, 414), -21),
        (make_card(214, 334, "prismatic", s), (512, 360), 0),
    ]
    for card, pos, angle in cards:
        rot = card.rotate(angle, resample=Image.Resampling.BICUBIC, expand=True)
        im.alpha_composite(rot, (int(pos[0] * s - rot.width / 2), int(pos[1] * s - rot.height / 2)))

    oc = (512 * s, 552 * s)
    orb_r = 192 * s
    ring_outer = ring_mask((N, N), oc, 222 * s, 26 * s)
    add_glow(im, ring_outer, "#B84CFF", 24 * s, 0.55)
    im.paste(Image.new("RGBA", (N, N), rgba("#090C1D")), (0, 0), ring_mask((N, N), oc, 230 * s, 48 * s))

    segments = [(-78, 18, PRISM), (42, 138, [(0, "#E45BFF"), (0.5, "#A457FF"), (1, "#5B9DFF")]), (162, 258, [(0, "#54B8FF"), (0.5, "#6CF2FF"), (1, "#8E8CFF")])]
    for a0, a1, stops in segments:
        sm = ring_mask((N, N), oc, 221 * s, 20 * s, a0, a1)
        im.paste(linear_gradient((N, N), stops, angle=0, metallic=True), (0, 0), sm)
    im.paste(linear_gradient((N, N), ICE_METAL), (0, 0), ring_mask((N, N), oc, 196 * s, 3 * s))

    for a, col in [(-90, "#8CF5FF"), (30, "#FFD166"), (150, "#E86BFF")]:
        rad = math.radians(a)
        nx, ny = oc[0] + 221 * s * math.cos(rad), oc[1] + 221 * s * math.sin(rad)
        node_m = poly_mask((N, N), bevel_hex(nx, ny, 17 * s, 0.05))
        add_glow(im, node_m, col, 10 * s, 0.8)
        d.polygon(bevel_hex(nx, ny, 14 * s, 0.05), fill=rgba(col), outline=rgba("#FFFFFF", 235), width=max(1, 2 * s))
        d.polygon(bevel_hex(nx, ny, 5 * s, 0.05), fill=rgba("#11152B"))

    orb = load_orb(source, int(orb_r * 2))
    im.alpha_composite(orb, (int(oc[0] - orb_r), int(oc[1] - orb_r)))
    d.ellipse((oc[0] - orb_r, oc[1] - orb_r, oc[0] + orb_r, oc[1] + orb_r), outline=rgba("#F2B8FF", 190), width=3 * s)
    arc_mask = ring_mask((N, N), oc, (orb_r - 5 * s), 5 * s, 195, 285)
    add_glow(im, arc_mask, "#B9F4FF", 5 * s, 0.8)
    im.paste(Image.new("RGBA", (N, N), rgba("#F4D7FF", 215)), (0, 0), arc_mask)

    hex_lat = bevel_hex(oc[0], oc[1], 132 * s, 0.0)
    d.line(hex_lat + [hex_lat[0]], fill=(220, 190, 255, 38), width=2 * s)

    if not tiny:
        by, bw, bh = 826 * s, 282 * s, 104 * s
        bx = 512 * s - bw / 2
        wing_col = rgba("#8AEAFF", 170)
        d.line([(bx - 96 * s, by + 34 * s), (bx - 22 * s, by + 34 * s), (bx - 10 * s, by + 20 * s)], fill=wing_col, width=3 * s)
        d.line([(bx + bw + 96 * s, by + 34 * s), (bx + bw + 22 * s, by + 34 * s), (bx + bw + 10 * s, by + 20 * s)], fill=wing_col, width=3 * s)
        bp = cut_rect(bx, by, bw, bh, 22 * s)
        bi = cut_rect(bx + 5 * s, by + 5 * s, bw - 10 * s, bh - 10 * s, 18 * s)
        bm = poly_mask((N, N), bp)
        add_glow(im, bm, "#A64DFF", 14 * s, 0.5)
        im.paste(linear_gradient((N, N), PRISM, angle=0, metallic=True), (0, 0), ImageChops.subtract(bm, poly_mask((N, N), bi)))
        im.paste(Image.new("RGBA", (N, N), rgba("#0D1126")), (0, 0), poly_mask((N, N), bi))

        f_mo = font_bahn(int(66 * s), 700, 100)
        f_sub = font_bahn(int(15 * s), 600, 100)
        tw_mo = tracked_width(d, "MO", f_mo, 6 * s)
        gradient_tracked_text(im, (512 * s - tw_mo / 2, by + 2 * s), "MO", f_mo, ICE_METAL, 6 * s, 0)
        tw_sub = tracked_width(d, "HEXCORE", f_sub, 3 * s)
        draw_tracked(d, (512 * s - tw_sub / 2, by + 68 * s), "HEXCORE", f_sub, rgba("#7FE8FF", 235), 3 * s)
    else:
        for i, col in enumerate(["#64E9FF", "#C45CFF", "#FFD166"]):
            px = (466 + i * 46) * s
            py = 854 * s
            d.polygon([(px, py - 12 * s), (px + 12 * s, py), (px, py + 12 * s), (px - 12 * s, py)], fill=rgba(col))

    return im.resize((size, size), Image.Resampling.LANCZOS)


def draw_chip(base: Image.Image, xy: tuple[int, int], w: int, title: str, en: str, col: str) -> None:
    x, y = xy
    d = ImageDraw.Draw(base)
    pts = cut_rect(x, y, w, 62, 14)
    d.polygon(pts, fill=(15, 20, 42, 235), outline=rgba(col, 150), width=2)
    d.polygon([(x + 24, y + 31), (x + 35, y + 20), (x + 46, y + 31), (x + 35, y + 42)], fill=rgba(col))
    f = font_bahn(25, 600, 100)
    draw_tracked(d, (x + 60, y + 15), en, f, rgba("#E6ECFF"), 2)
    fcn = font_cn(21, False)
    ew = tracked_width(d, en, f, 2)
    d.text((x + 66 + ew, y + 16), title, font=fcn, fill=rgba(col, 230))


def render_horizontal(emblem: Image.Image) -> Image.Image:
    W, H = 2560, 960
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    em = emblem.resize((900, 900), Image.Resampling.LANCZOS)
    im.alpha_composite(em, (32, 30))
    d = ImageDraw.Draw(im)

    f_eye = font_bahn(30, 600, 100)
    draw_tracked(d, (1000, 174), "MENTAL OMEGA 3.3.6  //  TACTICAL AUGMENT SYSTEM", f_eye, rgba("#B7C6EC"), 4)

    f_main = font_bahn(204, 700, 88)
    x0, y0 = 992, 232
    w_mo = gradient_tracked_text(im, (x0, y0), "MO", f_main, [(0, "#7AF4FF"), (0.55, "#9B85FF"), (1, "#E66BFF")], tracking=4, angle=0)
    d.polygon([(x0 + w_mo + 30, y0 + 32), (x0 + w_mo + 58, y0 + 32), (x0 + w_mo + 28, y0 + 168), (x0 + w_mo, y0 + 168)], fill=rgba("#FFD166"))
    gradient_tracked_text(im, (x0 + w_mo + 88, y0), "HEXTECH", f_main, [(0, "#FFFFFF"), (0.55, "#DCE6FF"), (1, "#C9B9FF")], tracking=3, angle=90)

    rule_y = 514
    rm = Image.new("L", (W, H), 0)
    rd = ImageDraw.Draw(rm)
    rd.polygon([(1000, rule_y), (2390, rule_y), (2374, rule_y + 6), (1000, rule_y + 6)], fill=255)
    im.paste(linear_gradient((W, H), PRISM, angle=0), (0, 0), rm)
    for px, col in [(1000, "#6CEEFF"), (1440, "#BA65FF"), (1880, "#FF82D1"), (2370, "#FFD166")]:
        d.polygon([(px, rule_y - 9), (px + 9, rule_y + 3), (px, rule_y + 15), (px - 9, rule_y + 3)], fill=rgba(col))

    f_cn = font_cn(60, True)
    draw_tracked(d, (998, 554), "心灵终结 · 海克斯卡牌扩展", f_cn, rgba("#F0F3FF"), 4)

    draw_chip(im, (1000, 680), 345, "普通", "COMMON", "#65E6FF")
    draw_chip(im, (1368, 680), 315, "稀有", "RARE", "#CF65FF")
    draw_chip(im, (1706, 680), 425, "炫彩", "PRISMATIC", "#FFD166")

    f_tag = font_bahn(25, 500, 100)
    draw_tracked(d, (1002, 785), "DRAFT  ·  EVOLVE  ·  DOMINATE", f_tag, rgba("#9AAAD0"), 5)
    return im


def hex_background(w: int, h: int) -> Image.Image:
    bg = linear_gradient((w, h), [(0, "#0D1328"), (0.5, "#080C1B"), (1, "#120B24")], angle=25)
    bg.alpha_composite(radial_glow((w, h), (w * 0.25, h * 0.22), 980, "#6426B8", 0.34))
    bg.alpha_composite(radial_glow((w, h), (w * 0.86, h * 0.75), 880, "#0C789B", 0.22))
    layer = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    for row in range(-2, int(h / 86) + 3):
        for col in range(-2, int(w / 100) + 3):
            x = col * 100 + (row % 2) * 50
            y = row * 86
            pts = bevel_hex(x, y, 52, 0.0)
            d.line(pts + [pts[0]], fill=(130, 145, 255, 14), width=1)
    bg.alpha_composite(layer)
    return bg


def panel(base: Image.Image, box: tuple[int, int, int, int]) -> None:
    x0, y0, x1, y1 = box
    sh = Image.new("RGBA", base.size, (0, 0, 0, 0))
    sd = ImageDraw.Draw(sh)
    sd.rounded_rectangle((x0, y0 + 8, x1, y1 + 8), 28, fill=(0, 0, 0, 170))
    base.alpha_composite(sh.filter(ImageFilter.GaussianBlur(14)))
    d = ImageDraw.Draw(base)
    d.rounded_rectangle(box, 28, fill=(13, 18, 37, 228), outline=(115, 118, 205, 70), width=2)


def render_preview(emblem: Image.Image, horizontal: Image.Image, tiny_emblem: Image.Image) -> Image.Image:
    W, H = 2400, 1800
    im = hex_background(W, H)
    d = ImageDraw.Draw(im)
    f_title = font_bahn(48, 700, 95)
    draw_tracked(d, (100, 62), "MO-HEXTECH  //  VISUAL IDENTITY", f_title, rgba("#EEF3FF"), 4)
    draw_tracked(d, (101, 126), "专属视觉标识  ·  心灵能量 × 六边形科技 × 三选一卡牌", font_cn(28, False), rgba("#9EADD1"), 2)

    panel(im, (90, 200, 2310, 980))
    hero = horizontal.resize((2020, 758), Image.Resampling.LANCZOS)
    im.alpha_composite(hero, (190, 210))

    panel(im, (90, 1020, 730, 1730))
    icon_big = emblem.resize((490, 490), Image.Resampling.LANCZOS)
    im.alpha_composite(icon_big, (165, 1050))
    d.text((135, 1560), "主徽记  /  PRIMARY MARK", font=font_cn(28, True), fill=rgba("#F1F4FF"))
    d.text((135, 1605), "透明底 · 适用于客户端图标 / 插件标识", font=font_cn(22, False), fill=rgba("#91A2C9"))

    panel(im, (770, 1020, 1510, 1730))
    d.text((815, 1058), "小尺寸适配与品质色", font=font_cn(28, True), fill=rgba("#F1F4FF"))
    d.text((815, 1105), "APP ICON SIZES  (ACTUAL PIXELS)", font=font_bahn(20, 600), fill=rgba("#8395BE"))
    x = 825
    for sz in (128, 64, 48, 32, 16):
        ic = (tiny_emblem if sz <= 32 else emblem).resize((sz, sz), Image.Resampling.LANCZOS)
        im.alpha_composite(ic, (x, 1180 + (128 - sz)))
        d.text((x, 1330), str(sz), font=font_bahn(22, 600), fill=rgba("#B9C6E8"))
        x += sz + 34

    for sz, px in [(32, 825), (16, 1035)]:
        ic = tiny_emblem.resize((sz, sz), Image.Resampling.LANCZOS).resize((sz * 4, sz * 4), Image.Resampling.NEAREST)
        im.alpha_composite(ic, (px, 1395))
    d.text((1245, 1420), "32 / 16 px", font=font_bahn(28, 700), fill=rgba("#E8EDFF"))
    d.text((1245, 1465), "像素级清晰", font=font_cn(24, False), fill=rgba("#91A2C9"))

    swatches = [("#6CEEFF", "心灵电弧 / 普通"), ("#B84DFF", "心灵能量 / 稀有"), ("#FFD166", "炫彩棱镜 / 跃迁"), ("#0E142A", "深空装甲底")]
    for i, (col, name) in enumerate(swatches):
        sx = 815 + (i % 2) * 345
        sy = 1575 + (i // 2) * 68
        d.rounded_rectangle((sx, sy, sx + 48, sy + 44), 8, fill=rgba(col), outline=(255, 255, 255, 90))
        d.text((sx + 62, sy + 7), name, font=font_cn(20, False), fill=rgba("#DCE4FA"))

    panel(im, (1550, 1020, 2310, 1730))
    d.text((1595, 1058), "设计构成  /  DESIGN DNA", font=font_cn(28, True), fill=rgba("#F1F4FF"))
    items = [
        ("01", "紫色心灵能量球", ("保留 clienticon 的心灵旋涡与闪电，", "直接呼应 Mental Omega。"), "#C55BFF"),
        ("02", "倒角六边形科技护盾", ("对应 HEX / Hextech 与 T2–T3.5", "科技节点的构筑核心。"), "#64E8FF"),
        ("03", "三卡扇面与三段光环", ("三选一抽牌机制入标，融合普通、", "稀有、炫彩三档品质色。"), "#FFD166"),
        ("04", "MO · HEXCORE 铭牌", ("点明 MO 海克斯身份；16/32 px", "自动切换无字精简徽记。"), "#8E9BFF"),
    ]
    for i, (num, title, lines, col) in enumerate(items):
        yy = 1130 + i * 142
        d.polygon(bevel_hex(1635, yy + 30, 28, 0.06), fill=(18, 24, 50, 255), outline=rgba(col, 230))
        fnum = font_bahn(21, 700)
        tw = d.textlength(num, font=fnum)
        d.text((1635 - tw / 2, yy + 17), num, font=fnum, fill=rgba("#F4F7FF"))
        d.text((1685, yy), title, font=font_cn(27, True), fill=rgba("#EDF1FF"))
        for j, line in enumerate(lines):
            d.text((1685, yy + 43 + j * 29), line, font=font_cn(20, False), fill=rgba("#A8B6DA"))
    return im


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=BRAND_DIR / "clienticon-source.ico")
    parser.add_argument("--out-dir", type=Path, default=BRAND_DIR)
    args = parser.parse_args()
    out = args.out_dir
    out.mkdir(parents=True, exist_ok=True)

    emblem = render_emblem(args.source, 1024)
    emblem.save(out / "mo-hextech-icon.png")

    master = render_emblem(args.source, 1024, tiny=True)
    sizes = [16, 24, 32, 48, 64, 72, 96, 128, 256]
    ico_images = []
    for sz in sizes:
        base = master if sz <= 32 else emblem
        ic = base.resize((sz, sz), Image.Resampling.LANCZOS)
        if sz <= 32:
            ic = ic.filter(ImageFilter.UnsharpMask(radius=0.6, percent=85, threshold=2))
        ico_images.append(ic)
    import io
    import struct
    png_frames = []
    for ic in ico_images:
        buf = io.BytesIO()
        ic.save(buf, format="PNG", optimize=True)
        png_frames.append(buf.getvalue())
    header = struct.pack("<HHH", 0, 1, len(png_frames))
    offset = 6 + 16 * len(png_frames)
    entries = bytearray()
    for ic, data in zip(ico_images, png_frames):
        entries += struct.pack("<BBBBHHII", ic.width & 255, ic.height & 255, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    (out / "clienticon.ico").write_bytes(header + bytes(entries) + b"".join(png_frames))

    horizontal = render_horizontal(emblem)
    horizontal.save(out / "mo-hextech-logo.png")
    preview = render_preview(emblem, horizontal, master)
    preview.save(out / "mo-hextech-preview.png")
    print("Wrote MO-Hextech brand assets.")


if __name__ == "__main__":
    main()
