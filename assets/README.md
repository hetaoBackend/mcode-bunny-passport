<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Assets

This directory stores reusable fonts, images, music, sound effects, and battery profiles, organized by asset type.

Keep each asset in the matching subdirectory and document its destination, naming, integration method, and source/license. Do not mix binary assets with Markdown documentation.

## Fonts

Store reusable font files and generated font sources in `fonts/`.

| File | Format and coverage | Source, license, and build integration |
| --- | --- | --- |
| [`fonts/mcode_font_14.c`](fonts/mcode_font_14.c) | LVGL 9 `fmt_txt` uncompressed 2 bpp, 14 px, 9,130 glyphs (~454.1 KiB Flash `.rodata`, 0 B DRAM): printable ASCII, GB2312 Level-1 + Level-2 (6,763 Hanzi), Big5 Level-1 common characters, and full CJK/fullwidth/unit/pinyin symbols | Rasterized from Noto Sans CJK SC Medium (`notofonts/noto-cjk`, SIL Open Font License 1.1; source OTF kept outside Git) via `python3 tools/gen_mcode_font.py --font /path/to/NotoSansCJKsc-Medium.otf`; linked into `main/CMakeLists.txt` |
| [`fonts/mcode_font_18.c`](fonts/mcode_font_18.c) | LVGL 9 `fmt_txt` uncompressed 4 bpp, 18 px, 470 glyphs (~60.8 KiB Flash `.rodata`, 0 B DRAM): printable ASCII, application header/timer/modal characters, and UI symbols | Same SIL Open Font License 1.1 source and `tools/gen_mcode_font.py` command with per-pixel readback verification; linked into `main/CMakeLists.txt` |
| [`fonts/mcode_font_inventory.txt`](fonts/mcode_font_inventory.txt) | Plain-text Unicode inventory for `mcode_font_14` and `mcode_font_18` | Checked by `tests/test_mcode_font_coverage.py` in `./tools/validate.sh --static` against every non-ASCII string literal in `main/` |

- Use descriptive names that include the family, weight, size, and format when relevant.
- Document the source, license, character range, conversion command, and expected destination.
- Check Flash and internal-RAM impact before adding a font; the ESP32-C3 has no PSRAM.
- Do not commit fonts whose license does not permit redistribution.

## Images

Store reusable source images and generated display assets in `images/`.

| File | Dimensions and format | Use and source |
| --- | --- | --- |
| [`images/home.jpg`](images/home.jpg) | 3840 × 2160, JPEG | Product hero image embedded in both project README files to foreground AI Passport and its open, maker-oriented identity. |
| [`images/readme-hardware-specs.png`](images/readme-hardware-specs.png) | 2172 × 724, PNG RGBA | Optional technical infographic retained as a reference asset; it is no longer used as the homepage hero. Generated for this repository with the built-in image generation tool on 2026-09-17; the six labels and values were checked against the documented hardware contract. |
| [`images/logo-wordmark.png`](images/logo-wordmark.png) | 1648 × 336, PNG RGBA | Transparent black wordmark extracted from the repository's original `images/logo.png`; embedded in both project README files for light backgrounds. |
| [`images/logo-wordmark-dark.png`](images/logo-wordmark-dark.png) | 1648 × 336, PNG RGBA | White version of the extracted wordmark, used by the README `<picture>` element when GitHub is in dark mode. |

- Use descriptive names and document dimensions, pixel format, conversion steps, and destination.
- Prefer formats suitable for the 240 × 320 RGB565 display and account for Flash and internal RAM.
- Preserve editable sources where licensing permits, and record the source and license.
- Never commit device QR secrets, credentials, or personal data in images.

## Music and sound effects

Store reusable music and sound-effect sources in `music/`.

- Document the source, license, sample rate, bit depth, channels, conversion command, and destination.
- Prefer 16 kHz, 16-bit mono PCM when it matches the current BSP audio path.
- Check Flash and internal-RAM cost before embedding audio; stream or chunk long recordings.
- Do not commit media without redistribution permission.

## Battery profiles

[`battery/wanli-500mah-profile2-xil40x-20261020.txt`](battery/wanli-500mah-profile2-xil40x-20261020.txt)
contains the supplied CW2017 profile for the Wanli New Energy 500 mAh cell
(profile2, XIL40X, 2026-10-20). It is an unchanged copy of the project-supplied
file, retained at the maintainer's request for this firmware update. Its
original filename is recorded in the paired Chinese document. No separate
license was included in the supplied file.

The format is 80 lines of two hexadecimal digits, one byte per line in register
order. The BSP embeds those bytes in `components/bsp/src/bsp_battery.c`; the
host gate checks the source file and initializer for an exact match. Text-file
SHA-256: `7ea96eba4634f4495a37c25ffacd54c1deaa0693b162c892d671a2ba68460919`.
Decoded 80-byte SHA-256:
`fa7365671093ef449c5bdcfb4adb279e3d275f888109f50b6b2f21e9b96220d5`.
This is a fuel-gauge profile, not a charging configuration or a generic profile
for every 500 mAh cell; see the [hardware guide](../docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.md#9-cw2017-fuel-gauge).
