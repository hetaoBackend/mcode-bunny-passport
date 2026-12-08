#!/usr/bin/env python3
"""Static UI geometry, safe bottom margin, non-overlap & glyph-width contract test for Cyber-Deck UI."""

from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
UI_C = ROOT / "main" / "mcode_buddy_ui.c"
FONT_14_C = ROOT / "assets" / "fonts" / "mcode_font_14.c"
FONT_18_C = ROOT / "assets" / "fonts" / "mcode_font_18.c"
OTF_SRC = Path("/tmp/mcode-font-src/NotoSansSC-Medium.otf")


def read_font_line_height(c_path: Path) -> int:
    m = re.search(r"\.line_height\s*=\s*(\d+)", c_path.read_text(encoding="utf-8"))
    if not m:
        raise AssertionError(f"{c_path.name}: missing .line_height")
    return int(m.group(1))


def rects_overlap(a: tuple[int, int, int, int], b: tuple[int, int, int, int]) -> bool:
    ax, ay, aw, ah = a
    bx, by, bw, bh = b
    return not (ax + aw <= bx or bx + bw <= ax or ay + ah <= by or by + bh <= ay)


class CyberDeckUiLayoutTests(unittest.TestCase):
    def test_safe_bezel_margins_and_zero_sibling_overlap(self) -> None:
        src = UI_C.read_text(encoding="utf-8")
        self.assertIn("lv_obj_set_size(lbl, w, lh);", src)
        self.assertNotIn("LV_LABEL_LONG_WRAP", src)
        self.assertIn("lv_obj_set_pos(s_ftr_bar, 28, 276);", src)
        self.assertIn("s_question_card", src)

        lh14 = read_font_line_height(FONT_14_C)
        lh18 = read_font_line_height(FONT_18_C)

        containers = {
            "header_inner": (
                206, 22,
                [
                    ("dot", 7, 7, 8, 8),
                    ("title", 18, 0, 100, lh14),
                    ("mode", 120, 0, 38, lh14),
                    ("bat", 160, 0, 42, lh14),
                ],
            ),
            "home_outer": (
                216, 233,
                [
                    ("stage_card", 0, 0, 216, 140),
                    ("speech_card", 0, 144, 216, 89),
                ],
            ),
            "stage_card_inner": (
                212, 136,
                [
                    ("name_lvl", 10, 3, 108, lh14),
                    ("mood", 120, 3, 84, lh14),
                    ("canvas_frame", 34, 26, 146, 98),
                    ("xp_track", 12, 128, 190, 6),
                ],
            ),
            "speech_card_inner": (
                212, 85,
                [
                    ("who", 10, 3, 128, lh14),
                    ("tag", 140, 3, 62, lh14),
                    ("line0", 10, 29, 192, lh14),
                    ("line1", 10, 56, 192, lh14),
                ],
            ),
            "detail_inner": (
                214, 231,
                [
                    ("who", 10, 5, 140, lh14),
                    ("page", 152, 5, 52, lh14),
                ]
                + [(f"line{i}", 10, 34 + i * 32, 194, lh14) for i in range(6)],
            ),
            "settings_inner": (
                214, 231,
                [("title", 10, 6, 194, lh18)]
                + [(f"row{i}", 8, 39 + i * 38, 198, 33) for i in range(5)],
            ),
            "question_card_inner": (
                212, 229,
                [
                    ("ask_title", 10, 3, 134, lh14),
                    ("ask_page", 148, 3, 54, lh14),
                    ("ask_q_box", 8, 27, 196, 74),
                ]
                + [(f"ask_opt_{i}", 8, 105 + i * 31, 196, 28) for i in range(4)],
            ),
            "question_q_box_inner": (
                194, 72,
                [(f"q_line_{i}", 7, 2 + i * 23, 180, lh14) for i in range(3)],
            ),
            "question_opt_row_inner": (
                194, 26,
                [("opt_lbl", 7, 2, 180, lh14)],
            ),
        }

        for cname, (cw, ch, items) in containers.items():
            for idx, (n1, x1, y1, w1, h1) in enumerate(items):
                self.assertLessEqual(x1 + w1, cw, f"{cname}.{n1} exceeds width ({x1+w1}>{cw})")
                self.assertLessEqual(y1 + h1, ch, f"{cname}.{n1} exceeds height ({y1+h1}>{ch})")
                for n2, x2, y2, w2, h2 in items[idx + 1 :]:
                    self.assertFalse(
                        rects_overlap((x1, y1, w1, h1), (x2, y2, w2, h2)),
                        f"OVERLAP in {cname}: {n1} vs {n2}",
                    )

    def test_status_labels_never_clip_horizontally(self) -> None:
        c_txt = FONT_14_C.read_text(encoding="utf-8")
        advs = [int(x) for x in re.findall(r"\.adv_w\s*=\s*(\d+)", c_txt)]
        # Build codepoint -> glyph_id map directly from emitted LVGL cmaps (pure stdlib!)
        u_lists: dict[str, list[int]] = {}
        for m in re.finditer(r"unicode_list_(\d+)\[\]\s*=\s*\{([^}]*)\};", c_txt, re.S):
            u_lists[f"unicode_list_{m.group(1)}"] = [int(h, 16) for h in re.findall(r"0x([0-9A-Fa-f]+)", m.group(2))]

        cp_to_gid: dict[int, int] = {}
        for cm in re.finditer(
            r"\.range_start\s*=\s*(\d+),\s*\.range_length\s*=\s*(\d+),\s*\.glyph_id_start\s*=\s*(\d+),\s*"
            r"\.unicode_list\s*=\s*([A-Za-z0-9_]+)",
            c_txt,
        ):
            r_start, r_len, g_start, u_name = int(cm.group(1)), int(cm.group(2)), int(cm.group(3)), cm.group(4)
            if u_name == "NULL":
                for off in range(r_len):
                    cp_to_gid[r_start + off] = g_start + off
            else:
                for idx, off in enumerate(u_lists[u_name]):
                    cp_to_gid[r_start + off] = g_start + idx

        def lvgl_px_width(text: str) -> int:
            return sum((advs[cp_to_gid[ord(ch)]] + 8) // 16 for ch in text)

        budgets = [
            (100, ["Bunny 思考中", "Bunny 在线", "Bunny 离线", "Bunny 提问", "流式输出中", "Bunny Busy", "Bunny Asks", "Streaming"]),
            (38, ["常允", "手动", "Auto", "Ask"]),
            (42, ["100%", "95%", "--"]),
            (108, ["机甲兔 · Lv.99", "Bunny · Lv.99"]),
            (84, ["REC 8.0s", "LEVEL UP!", "升级啦!!", "● Settings", "● 打开设置", "Apprentice"]),
            (128, ["语音直传录音中...", "Bunny 输出中...", "Bunny listening...", "Direct Audio..."]),
            (62, ["最长 8秒", "Max 8s", "● 实时", "● Full"]),
            (140, ["Bunny 实时输出...", "Bunny Streaming..."]),
            (174, ["松开●发送   ▼取消", "Up●Send   ▼Cancel", "●详情   按住●对讲", "●Read   Hold ● Talk", "▲▼选 ●确认 长按●翻页", "▲▼Opt ●OK Hold●Pg", "▲▼选 ●确认 长按▲取消", "▲▼Opt ●OK Hold▲No"]),
        ]
        for max_w, strings in budgets:
            for s in strings:
                px = lvgl_px_width(s)
                self.assertLessEqual(px, max_w - 2, f"Label {s!r} ({px}px) too tight for {max_w}px box")


if __name__ == "__main__":
    unittest.main()
