#!/usr/bin/env python3
"""Pure-Python procedural PS Vita LiveArea generator for Never Gone (NVGN00001).

Generates Vita-compatible 8-bit indexed palette ("8-bit colormap") PNG assets
(no external pip dependencies required — uses Python 3 stdlib only) styled with
a gothic blood-moon, midnight obsidian, tarnished silver, and crimson palette,
featuring an anti-aliased SDF blood moon + gothic rapier crest and crisp pixel
lettering.

PS Vita ScePromoterUtil / VitaShell strictly requires 8-bit indexed PNGs
(IHDR bit_depth=8, color_type=3, PLTE <= 256 RGB entries); RGB truecolor PNGs
fail installation with error 0x8010113D.

Outputs:
  - sce_sys/icon0.png                      (128x128, 8-bit colormap)
  - sce_sys/pic0.png                       (960x544, 8-bit colormap)
  - sce_sys/livearea/contents/bg.png       (840x500, 8-bit colormap)
  - sce_sys/livearea/contents/startup.png  (280x158, 8-bit colormap)
  - sce_sys/livearea/contents/template.xml
"""

from __future__ import annotations

import argparse
from collections import Counter
import heapq
import math
import os
import struct
import sys
import xml.etree.ElementTree as ET
import zlib
from typing import Dict, List, Optional, Tuple

TEMPLATE_XML = """<?xml version="1.0" encoding="utf-8"?>
<livearea style="a1" format-ver="01.00" content-rev="1">
  <livearea-background>
    <image>bg.png</image>
  </livearea-background>
  <gate>
    <startup-image>startup.png</startup-image>
  </gate>
</livearea>
"""

# Crisp 5x7 uppercase bitmap font for clean gothic pixel lettering
FONT_5X7: Dict[str, List[str]] = {
    "A": [
        "01110",
        "10001",
        "10001",
        "11111",
        "10001",
        "10001",
        "10001",
    ],
    "E": [
        "11111",
        "10000",
        "10000",
        "11110",
        "10000",
        "10000",
        "11111",
    ],
    "G": [
        "01111",
        "10000",
        "10000",
        "10111",
        "10001",
        "10001",
        "01110",
    ],
    "I": [
        "11111",
        "00100",
        "00100",
        "00100",
        "00100",
        "00100",
        "11111",
    ],
    "N": [
        "10001",
        "11001",
        "10101",
        "10011",
        "10001",
        "10001",
        "10001",
    ],
    "O": [
        "01110",
        "10001",
        "10001",
        "10001",
        "10001",
        "10001",
        "01110",
    ],
    "P": [
        "11110",
        "10001",
        "10001",
        "11110",
        "10000",
        "10000",
        "10000",
    ],
    "R": [
        "11110",
        "10001",
        "10001",
        "11110",
        "10100",
        "10010",
        "10001",
    ],
    "S": [
        "01111",
        "10000",
        "10000",
        "01110",
        "00001",
        "00001",
        "11110",
    ],
    "T": [
        "11111",
        "00100",
        "00100",
        "00100",
        "00100",
        "00100",
        "00100",
    ],
    "V": [
        "10001",
        "10001",
        "10001",
        "10001",
        "10001",
        "01010",
        "00100",
    ],
    "0": [
        "01110",
        "10011",
        "10101",
        "10101",
        "11001",
        "10001",
        "01110",
    ],
    "1": [
        "00100",
        "01100",
        "00100",
        "00100",
        "00100",
        "00100",
        "01110",
    ],
    "9": [
        "01110",
        "10001",
        "10001",
        "01111",
        "00001",
        "00001",
        "01110",
    ],
    " ": [
        "000",
        "000",
        "000",
        "000",
        "000",
        "000",
        "000",
    ],
}


def clamp_u8(v: float) -> int:
    if v <= 0.0:
        return 0
    if v >= 255.0:
        return 255
    return int(v + 0.5)


def smoothstep(edge0: float, edge1: float, x: float) -> float:
    if edge0 == edge1:
        return 0.0
    t = (x - edge0) / (edge1 - edge0)
    if t <= 0.0:
        return 0.0
    if t >= 1.0:
        return 1.0
    return t * t * (3.0 - 2.0 * t)


def mix_rgb(
    c0: Tuple[float, float, float],
    c1: Tuple[float, float, float],
    t: float,
) -> Tuple[float, float, float]:
    inv = 1.0 - t
    return (
        c0[0] * inv + c1[0] * t,
        c0[1] * inv + c1[1] * t,
        c0[2] * inv + c1[2] * t,
    )


class CanvasRGB:
    """Lightweight 8-bit RGB framebuffer backed by a flat bytearray."""

    def __init__(self, width: int, height: int) -> None:
        self.w = width
        self.h = height
        self.buf = bytearray(width * height * 3)

    def blend_px(self, x: int, y: int, r: float, g: float, b: float, a: float) -> None:
        if x < 0 or x >= self.w or y < 0 or y >= self.h or a <= 0.0:
            return
        idx = (y * self.w + x) * 3
        if a >= 0.999:
            self.buf[idx] = clamp_u8(r)
            self.buf[idx + 1] = clamp_u8(g)
            self.buf[idx + 2] = clamp_u8(b)
            return
        inv = 1.0 - a
        self.buf[idx] = clamp_u8(self.buf[idx] * inv + r * a)
        self.buf[idx + 1] = clamp_u8(self.buf[idx + 1] * inv + g * a)
        self.buf[idx + 2] = clamp_u8(self.buf[idx + 2] * inv + b * a)

    def fill_rect(
        self,
        x0: int,
        y0: int,
        x1: int,
        y1: int,
        color: Tuple[float, float, float],
        alpha: float = 1.0,
    ) -> None:
        x0 = max(0, x0)
        y0 = max(0, y0)
        x1 = min(self.w, x1)
        y1 = min(self.h, y1)
        if x0 >= x1 or y0 >= y1:
            return
        r, g, b = color
        if alpha >= 0.999:
            row_bytes = bytes((clamp_u8(r), clamp_u8(g), clamp_u8(b))) * (x1 - x0)
            stride = self.w * 3
            for y in range(y0, y1):
                start = y * stride + x0 * 3
                self.buf[start : start + len(row_bytes)] = row_bytes
        else:
            for y in range(y0, y1):
                for x in range(x0, x1):
                    self.blend_px(x, y, r, g, b, alpha)

    def draw_backdrop(
        self,
        glow_cx: float,
        glow_cy: float,
        glow_rx: float,
        glow_ry: float,
        crimson_peak: Tuple[float, float, float],
        gothic_arches: bool = False,
    ) -> None:
        """Render dark gothic midnight-to-blood-moon radial backdrop with subtle cathedral ribs."""
        w, h = self.w, self.h
        buf = self.buf
        inv_rx = 1.0 / max(1.0, glow_rx)
        inv_ry = 1.0 / max(1.0, glow_ry)
        inv_w = 1.0 / max(1, w - 1)
        inv_h = 1.0 / max(1, h - 1)

        dx2_arr = [((x - glow_cx) * inv_rx) ** 2 for x in range(w)]
        vx_arr = [((x * inv_w) * 2.0 - 1.0) ** 2 for x in range(w)]
        arch_arr = [0.0] * w
        if gothic_arches:
            for x in range(w):
                u = (x * inv_w) * 7.0
                rib = abs((u % 1.0) - 0.5)
                arch_arr[x] = 1.0 if rib > 0.45 else 0.0

        pr, pg, pb = crimson_peak
        base_r, base_g, base_b = 9.0, 7.0, 15.0

        for y in range(h):
            dy2 = ((y - glow_cy) * inv_ry) ** 2
            vy = ((y * inv_h) * 2.0 - 1.0) ** 2
            row_off = y * w * 3
            band = 0.028 * math.sin(y * 0.085)
            arch_fade = 0.0
            if gothic_arches:
                yt = y * inv_h
                arch_fade = 0.16 * (1.0 - smoothstep(0.50, 0.94, yt))

            for x in range(w):
                d2 = dx2_arr[x] + dy2
                glow = 1.0 / (1.0 + d2 * 1.85)
                glow = glow * glow
                vig = 1.0 - 0.52 * min(1.0, (vx_arr[x] * 0.65 + vy * 0.55))
                tex = 0.022 if ((x + y) & 3) == 0 else -0.010
                scale = max(0.0, vig + band + tex)
                if gothic_arches and arch_arr[x] > 0.5:
                    scale *= 1.0 - arch_fade

                r = (base_r + (pr - base_r) * glow) * scale
                g = (base_g + (pg - base_g) * glow) * scale
                b = (base_b + (pb - base_b) * glow) * scale

                idx = row_off + x * 3
                buf[idx] = clamp_u8(r)
                buf[idx + 1] = clamp_u8(g)
                buf[idx + 2] = clamp_u8(b)

    def draw_ornate_frame(self, margin: int, thick: int) -> None:
        """Draw double wrought-iron & crimson-silver gothic border with corner rivets."""
        w, h = self.w, self.h
        iron = (112.0, 108.0, 124.0)
        silver = (212.0, 206.0, 222.0)
        crimson = (168.0, 24.0, 38.0)
        dark = (20.0, 12.0, 22.0)

        m = margin
        t = max(1, thick)
        self.fill_rect(m, m, w - m, m + t, iron)
        self.fill_rect(m, h - m - t, w - m, h - m, iron)
        self.fill_rect(m, m, m + t, h - m, iron)
        self.fill_rect(w - m - t, m, w - m, h - m, iron)

        im = m + t + max(1, t // 2)
        gt = max(1, t // 2)
        self.fill_rect(m + t, m + t, w - m - t, im, dark, 0.78)
        self.fill_rect(im, im, w - im, im + gt, silver, 0.85)
        self.fill_rect(im, h - im - gt, w - im, h - im, silver, 0.85)
        self.fill_rect(im, im, im + gt, h - im, silver, 0.85)
        self.fill_rect(w - im - gt, im, w - im, h - im, silver, 0.85)

        cs = max(3, t * 2 + 1)
        corners = [
            (m + cs, m + cs),
            (w - 1 - m - cs, m + cs),
            (m + cs, h - 1 - m - cs),
            (w - 1 - m - cs, h - 1 - m - cs),
        ]
        for cx, cy in corners:
            for dy in range(-cs, cs + 1):
                for dx in range(-cs, cs + 1):
                    md = abs(dx) + abs(dy)
                    if md <= cs:
                        col = crimson if md <= cs - 2 else silver
                        self.blend_px(cx + dx, cy + dy, col[0], col[1], col[2], 0.95)


def sd_box(px: float, py: float, bx: float, by: float) -> float:
    dx = abs(px) - bx
    dy = abs(py) - by
    ox = dx if dx > 0.0 else 0.0
    oy = dy if dy > 0.0 else 0.0
    inside = min(max(dx, dy), 0.0)
    return math.hypot(ox, oy) + inside


def draw_crest_emblem(canvas: CanvasRGB, cx: float, cy: float, radius: float) -> None:
    """Draw anti-aliased SDF Never Gone blood moon, gothic filigree ring, and crimson-hilted blade."""
    x0 = max(0, int(cx - radius * 1.40))
    x1 = min(canvas.w, int(cx + radius * 1.40) + 1)
    y0 = max(0, int(cy - radius * 1.40))
    y1 = min(canvas.h, int(cy + radius * 1.40) + 1)

    inv_r = 1.0 / max(1.0, radius)
    aa = 1.5 * inv_r

    moon_hi = (232.0, 44.0, 56.0)
    moon_mid = (158.0, 18.0, 30.0)
    moon_dk = (66.0, 8.0, 18.0)
    silver_hi = (242.0, 238.0, 248.0)
    silver_mid = (164.0, 160.0, 178.0)
    silver_dk = (74.0, 70.0, 88.0)
    gold_hi = (236.0, 198.0, 128.0)
    gold_dk = (118.0, 78.0, 42.0)

    for y in range(y0, y1):
        ny = (y - cy) * inv_r
        for x in range(x0, x1):
            nx = (x - cx) * inv_r
            r = math.hypot(nx, ny)

            # 1. Blood-moon outer halo
            if r < 1.32:
                halo_a = 0.34 * (1.0 - smoothstep(0.68, 1.32, r))
                canvas.blend_px(x, y, 184.0, 18.0, 32.0, halo_a)

            # 2. Blood-moon disc with subtle crescent shadow eclipse
            d_moon = r - 0.80
            if d_moon < aa:
                cov = 1.0 - smoothstep(-aa, aa, d_moon)
                shade = max(0.0, min(1.0, 0.72 - 0.42 * nx - 0.32 * ny))
                col = mix_rgb(moon_dk, moon_hi, shade)
                # Subtle gothic eclipse bite on upper-right
                d_ecl = math.hypot(nx - 0.34, ny + 0.16) - 0.62
                if d_ecl < 0.08:
                    ecl_t = 1.0 - smoothstep(-0.18, 0.08, d_ecl)
                    col = mix_rgb(col, (18.0, 8.0, 18.0), 0.72 * ecl_t)
                # Moon surface crimson veins
                vein = 0.5 + 0.5 * math.sin(nx * 11.0 + math.cos(ny * 9.0) * 1.4)
                col = mix_rgb(col, moon_mid, 0.18 * vein)
                canvas.blend_px(x, y, col[0], col[1], col[2], cov)

            # 3. Gothic silver filigree ring with four cardinal spikes
            d_ring = abs(r - 0.84) - 0.045
            if d_ring < aa:
                cov = 1.0 - smoothstep(-aa, aa, d_ring)
                lit = max(0.0, min(1.0, 0.65 - 0.35 * nx - 0.35 * ny))
                col = mix_rgb(silver_dk, silver_hi, lit)
                canvas.blend_px(x, y, col[0], col[1], col[2], cov)

            # 4. Vampire-hunter bat-wing gothic crossguard silhouette at ny ~ -0.36
            ax = abs(nx)
            wing_y = ny - (-0.36) + 0.22 * (ax * ax) - 0.09 * math.sin(min(1.0, ax * 1.6) * math.pi)
            wing_half_h = max(0.015, 0.070 * (1.0 - ax * 0.75))
            d_wing = max(ax - 0.68, abs(wing_y) - wing_half_h)
            if d_wing < aa:
                cov = 1.0 - smoothstep(-aa, aa, d_wing)
                lit = max(0.0, min(1.0, 0.75 - 0.45 * (wing_y / max(0.02, wing_half_h)) - 0.20 * nx))
                col = mix_rgb(gold_dk, gold_hi, lit)
                canvas.blend_px(x, y, col[0], col[1], col[2], cov)

            # 5. Slender gothic blade (ny in [-0.36, +1.18])
            if -0.38 <= ny <= 1.22:
                if ny <= 0.78:
                    bw = 0.092 - 0.028 * ((ny + 0.36) / 1.14)
                else:
                    bw = max(0.0, 0.064 * (1.0 - (ny - 0.78) / 0.40))
                d_blade = max(ax - bw, -0.36 - ny, ny - 1.18)
                if d_blade < aa:
                    cov = 1.0 - smoothstep(-aa, aa, d_blade)
                    if ax < 0.016 and ny < 0.72:
                        col = (128.0, 18.0, 28.0)  # Crimson fuller channel
                    elif nx < 0.0:
                        edge_t = smoothstep(0.01, max(0.02, bw), ax)
                        col = mix_rgb(silver_mid, silver_hi, 0.45 + 0.55 * edge_t)
                    else:
                        edge_t = smoothstep(0.01, max(0.02, bw), ax)
                        col = mix_rgb(silver_dk, silver_mid, 0.35 + 0.55 * edge_t)
                    canvas.blend_px(x, y, col[0], col[1], col[2], cov)

            # 6. Hilt grip (ny in [-0.88, -0.40])
            d_grip = sd_box(nx, ny - (-0.64), 0.044, 0.24)
            if d_grip < aa:
                cov = 1.0 - smoothstep(-aa, aa, d_grip)
                wrap = 0.5 + 0.5 * math.sin((ny * 44.0) + nx * 6.0)
                col = mix_rgb((46.0, 10.0, 18.0), (146.0, 26.0, 38.0), wrap * 0.65)
                canvas.blend_px(x, y, col[0], col[1], col[2], cov)

            # 7. Central ruby gem at crossguard + gothic diamond pommel
            d_gem = math.hypot(nx, ny - (-0.36)) - 0.060
            if d_gem < aa:
                cov = 1.0 - smoothstep(-aa, aa, d_gem)
                gem_col = mix_rgb((248.0, 52.0, 62.0), (104.0, 8.0, 18.0), max(0.0, (nx + (ny + 0.36)) * 6.0))
                canvas.blend_px(x, y, gem_col[0], gem_col[1], gem_col[2], cov)

            d_pommel = (abs(nx) * 1.10 + abs(ny - (-0.96)) * 0.90) - 0.12
            if d_pommel < aa:
                cov = 1.0 - smoothstep(-aa, aa, d_pommel)
                shade = max(0.0, min(1.0, 0.72 - nx * 2.2 - (ny + 0.96) * 2.0))
                col = mix_rgb(gold_dk, gold_hi, shade)
                canvas.blend_px(x, y, col[0], col[1], col[2], cov)


def measure_text(text: str, scale: int, letter_gap: int = 1) -> Tuple[int, int]:
    """Return (width_px, height_px) of rendered pixel text."""
    total_units = 0
    for i, ch in enumerate(text.upper()):
        glyph = FONT_5X7.get(ch, FONT_5X7[" "])
        total_units += len(glyph[0])
        if i + 1 < len(text):
            total_units += letter_gap
    return total_units * scale, 7 * scale


def draw_pixel_text(
    canvas: CanvasRGB,
    text: str,
    cx: int,
    top_y: int,
    scale: int,
    letter_gap: int = 1,
    top_color: Tuple[float, float, float] = (244.0, 236.0, 240.0),
    bot_color: Tuple[float, float, float] = (182.0, 48.0, 62.0),
    shadow_offset: int = 2,
) -> None:
    """Draw crisp centered pixel lettering with dark drop shadow & bone-to-crimson gradient."""
    tw, _th = measure_text(text, scale, letter_gap=letter_gap)
    start_x = cx - tw // 2
    cursor_x = start_x

    for ch in text.upper():
        glyph = FONT_5X7.get(ch, FONT_5X7[" "])
        gw = len(glyph[0])
        for row_i, row_str in enumerate(glyph):
            t = row_i / max(1, len(glyph) - 1)
            col = mix_rgb(top_color, bot_color, t)
            py = top_y + row_i * scale
            for col_i, bit in enumerate(row_str):
                if bit == "1":
                    px = cursor_x + col_i * scale
                    if shadow_offset > 0:
                        canvas.fill_rect(
                            px + shadow_offset,
                            py + shadow_offset,
                            px + scale + shadow_offset,
                            py + scale + shadow_offset,
                            (6.0, 3.0, 8.0),
                            alpha=0.90,
                        )
                    canvas.fill_rect(px, py, px + scale, py + scale, col, alpha=1.0)
        cursor_x += (gw + letter_gap) * scale


def draw_divider(canvas: CanvasRGB, cx: int, y: int, half_len: int, thick: int = 2) -> None:
    """Draw a tapering silver-crimson ornamental rule with central ruby diamond."""
    silver = (218.0, 212.0, 228.0)
    crimson = (182.0, 24.0, 38.0)
    for dx in range(-half_len, half_len + 1):
        t = abs(dx) / max(1, half_len)
        a = (1.0 - t * t) * 0.92
        col = mix_rgb(silver, crimson, t * 0.75)
        for dy in range(thick):
            canvas.blend_px(cx + dx, y + dy, col[0], col[1], col[2], a)
    ds = thick + 2
    for dy in range(-ds, ds + 1):
        for dx in range(-ds, ds + 1):
            if abs(dx) + abs(dy) <= ds:
                canvas.blend_px(cx + dx, y + dy, 232.0, 46.0, 58.0, 0.98)


_PERCEPT_W = (3, 4, 2)


def _box_stats(
    items: List[Tuple[int, int, int, int, float]],
) -> Tuple[float, int, float, int]:
    """Compute (weighted_sse, split_axis, split_mean, total_count) for a color box."""
    if len(items) <= 1:
        cnt = items[0][3] if items else 0
        return 0.0, 0, 0.0, cnt

    wr, wg, wb = _PERCEPT_W
    tw = 0.0
    sr = sg = sb = 0.0
    tcnt = 0
    for r, g, b, cnt, w in items:
        tw += w
        sr += r * w
        sg += g * w
        sb += b * w
        tcnt += cnt

    if tw <= 0.0:
        return 0.0, 0, 0.0, tcnt

    inv_w = 1.0 / tw
    mr = sr * inv_w
    mg = sg * inv_w
    mb = sb * inv_w

    vr = vg = vb = 0.0
    for r, g, b, _cnt, w in items:
        dr = r - mr
        dg = g - mg
        db = b - mb
        vr += w * dr * dr
        vg += w * dg * dg
        vb += w * db * db

    vr *= wr
    vg *= wg
    vb *= wb
    sse = vr + vg + vb

    if vr >= vg and vr >= vb:
        return sse, 0, mr, tcnt
    if vg >= vb:
        return sse, 1, mg, tcnt
    return sse, 2, mb, tcnt


def _build_palette_median_cut(
    hist: Dict[Tuple[int, int, int], int],
    max_colors: int = 256,
) -> List[Tuple[int, int, int]]:
    """Build a <=max_colors RGB palette using variance-minimizing median-cut."""
    if max_colors < 1 or max_colors > 256:
        raise ValueError(f"max_colors must be in 1..256, got {max_colors}")

    if not hist:
        return [(0, 0, 0)]

    if len(hist) <= max_colors:
        palette = list(hist.keys())
        palette.sort(key=lambda c: (0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2], c))
        return palette

    root_items: List[Tuple[int, int, int, int, float]] = [
        (r, g, b, cnt, float(cnt) ** 0.72) for (r, g, b), cnt in hist.items()
    ]
    sse, axis, mean, _tcnt = _box_stats(root_items)

    heap: List[Tuple[float, int, int, float, List[Tuple[int, int, int, int, float]]]] = [
        (-sse, 0, axis, mean, root_items)
    ]
    next_id = 1
    finished: List[List[Tuple[int, int, int, int, float]]] = []

    while heap and (len(heap) + len(finished)) < max_colors:
        neg_sse, _bid, axis, mean, items = heapq.heappop(heap)
        if neg_sse >= 0.0 or len(items) <= 1:
            finished.append(items)
            continue

        left = [it for it in items if it[axis] <= mean]
        right = [it for it in items if it[axis] > mean]
        if not left or not right:
            items_sorted = sorted(items, key=lambda it: it[axis])
            mid = len(items_sorted) // 2
            left = items_sorted[:mid]
            right = items_sorted[mid:]

        for child in (left, right):
            c_sse, c_axis, c_mean, _c_cnt = _box_stats(child)
            heapq.heappush(heap, (-c_sse, next_id, c_axis, c_mean, child))
            next_id += 1

    all_boxes = finished + [entry[4] for entry in heap]
    seen: set[Tuple[int, int, int]] = set()
    palette: List[Tuple[int, int, int]] = []
    for box in all_boxes:
        tcnt = 0
        sr = sg = sb = 0
        for r, g, b, cnt, _w in box:
            sr += r * cnt
            sg += g * cnt
            sb += b * cnt
            tcnt += cnt
        if tcnt <= 0:
            continue
        rgb = (
            clamp_u8(sr / tcnt),
            clamp_u8(sg / tcnt),
            clamp_u8(sb / tcnt),
        )
        if rgb not in seen:
            seen.add(rgb)
            palette.append(rgb)

    if not palette:
        palette.append((0, 0, 0))

    palette.sort(key=lambda c: (0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2], c))
    return palette[:max_colors]


_KDNode = Optional[Tuple[int, int, int, int, int, int, object, object]]


def _build_kdtree(
    entries: List[Tuple[int, int, int, int]],
    depth: int = 0,
) -> _KDNode:
    if not entries:
        return None
    axis = depth % 3
    entries.sort(key=lambda e: e[axis])
    mid = len(entries) // 2
    r, g, b, idx = entries[mid]
    left = _build_kdtree(entries[:mid], depth + 1)
    right = _build_kdtree(entries[mid + 1 :], depth + 1)
    return (axis, entries[mid][axis], r, g, b, idx, left, right)


def _kdtree_nearest(
    root: _KDNode,
    qr: int,
    qg: int,
    qb: int,
) -> int:
    """Exact nearest-neighbor search in perceptual weighted RGB space."""
    wr, wg, wb = _PERCEPT_W
    best_idx = 0
    best_d = 1 << 30
    q = (qr, qg, qb)
    stack: List[Tuple[_KDNode, int]] = [(root, 0)]

    while stack:
        node, min_possible = stack.pop()
        if node is None or min_possible >= best_d:
            continue

        axis, split_val, nr, ng, nb, nidx, left, right = node  # type: ignore[misc]
        dr = qr - nr
        dg = qg - ng
        db = qb - nb
        d = wr * dr * dr + wg * dg * dg + wb * db * db
        if d < best_d:
            best_d = d
            best_idx = nidx
            if d == 0:
                return best_idx

        diff = q[axis] - split_val
        plane_d = _PERCEPT_W[axis] * diff * diff
        if diff <= 0:
            if right is not None and plane_d < best_d:
                stack.append((right, plane_d))  # type: ignore[arg-type]
            if left is not None:
                stack.append((left, 0))  # type: ignore[arg-type]
        else:
            if left is not None and plane_d < best_d:
                stack.append((left, plane_d))  # type: ignore[arg-type]
            if right is not None:
                stack.append((right, 0))  # type: ignore[arg-type]

    return best_idx


def quantize_canvas_indexed(
    canvas: CanvasRGB,
    max_colors: int = 256,
) -> Tuple[List[Tuple[int, int, int]], bytearray]:
    """Quantize CanvasRGB to <=256 colors with subtle serpentine Floyd-Steinberg dithering."""
    w, h = canvas.w, canvas.h
    raw_bytes = bytes(canvas.buf)
    hist = Counter(zip(raw_bytes[0::3], raw_bytes[1::3], raw_bytes[2::3]))
    palette = _build_palette_median_cut(hist, max_colors=max_colors)

    indices = bytearray(w * h)

    if len(hist) <= max_colors:
        exact_map = {rgb: i for i, rgb in enumerate(palette)}
        for pix, rgb in enumerate(zip(raw_bytes[0::3], raw_bytes[1::3], raw_bytes[2::3])):
            indices[pix] = exact_map[rgb]
        return palette, indices

    kd_entries = [(r, g, b, i) for i, (r, g, b) in enumerate(palette)]
    kdtree = _build_kdtree(kd_entries)
    cache: Dict[Tuple[int, int, int], int] = {rgb: i for i, rgb in enumerate(palette)}
    buf = canvas.buf

    row_len = w + 2
    curr_r = [0] * row_len
    curr_g = [0] * row_len
    curr_b = [0] * row_len
    next_r = [0] * row_len
    next_g = [0] * row_len
    next_b = [0] * row_len

    for y in range(h):
        next_r[:] = [0] * row_len
        next_g[:] = [0] * row_len
        next_b[:] = [0] * row_len

        row_pix = y * w
        row_byte = row_pix * 3
        if (y & 1) == 0:
            x_iter = range(w)
            step = 1
        else:
            x_iter = range(w - 1, -1, -1)
            step = -1

        for x in x_iter:
            ex = x + 1
            p = row_byte + x * 3

            r = buf[p] + ((curr_r[ex] + 8) >> 4)
            r = 0 if r < 0 else (255 if r > 255 else r)

            g = buf[p + 1] + ((curr_g[ex] + 8) >> 4)
            g = 0 if g < 0 else (255 if g > 255 else g)

            b = buf[p + 2] + ((curr_b[ex] + 8) >> 4)
            b = 0 if b < 0 else (255 if b > 255 else b)

            key = (r, g, b)
            idx = cache.get(key)
            if idx is None:
                idx = _kdtree_nearest(kdtree, r, g, b)
                cache[key] = idx

            indices[row_pix + x] = idx
            pr, pg, pb = palette[idx]

            dr = r - pr
            dg = g - pg
            db = b - pb

            if dr or dg or db:
                dr = 20 if dr > 20 else (-20 if dr < -20 else dr)
                dg = 20 if dg > 20 else (-20 if dg < -20 else dg)
                db = 20 if db > 20 else (-20 if db < -20 else db)

                ex_fwd = ex + step
                ex_bwd = ex - step

                curr_r[ex_fwd] += dr * 5
                curr_g[ex_fwd] += dg * 5
                curr_b[ex_fwd] += db * 5

                next_r[ex_bwd] += dr * 2
                next_g[ex_bwd] += dg * 2
                next_b[ex_bwd] += db * 2

                next_r[ex] += dr * 4
                next_g[ex] += dg * 4
                next_b[ex] += db * 4

                next_r[ex_fwd] += dr
                next_g[ex_fwd] += dg
                next_b[ex_fwd] += db

        curr_r, next_r = next_r, curr_r
        curr_g, next_g = next_g, curr_g
        curr_b, next_b = next_b, curr_b

    return palette, indices


def png_chunk(chunk_type: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(chunk_type)
    crc = zlib.crc32(data, crc) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", crc)


def save_indexed_png(canvas: CanvasRGB, out_path: str, max_colors: int = 256) -> int:
    """Encode CanvasRGB to a valid 8-bit indexed PNG (color type 3, bit depth 8, PLTE <= 256)."""
    w, h = canvas.w, canvas.h
    palette, indices = quantize_canvas_indexed(canvas, max_colors=max_colors)
    if not (1 <= len(palette) <= 256):
        raise ValueError(f"Invalid palette length {len(palette)} (expected 1..256)")

    row_stride = w + 1
    raw = bytearray(row_stride * h)
    for y in range(h):
        dst = y * row_stride
        raw[dst] = 0  # Filter type 0 = None
        src = y * w
        raw[dst + 1 : dst + row_stride] = indices[src : src + w]

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)
    plte = bytes(channel for rgb in palette for channel in rgb)
    idat = zlib.compress(bytes(raw), level=9)

    png_bytes = (
        b"\x89PNG\r\n\x1a\n"
        + png_chunk(b"IHDR", ihdr)
        + png_chunk(b"PLTE", plte)
        + png_chunk(b"IDAT", idat)
        + png_chunk(b"IEND", b"")
    )

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(png_bytes)
    return len(palette)


def verify_png_ihdr(path: str, expected_w: int, expected_h: int) -> Tuple[int, int, int, int, int]:
    """Strictly validate PNG signature, IHDR (8-bit indexed colormap), PLTE, IDAT, IEND & CRCs."""
    if not os.path.isfile(path):
        raise ValueError(f"{path}: file does not exist")

    with open(path, "rb") as f:
        data = f.read()

    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: invalid PNG signature")

    pos = 8
    total_len = len(data)
    ihdr_info: Optional[Tuple[int, int, int, int]] = None
    plte_entries: Optional[int] = None
    idat_parts: List[bytes] = []
    seen_iend = False
    chunk_index = 0

    while pos < total_len:
        if pos + 12 > total_len:
            raise ValueError(f"{path}: truncated PNG chunk header at offset {pos}")
        chunk_len, chunk_type = struct.unpack(">I4s", data[pos : pos + 8])
        data_start = pos + 8
        data_end = data_start + chunk_len
        crc_end = data_end + 4
        if crc_end > total_len:
            raise ValueError(f"{path}: truncated PNG chunk {chunk_type!r} at offset {pos}")

        chunk_data = data[data_start:data_end]
        (stored_crc,) = struct.unpack(">I", data[data_end:crc_end])
        calc_crc = zlib.crc32(chunk_data, zlib.crc32(chunk_type)) & 0xFFFFFFFF
        if stored_crc != calc_crc:
            raise ValueError(
                f"{path}: CRC mismatch in chunk {chunk_type!r} "
                f"(stored=0x{stored_crc:08x}, calc=0x{calc_crc:08x})"
            )

        if chunk_index == 0:
            if chunk_type != b"IHDR" or chunk_len != 13:
                raise ValueError(f"{path}: invalid IHDR chunk ({chunk_type!r}, len={chunk_len})")
            w, h, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", chunk_data)
            if (w, h) != (expected_w, expected_h):
                raise ValueError(f"{path}: dimensions {w}x{h} != expected {expected_w}x{expected_h}")
            if bit_depth != 8:
                raise ValueError(
                    f"{path}: bit depth {bit_depth} != 8 (PS Vita LiveArea requires 8-bit colormap PNG)"
                )
            if color_type != 3:
                raise ValueError(
                    f"{path}: color type {color_type} != 3 "
                    f"(PS Vita LiveArea strictly requires 8-bit indexed colormap PNG; "
                    f"non-indexed PNGs cause VitaShell Error 0x8010113D)"
                )
            if comp != 0 or filt != 0 or interlace != 0:
                raise ValueError(
                    f"{path}: unexpected PNG flags comp={comp} filt={filt} interlace={interlace}"
                )
            ihdr_info = (w, h, bit_depth, color_type)
        elif chunk_type == b"IHDR":
            raise ValueError(f"{path}: duplicate IHDR chunk")
        elif chunk_type == b"PLTE":
            if plte_entries is not None:
                raise ValueError(f"{path}: duplicate PLTE chunk")
            if idat_parts:
                raise ValueError(f"{path}: PLTE chunk must appear before IDAT")
            if chunk_len == 0 or (chunk_len % 3) != 0:
                raise ValueError(f"{path}: invalid PLTE length {chunk_len} (must be non-empty multiple of 3)")
            entries = chunk_len // 3
            if entries > 256:
                raise ValueError(f"{path}: PLTE has {entries} entries (> 256 max for 8-bit colormap)")
            plte_entries = entries
        elif chunk_type == b"IDAT":
            if plte_entries is None:
                raise ValueError(f"{path}: missing PLTE chunk before IDAT")
            idat_parts.append(chunk_data)
        elif chunk_type == b"IEND":
            if chunk_len != 0:
                raise ValueError(f"{path}: IEND chunk must have length 0 (got {chunk_len})")
            seen_iend = True
            pos = crc_end
            break

        pos = crc_end
        chunk_index += 1

    if ihdr_info is None:
        raise ValueError(f"{path}: missing IHDR chunk")
    if plte_entries is None:
        raise ValueError(f"{path}: missing PLTE chunk (required for 8-bit indexed colormap PNG)")
    if not idat_parts:
        raise ValueError(f"{path}: missing IDAT chunk")
    if not seen_iend:
        raise ValueError(f"{path}: missing IEND chunk")
    if pos != total_len:
        raise ValueError(f"{path}: {total_len - pos} trailing bytes after IEND")

    w, h, bit_depth, color_type = ihdr_info
    try:
        raw = zlib.decompress(b"".join(idat_parts))
    except zlib.error as exc:
        raise ValueError(f"{path}: corrupt IDAT zlib stream: {exc}") from exc

    expected_raw_len = h * (w + 1)
    if len(raw) != expected_raw_len:
        raise ValueError(
            f"{path}: decompressed IDAT length {len(raw)} != expected {expected_raw_len}"
        )

    row_stride = w + 1
    for y in range(h):
        row_off = y * row_stride
        filt_byte = raw[row_off]
        if filt_byte > 4:
            raise ValueError(f"{path}: invalid PNG filter byte {filt_byte} on scanline {y}")
        if filt_byte == 0 and plte_entries < 256:
            row_max = max(raw[row_off + 1 : row_off + row_stride])
            if row_max >= plte_entries:
                raise ValueError(
                    f"{path}: scanline {y} references palette index {row_max} >= PLTE size {plte_entries}"
                )

    return w, h, bit_depth, color_type, plte_entries


def verify_template_xml(xml_path: str) -> int:
    """Validate LiveArea template.xml existence, XML well-formedness, and image references."""
    if not os.path.isfile(xml_path):
        raise ValueError(f"{xml_path}: file does not exist")
    with open(xml_path, "r", encoding="utf-8") as f:
        content = f.read()
    if not content.strip():
        raise ValueError(f"{xml_path}: file is empty")
    try:
        root = ET.fromstring(content)
    except ET.ParseError as exc:
        raise ValueError(f"{xml_path}: invalid XML: {exc}") from exc
    if root.tag != "livearea":
        raise ValueError(f"{xml_path}: root element is <{root.tag}>, expected <livearea>")
    bg_node = root.find("./livearea-background/image")
    startup_node = root.find("./gate/startup-image")
    if bg_node is None or (bg_node.text or "").strip() != "bg.png":
        raise ValueError(f"{xml_path}: missing <livearea-background><image>bg.png</image>")
    if startup_node is None or (startup_node.text or "").strip() != "startup.png":
        raise ValueError(f"{xml_path}: missing <gate><startup-image>startup.png</startup-image>")
    return os.path.getsize(xml_path)


def make_icon0() -> CanvasRGB:
    """128x128 PS Vita LiveArea bubble icon."""
    c = CanvasRGB(128, 128)
    c.draw_backdrop(
        glow_cx=64.0,
        glow_cy=54.0,
        glow_rx=52.0,
        glow_ry=52.0,
        crimson_peak=(162.0, 20.0, 34.0),
        gothic_arches=False,
    )
    draw_crest_emblem(c, cx=64.0, cy=49.0, radius=31.0)
    c.fill_rect(6, 94, 122, 118, (12.0, 5.0, 11.0), alpha=0.76)
    draw_divider(c, cx=64, y=94, half_len=50, thick=1)
    draw_pixel_text(c, "NEVER GONE", cx=64, top_y=99, scale=2, letter_gap=1, shadow_offset=1)
    c.draw_ornate_frame(margin=2, thick=2)
    return c


def make_bg() -> CanvasRGB:
    """840x500 PS Vita LiveArea background."""
    c = CanvasRGB(840, 500)
    c.draw_backdrop(
        glow_cx=420.0,
        glow_cy=202.0,
        glow_rx=325.0,
        glow_ry=215.0,
        crimson_peak=(146.0, 18.0, 32.0),
        gothic_arches=True,
    )
    draw_crest_emblem(c, cx=420.0, cy=176.0, radius=102.0)

    c.fill_rect(120, 308, 720, 412, (10.0, 4.0, 10.0), alpha=0.64)
    draw_divider(c, cx=420, y=312, half_len=270, thick=2)
    draw_pixel_text(c, "NEVER GONE", cx=420, top_y=328, scale=8, letter_gap=2, shadow_offset=3)
    draw_divider(c, cx=420, y=398, half_len=210, thick=2)
    draw_pixel_text(
        c,
        "PS VITA",
        cx=420,
        top_y=414,
        scale=3,
        letter_gap=2,
        top_color=(218.0, 212.0, 228.0),
        bot_color=(142.0, 134.0, 158.0),
        shadow_offset=2,
    )
    c.draw_ornate_frame(margin=8, thick=3)
    return c


def make_startup() -> CanvasRGB:
    """280x158 PS Vita LiveArea startup gate image."""
    c = CanvasRGB(280, 158)
    c.draw_backdrop(
        glow_cx=140.0,
        glow_cy=72.0,
        glow_rx=118.0,
        glow_ry=72.0,
        crimson_peak=(176.0, 24.0, 38.0),
        gothic_arches=False,
    )
    draw_crest_emblem(c, cx=140.0, cy=65.0, radius=42.0)
    c.fill_rect(14, 92, 266, 144, (12.0, 5.0, 11.0), alpha=0.78)
    draw_divider(c, cx=140, y=94, half_len=112, thick=1)
    draw_pixel_text(c, "NEVER GONE", cx=140, top_y=102, scale=4, letter_gap=1, shadow_offset=2)
    draw_divider(c, cx=140, y=136, half_len=84, thick=1)
    c.draw_ornate_frame(margin=3, thick=2)
    return c


def make_pic0() -> CanvasRGB:
    """960x544 PS Vita launch splash / backdrop image."""
    c = CanvasRGB(960, 544)
    c.draw_backdrop(
        glow_cx=480.0,
        glow_cy=222.0,
        glow_rx=375.0,
        glow_ry=242.0,
        crimson_peak=(138.0, 16.0, 30.0),
        gothic_arches=True,
    )
    draw_crest_emblem(c, cx=480.0, cy=202.0, radius=116.0)
    c.fill_rect(140, 346, 820, 462, (10.0, 4.0, 10.0), alpha=0.66)
    draw_divider(c, cx=480, y=352, half_len=310, thick=2)
    draw_pixel_text(c, "NEVER GONE", cx=480, top_y=368, scale=9, letter_gap=2, shadow_offset=3)
    draw_divider(c, cx=480, y=446, half_len=230, thick=2)
    c.draw_ornate_frame(margin=10, thick=3)
    return c


def main() -> int:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    default_out = os.path.abspath(os.path.join(script_dir, "..", "sce_sys"))

    ap = argparse.ArgumentParser(
        description=(
            "Generate or verify pure-Python 8-bit indexed colormap PS Vita "
            "LiveArea assets for Never Gone (NVGN00001)."
        )
    )
    ap.add_argument(
        "--out-dir",
        default=default_out,
        help="Output sce_sys directory (default: <repo>/sce_sys)",
    )
    ap.add_argument(
        "--verify-only",
        action="store_true",
        help=(
            "Validate existing LiveArea PNGs (strict 8-bit colormap + PLTE) "
            "and template.xml without modifying any files."
        ),
    )
    args = ap.parse_args()
    out_dir = os.path.abspath(args.out_dir)

    targets = [
        (os.path.join(out_dir, "icon0.png"), (128, 128), make_icon0),
        (os.path.join(out_dir, "pic0.png"), (960, 544), make_pic0),
        (os.path.join(out_dir, "livearea", "contents", "bg.png"), (840, 500), make_bg),
        (os.path.join(out_dir, "livearea", "contents", "startup.png"), (280, 158), make_startup),
    ]
    xml_path = os.path.join(out_dir, "livearea", "contents", "template.xml")

    if args.verify_only:
        errors: List[str] = []
        for path, (exp_w, exp_h), _builder in targets:
            try:
                w, h, bpp, ctype, ncolors = verify_png_ihdr(path, exp_w, exp_h)
                print(
                    f"[make_livearea] VERIFY OK {path} "
                    f"({w}x{h}, {bpp}-bit colormap, {ncolors} colors, {os.path.getsize(path)} B)"
                )
            except ValueError as exc:
                errors.append(str(exc))
                print(f"[make_livearea] VERIFY FAIL {exc}", file=sys.stderr)
        try:
            xml_size = verify_template_xml(xml_path)
            print(f"[make_livearea] VERIFY OK {xml_path} ({xml_size} B)")
        except ValueError as exc:
            errors.append(str(exc))
            print(f"[make_livearea] VERIFY FAIL {exc}", file=sys.stderr)
        return 1 if errors else 0

    for path, (exp_w, exp_h), builder in targets:
        canvas = builder()
        save_indexed_png(canvas, path)
        w, h, bpp, ctype, ncolors = verify_png_ihdr(path, exp_w, exp_h)
        ctype_name = {3: "colormap"}.get(ctype, str(ctype))
        print(
            f"[make_livearea] OK {path} "
            f"({w}x{h}, {bpp}-bit {ctype_name}, {ncolors} colors, {os.path.getsize(path)} B)"
        )

    os.makedirs(os.path.dirname(xml_path), exist_ok=True)
    with open(xml_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(TEMPLATE_XML)
    xml_size = verify_template_xml(xml_path)
    print(f"[make_livearea] OK {xml_path} ({xml_size} B)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
