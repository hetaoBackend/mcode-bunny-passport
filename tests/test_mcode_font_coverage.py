#!/usr/bin/env python3
"""Static glyph-coverage and LVGL 9 format gate for MCode Desktop Buddy Chinese UI."""

from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FONTS_DIR = ROOT / "assets" / "fonts"
INVENTORY_FILE = FONTS_DIR / "mcode_font_inventory.txt"


def extract_string_literals_non_ascii(source: str) -> set[int]:
    # Strip C single-line and block comments so comments don't trigger false requirements,
    # while checking every actual C string literal!
    no_block = re.sub(r"/\*.*?\*/", "", source, flags=re.S)
    no_comments = re.sub(r"//[^\n]*", "", no_block)
    cps: set[int] = set()
    for match in re.finditer(r'"((?:\\.|[^"\\])*)"', no_comments):
        for ch in match.group(1):
            if ord(ch) >= 0x80:
                cps.add(ord(ch))
    return cps


class MCodeFontCoverageTests(unittest.TestCase):
    def test_font_sources_and_safe_cmap_format(self) -> None:
        for name in ("mcode_font_14.c", "mcode_font_18.c"):
            c_file = FONTS_DIR / name
            self.assertTrue(c_file.is_file(), f"Missing generated font {name}")
            content = c_file.read_text(encoding="utf-8")
            self.assertNotIn(
                "LV_FONT_FMT_TXT_CMAP_FORMAT0_FULL",
                content,
                f"{name} must not use FORMAT0_FULL (crashes LVGL 9 on sparse subsets)",
            )
            self.assertIn("LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY", content)
            self.assertIn("LV_FONT_FMT_TXT_CMAP_SPARSE_TINY", content)

    def test_all_ui_and_bridge_strings_are_covered(self) -> None:
        self.assertTrue(INVENTORY_FILE.is_file(), "Missing mcode_font_inventory.txt")
        cov14: set[int] = set()
        cov18: set[int] = set()
        for line in INVENTORY_FILE.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            font_name, code_tok = line.split()
            cp = int(code_tok.removeprefix("U+"), 16)
            if font_name == "mcode_font_14":
                cov14.add(cp)
            elif font_name == "mcode_font_18":
                cov18.add(cp)

        # Every C UI string literal in main.c + mcode_buddy_*.[ch] must be in BOTH fonts
        c_files = list((ROOT / "main").glob("mcode_buddy_*.[ch]")) + [ROOT / "main" / "main.c"]
        missing_14: list[str] = []
        missing_18: list[str] = []
        for path in c_files:
            needed = extract_string_literals_non_ascii(path.read_text(encoding="utf-8"))
            for cp in sorted(needed):
                if cp not in cov14:
                    missing_14.append(f"{path.name}: U+{cp:04X} ({chr(cp)})")
                if cp not in cov18:
                    missing_18.append(f"{path.name}: U+{cp:04X} ({chr(cp)})")

        self.assertEqual(missing_14, [], f"Missing glyphs in mcode_font_14: {missing_14}")
        self.assertEqual(missing_18, [], f"Missing glyphs in mcode_font_18: {missing_18}")

        # Ensure full GB2312 Level-1 + Level-2 (6,763) + Big5 L1 + symbols (>8,500 chars) are covered
        self.assertGreaterEqual(len(cov14), 8500)
        for ch in "星宸煲仔饭鳝丝诶哈喽沐馨昕鑫℃～／–—「」『』【】《》āáǎàīù":
            self.assertIn(ord(ch), cov14, f"Missing expected CJK/symbol glyph {ch!r}")


if __name__ == "__main__":
    unittest.main()
