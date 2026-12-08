#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate and pixel-verify LVGL 9 Chinese fonts for MCode Desktop Buddy.

Uses SIL Open Font License 1.1 Noto Sans CJK SC Medium (kept outside git per
assets/README.md) to emit:
  - assets/fonts/mcode_font_14.c (14px, 2bpp, ASCII + GB2312 L1+L2 6,763 Hanzi +
    Big5 L1 common Traditional/Cantonese Hanzi + full CJK/Fullwidth/Unit/Pinyin symbols)
  - assets/fonts/mcode_font_18.c (18px, 4bpp, ASCII + app strings + UI symbols)
  - assets/fonts/mcode_font_inventory.txt (committed codepoint manifest)

After writing each C file, re-parses glyph_bitmap, glyph_dsc, and cmaps and
verifies every glyph pixel-by-pixel against the Pillow rasterization.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit("Pillow is required: pip install pillow")

ROOT = Path(__file__).resolve().parents[1]
OUT_DIR = ROOT / "assets" / "fonts"
INVENTORY_PATH = OUT_DIR / "mcode_font_inventory.txt"

EXTRA_UI_SYMBOLS = (
    "，。！？：；、‘’“”（）【】《》〈〉「」『』〔〕…—–·•￥°℃℉±×÷≈≠≤≥‰"
    "↑↓←→↔▲▼●○◆◇▪▸⏸✓✕　"
    "āáǎàēéěèīíǐìōóǒòūúǔùǖǘǚǜ"
    "①②③④⑤⑥⑦⑧⑨⑩"
)


def gb2312_all_hanzi() -> set[str]:
    """Full GB2312 Level-1 + Level-2 (all 6,763 standard Chinese characters, 0xB0..0xF7)."""
    chars: set[str] = set()
    for hi in range(0xB0, 0xF8):
        for lo in range(0xA1, 0xFF):
            try:
                ch = bytes([hi, lo]).decode("gb2312")
            except UnicodeDecodeError:
                continue
            if len(ch) == 1 and 0x4E00 <= ord(ch) <= 0x9FFF:
                chars.add(ch)
    return chars


def big5_level1_hanzi() -> set[str]:
    """Big5 Level-1 common Traditional & Cantonese characters (0xA4..0xC6)."""
    chars: set[str] = set()
    for hi in range(0xA4, 0xC7):
        for lo in list(range(0x40, 0x7F)) + list(range(0xA1, 0xFF)):
            try:
                ch = bytes([hi, lo]).decode("big5")
            except UnicodeDecodeError:
                continue
            if len(ch) == 1 and 0x4E00 <= ord(ch) <= 0x9FFF:
                chars.add(ch)
    return chars


def fullwidth_and_cjk_punctuation() -> set[str]:
    """Fullwidth ASCII (U+FF01..U+FF5E) + CJK Punctuation (U+3000..U+301F)."""
    chars: set[str] = set()
    for cp in range(0xFF01, 0xFF5F):
        chars.add(chr(cp))
    for cp in range(0x3000, 0x3020):
        chars.add(chr(cp))
    return chars


def collect_app_non_ascii() -> set[str]:
    scan_paths = list((ROOT / "main").glob("mcode_buddy_*.[ch]")) + [ROOT / "main" / "main.c"]
    scan_paths += list((ROOT / "tools" / "mcode_buddy_bridge").rglob("*.py"))
    scan_paths += list((ROOT / "tools" / "mcode_buddy_bridge").rglob("*.mjs"))
    found: set[str] = set()
    for path in scan_paths:
        if not path.is_file():
            continue
        text = path.read_text(encoding="utf-8")
        for ch in text:
            if 0x80 <= ord(ch) <= 0xFFFF and ch not in ("\ufeff",):
                found.add(ch)
    return found


def split_sparse_groups(chars: list[str]) -> list[list[str]]:
    groups: list[list[str]] = []
    for ch in chars:
        if not groups or (ord(ch) - ord(groups[-1][0])) > 0xFFFF:
            groups.append([])
        groups[-1].append(ch)
    return groups


def pack_bits(vals: list[int], bpp: int) -> bytes:
    out = bytearray()
    acc = 0
    nbits = 0
    mask = (1 << bpp) - 1
    for v in vals:
        acc = (acc << bpp) | (v & mask)
        nbits += bpp
        while nbits >= 8:
            nbits -= 8
            out.append((acc >> nbits) & 0xFF)
    if nbits:
        out.append((acc << (8 - nbits)) & 0xFF)
    return bytes(out)


def unpack_bits(data: bytes, box_w: int, box_h: int, bpp: int) -> list[int]:
    total = box_w * box_h
    vals: list[int] = []
    mask = (1 << bpp) - 1
    bit_cursor = 0
    for _ in range(total):
        byte_idx = bit_cursor // 8
        shift = 8 - bpp - (bit_cursor % 8)
        vals.append((data[byte_idx] >> shift) & mask)
        bit_cursor += bpp
    return vals


def render_glyph(font: ImageFont.FreeTypeFont, ch: str, ascent: int, bpp: int, size: int):
    if ch == "\u3000":
        return b"", 0, 0, 0, 0, size * 16, []
    adv_px = font.getlength(ch)
    if adv_px <= 0:
        adv_px = float(size)
    adv_w = int(round(adv_px * 16.0))
    bbox = font.getbbox(ch)
    if bbox is None:
        return b"", 0, 0, 0, 0, adv_w, []
    x0, y0, x1, y1 = bbox
    w = x1 - x0
    h = y1 - y0
    if w <= 0 or h <= 0:
        return b"", 0, 0, 0, 0, adv_w, []

    img = Image.new("L", (w, h), 0)
    ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255)
    shift = 8 - bpp
    vals = [p >> shift for p in img.tobytes()]
    return pack_bits(vals, bpp), w, h, x0, ascent - y1, adv_w, vals


def verify_emitted_c(c_path: Path, expected_glyphs: dict[int, tuple[int, int, list[int]]], bpp: int) -> None:
    text = c_path.read_text(encoding="utf-8")
    if "LV_FONT_FMT_TXT_CMAP_FORMAT0_FULL" in text:
        raise AssertionError(f"{c_path.name} must not use FORMAT0_FULL")

    bm_match = re.search(r"glyph_bitmap\[\]\s*=\s*\{([^}]*)\};", text, re.S)
    if not bm_match:
        raise AssertionError(f"{c_path.name}: missing glyph_bitmap")
    bitmap = bytes(int(tok, 16) for tok in re.findall(r"0x([0-9A-Fa-f]{2})", bm_match.group(1)))

    dsc_matches = re.findall(
        r"\.bitmap_index\s*=\s*(\d+),\s*\.adv_w\s*=\s*(\d+),\s*"
        r"\.box_w\s*=\s*(\d+),\s*\.box_h\s*=\s*(\d+)",
        text,
    )
    if len(dsc_matches) != len(expected_glyphs) + 1:
        raise AssertionError(
            f"{c_path.name}: glyph_dsc count mismatch ({len(dsc_matches)} != {len(expected_glyphs) + 1})"
        )

    for gid, (exp_w, exp_h, exp_vals) in expected_glyphs.items():
        bi, _aw, bw, bh = (int(x) for x in dsc_matches[gid])
        if (bw, bh) != (exp_w, exp_h):
            raise AssertionError(f"{c_path.name}: gid {gid} box mismatch {(bw, bh)} != {(exp_w, exp_h)}")
        nbytes = ((bw * bh * bpp) + 7) // 8
        raw = bitmap[bi : bi + nbytes]
        actual_vals = unpack_bits(raw, bw, bh, bpp)
        if actual_vals != exp_vals:
            raise AssertionError(f"{c_path.name}: pixel readback mismatch at gid {gid}")


def emit_font(
    font_path: Path,
    size: int,
    bpp: int,
    non_ascii_chars: list[str],
    symbol_name: str,
    out_path: Path,
) -> int:
    font = ImageFont.truetype(str(font_path), size)
    ascent, descent = font.getmetrics()

    ascii_chars = [chr(c) for c in range(0x20, 0x7F)]
    non_ascii_sorted = sorted(set(non_ascii_chars), key=ord)
    all_chars = ascii_chars + non_ascii_sorted

    bitmap = bytearray()
    dscs = [(0, 0, 0, 0, 0, 0)]
    expected_pixels: dict[int, tuple[int, int, list[int]]] = {}
    max_above_baseline = ascent
    max_below_baseline = descent

    for idx, ch in enumerate(all_chars, start=1):
        bm, bw, bh, ox, oy, aw, vals = render_glyph(font, ch, ascent, bpp, size)
        if bh > 0:
            if oy + bh > max_above_baseline:
                max_above_baseline = oy + bh
            if -oy > max_below_baseline:
                max_below_baseline = -oy
        dscs.append((len(bitmap), aw, bw, bh, ox, oy))
        bitmap.extend(bm)
        expected_pixels[idx] = (bw, bh, vals)

    base_line = max_below_baseline
    line_height = max_above_baseline + max_below_baseline
    for _bi, _aw, _bw, bh, _ox, oy in dscs[1:]:
        if bh <= 0:
            continue
        top_y = (line_height - base_line) - (oy + bh)
        bot_y = top_y + bh
        assert 0 <= top_y and bot_y <= line_height, (
            f"{symbol_name}: glyph clipped top={top_y} bot={bot_y} lh={line_height}"
        )

    groups = split_sparse_groups(non_ascii_sorted)

    lines: list[str] = [
        "// Generated by tools/gen_mcode_font.py; do not edit manually.",
        "// Rasterized from Noto Sans CJK SC Medium (SIL Open Font License 1.1).",
        f"// Font: {symbol_name} ({size}px, {bpp}bpp uncompressed, {len(all_chars)} glyphs).",
        "// Stored in Flash (.rodata); zero dynamic RAM required.",
        '#include "lvgl.h"',
        "",
        "static const uint8_t glyph_bitmap[] = {",
    ]
    if len(bitmap) == 0:
        lines.append("    0x00,")
    else:
        for i in range(0, len(bitmap), 16):
            lines.append("    " + "".join(f"0x{b:02X}," for b in bitmap[i : i + 16]))
    lines += [
        "};",
        "",
        "static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {",
    ]
    for bi, aw, bw, bh, ox, oy in dscs:
        lines.append(
            f"    {{.bitmap_index = {bi}, .adv_w = {aw}, .box_w = {bw}, "
            f".box_h = {bh}, .ofs_x = {ox}, .ofs_y = {oy}}},"
        )
    lines += ["};", ""]

    for g_idx, grp in enumerate(groups):
        if len(grp) <= 1:
            continue
        g_start = ord(grp[0])
        offs = [ord(c) - g_start for c in grp]
        lines.append(f"static const uint16_t unicode_list_{g_idx}[] = {{")
        for i in range(0, len(offs), 12):
            lines.append("    " + "".join(f"0x{o:04X}, " for o in offs[i : i + 12]).rstrip())
        lines += ["};", ""]

    lines += [
        "static const lv_font_fmt_txt_cmap_t cmaps[] = {",
        "    {",
        f"        .range_start = 32, .range_length = {len(ascii_chars)}, .glyph_id_start = 1,",
        "        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0,",
        "        .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY",
        "    },",
    ]
    gid_cursor = 1 + len(ascii_chars)
    for g_idx, grp in enumerate(groups):
        g_start = ord(grp[0])
        g_end = ord(grp[-1])
        lines.append("    {")
        lines.append(
            f"        .range_start = {g_start}, .range_length = {g_end - g_start + 1}, "
            f".glyph_id_start = {gid_cursor},"
        )
        if len(grp) == 1:
            lines.append("        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0,")
            lines.append("        .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY")
        else:
            lines.append(
                f"        .unicode_list = unicode_list_{g_idx}, .glyph_id_ofs_list = NULL, "
                f".list_length = {len(grp)},"
            )
            lines.append("        .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY")
        lines.append("    },")
        gid_cursor += len(grp)
    lines += [
        "};",
        "",
        "static const lv_font_fmt_txt_dsc_t font_dsc = {",
        "    .glyph_bitmap = glyph_bitmap,",
        "    .glyph_dsc = glyph_dsc,",
        "    .cmaps = cmaps,",
        "    .kern_dsc = NULL,",
        "    .kern_scale = 0,",
        f"    .cmap_num = {1 + len(groups)},",
        f"    .bpp = {bpp},",
        "    .kern_classes = 0,",
        "    .bitmap_format = 0,",
        "};",
        "",
        f"const lv_font_t {symbol_name} = {{",
        "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,",
        "    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,",
        f"    .line_height = {line_height},",
        f"    .base_line = {base_line},",
        "    .subpx = LV_FONT_SUBPX_NONE,",
        "    .underline_position = -2,",
        "    .underline_thickness = 1,",
        "    .dsc = &font_dsc,",
        "    .fallback = NULL,",
        "    .user_data = NULL,",
        "};",
        "",
    ]

    out_path.write_text("\n".join(lines), encoding="utf-8")
    verify_emitted_c(out_path, expected_pixels, bpp)
    print(
        f"Verified {out_path.relative_to(ROOT)}: glyphs={len(all_chars)} "
        f"bitmap={len(bitmap)/1024:.1f} KiB bpp={bpp} lh={line_height} base={base_line}"
    )
    return len(all_chars)


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate LVGL 9 CJK fonts for MCode Desktop Buddy")
    ap.add_argument("--font", required=True, help="Path to SIL OFL Noto Sans CJK SC OTF/TTF")
    args = ap.parse_args()

    font_path = Path(args.font)
    if not font_path.is_file():
        sys.exit(f"Font file not found: {font_path}")

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    app_chars = collect_app_non_ascii()
    ui_chars_18 = sorted(app_chars | set(EXTRA_UI_SYMBOLS), key=ord)
    full_chars_14 = sorted(
        app_chars
        | set(EXTRA_UI_SYMBOLS)
        | fullwidth_and_cjk_punctuation()
        | gb2312_all_hanzi()
        | big5_level1_hanzi(),
        key=ord,
    )

    emit_font(
        font_path=font_path,
        size=14,
        bpp=2,
        non_ascii_chars=full_chars_14,
        symbol_name="mcode_font_14",
        out_path=OUT_DIR / "mcode_font_14.c",
    )
    emit_font(
        font_path=font_path,
        size=18,
        bpp=4,
        non_ascii_chars=ui_chars_18,
        symbol_name="mcode_font_18",
        out_path=OUT_DIR / "mcode_font_18.c",
    )

    inv_lines = [
        "# MCode Desktop Buddy LVGL 9 Font Codepoint Inventory",
        "# Generated from Noto Sans CJK SC Medium (SIL Open Font License 1.1)",
    ]
    for cp in sorted(ord(c) for c in full_chars_14):
        inv_lines.append(f"mcode_font_14 U+{cp:04X}")
    for cp in sorted(ord(c) for c in ui_chars_18):
        inv_lines.append(f"mcode_font_18 U+{cp:04X}")
    INVENTORY_PATH.write_text("\n".join(inv_lines) + "\n", encoding="utf-8")
    print(f"Wrote inventory: {INVENTORY_PATH.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
