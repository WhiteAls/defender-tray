#!/usr/bin/env python3
"""Generate maximum-fill antialiased PNG-compressed ICO files for defender-tray."""

import argparse
import math
import os
import struct
import zlib

ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS_DIR = os.path.join(ROOT_DIR, "assets")


def hex_rgb(code: str) -> tuple[int, int, int]:
    code = code.lstrip("#")
    return int(code[0:2], 16), int(code[2:4], 16), int(code[4:6], 16)


def shield_half_width(y: float, inset: float) -> float:
    """Half-width of normalized symmetric shield at vertical coordinate y."""
    top_y = inset * 0.45
    shoulder_y = 0.15 + inset * 0.40
    half_w = 0.50 - inset * 0.65
    mid_y = 0.48
    bot_y = 1.00 - inset * 0.60

    if y < top_y or y > bot_y:
        return -1.0
    if y < shoulder_y:
        return half_w * (y - top_y) / (shoulder_y - top_y)
    if y <= mid_y:
        return half_w
    t = (y - mid_y) / (bot_y - mid_y)
    return half_w * math.pow(max(0.0, 1.0 - t * t), 0.70)


def dist_segment(
    px: float, py: float, ax: float, ay: float, bx: float, by: float
) -> float:
    dx, dy = bx - ax, by - ay
    denom = dx * dx + dy * dy
    if denom == 0.0:
        return math.hypot(px - ax, py - ay)
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / denom))
    return math.hypot(px - (ax + t * dx), py - (ay + t * dy))


def glyph_check(x: float, y: float) -> bool:
    r = 0.080
    return (
        dist_segment(x, y, 0.27, 0.47, 0.44, 0.64) <= r
        or dist_segment(x, y, 0.44, 0.64, 0.75, 0.30) <= r
    )


def glyph_cross(x: float, y: float) -> bool:
    r = 0.075
    return (
        dist_segment(x, y, 0.31, 0.27, 0.69, 0.65) <= r
        or dist_segment(x, y, 0.69, 0.27, 0.31, 0.65) <= r
    )


def glyph_lock(x: float, y: float) -> bool:
    bx0, bx1, by0, by1, br = 0.28, 0.72, 0.43, 0.71, 0.04
    if bx0 <= x <= bx1 and by0 <= y <= by1:
        qx = max(bx0 + br - x, 0.0, x - (bx1 - br))
        qy = max(by0 + br - y, 0.0, y - (by1 - br))
        if math.hypot(qx, qy) <= br:
            return True
    cx, cy = 0.50, 0.33
    r_in, r_out = 0.072, 0.185
    if y <= cy:
        dist = math.hypot(x - cx, y - cy)
        return r_in <= dist <= r_out
    if y <= by0 + 0.01:
        return r_in <= abs(x - cx) <= r_out
    return False


def glyph_busy(x: float, y: float) -> bool:
    r = 0.086
    cy = 0.46875
    return (
        math.hypot(x - 0.25, y - cy) <= r
        or math.hypot(x - 0.50, y - cy) <= r
        or math.hypot(x - 0.75, y - cy) <= r
    )


def render_rgba(size: int, border_hex: str, fill_hex: str, glyph_fn) -> bytes:
    border = hex_rgb(border_hex)
    fill = hex_rgb(fill_hex)
    white = (255, 255, 255)
    samples = 4 if size >= 48 else 8
    total = samples * samples
    out = bytearray(size * size * 4)

    for py in range(size):
        row_bounds = []
        for sy in range(samples):
            ny = (py + (sy + 0.5) / samples) / size
            row_bounds.append(
                (
                    ny,
                    shield_half_width(ny, 0.0),
                    shield_half_width(ny, 0.055),
                    shield_half_width(ny, 0.068),
                )
            )
        for px in range(size):
            ar = ag = ab = cov = 0
            for ny, w_out, w_gly, w_in in row_bounds:
                if w_out < 0.0:
                    continue
                for sx in range(samples):
                    nx = (px + (sx + 0.5) / samples) / size
                    cx = abs(nx - 0.5)
                    if cx > w_out:
                        continue
                    if cx <= w_gly and glyph_fn(nx, ny):
                        col = white
                    elif cx <= w_in:
                        col = fill
                    else:
                        col = border
                    ar += col[0]
                    ag += col[1]
                    ab += col[2]
                    cov += 1
            if cov:
                idx = (py * size + px) * 4
                out[idx] = min(255, round(ar / cov))
                out[idx + 1] = min(255, round(ag / cov))
                out[idx + 2] = min(255, round(ab / cov))
                out[idx + 3] = min(255, round(cov * 255 / total))
    return bytes(out)


def encode_png(width: int, height: int, rgba: bytes) -> bytes:
    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    raw = bytearray()
    stride = width * 4
    for y in range(height):
        raw.append(0)
        raw.extend(rgba[y * stride : (y + 1) * stride])

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=9)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", idat)
        + chunk(b"IEND", b"")
    )


def write_ico(path: str, frames: list[tuple[int, bytes]]) -> None:
    count = len(frames)
    header = struct.pack("<HHH", 0, 1, count)
    offset = 6 + 16 * count
    entries = bytearray()
    blobs = bytearray()
    for size, png in frames:
        dim = 0 if size >= 256 else size
        entry = struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(png), offset)
        entries.extend(entry)
        blobs.extend(png)
        offset += len(png)
    with open(path, "wb") as f:
        f.write(header + entries + blobs)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview-dir", help="Optional directory for 128px PNG previews")
    args = ap.parse_args()

    tray_sizes = (16, 20, 24, 32)
    icons = [
        ("shield-on", "#14532D", "#16A34A", glyph_check, (*tray_sizes, 48, 256)),
        ("shield-off", "#991B1B", "#EF4444", glyph_cross, tray_sizes),
        ("shield-locked", "#78350F", "#D97706", glyph_lock, tray_sizes),
        ("shield-busy", "#1E3A8A", "#2563EB", glyph_busy, tray_sizes),
    ]
    if args.preview_dir:
        os.makedirs(args.preview_dir, exist_ok=True)
    for name, border, fill, fn, sizes in icons:
        frames = []
        for size in sizes:
            rgba = render_rgba(size, border, fill, fn)
            frames.append((size, encode_png(size, size, rgba)))
        ico_path = os.path.join(ASSETS_DIR, f"{name}.ico")
        write_ico(ico_path, frames)
        if args.preview_dir:
            prev = render_rgba(128, border, fill, fn)
            prev_path = os.path.join(args.preview_dir, f"{name}-128.png")
            with open(prev_path, "wb") as f:
                f.write(encode_png(128, 128, prev))
        print(f"{name}.ico: {os.path.getsize(ico_path)} bytes")


if __name__ == "__main__":
    main()
