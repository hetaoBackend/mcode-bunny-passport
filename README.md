**English** · [简体中文](README.zh_CN.md)

<h1 align="center">MCode Bunny Passport</h1>

<p align="center">
  <strong>A Pocket Cyber-Deck Hardware Companion for MiniMax Code (MCode) · Bunny</strong><br>
  Built on FoloToy AI Passport (ESP32-C3 · 8 MB Flash · 240×320 Rounded LCD · 3-Key ADC · ES8311 Audio · CW2017 Fuel Gauge)
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Target-ESP32--C3-00e5ff?style=flat-square" alt="ESP32-C3">
  <img src="https://img.shields.io/badge/ESP--IDF-v5.5.3-2563eb?style=flat-square" alt="ESP-IDF v5.5.3">
  <img src="https://img.shields.io/badge/Transport-BLE_NUS-10b981?style=flat-square" alt="BLE NUS">
  <img src="https://img.shields.io/badge/Voice-MiniMax_asr--1.0-8b5cf6?style=flat-square" alt="MiniMax ASR">
  <a href="/LICENSE"><img src="https://img.shields.io/badge/License-MIT-64748b?style=flat-square" alt="MIT License"></a>
</p>

<p align="center">
  <img src="/assets/images/home.jpg" alt="FoloToy AI Passport wearable device" width="100%">
</p>

---

**MCode Bunny Passport** turns the open-hardware FoloToy AI Passport into a wearable desk and pocket companion for **MiniMax Code (MCode) · Bunny**. Hold the middle button to speak directly to your local Bunny coordinator agent, watch replies stream onto the screen in real time, read multi-page answers, and confirm `ask_user` decisions or tool permissions with three physical buttons.

## Architecture

```text
+-----------------------------------+        BLE Nordic UART Service (NUS)       +----------------------------------------+
|  FoloToy AI Passport (ESP32-C3)   |  <======================================>  |  mcode-buddy-bridge (Python / uv)      |
|  - 144x96 RGB565 Pixel Stage      |   TX: 8 kHz 4-bit IMA-ADPCM Voice Chunks   |  - IMA-ADPCM -> 16-bit PCM WAV         |
|  - 9,130-Glyph LVGL 9 CJK Font    |       ask_reply / permission / status      |  - MiniMax asr-1.0 (~0.5s STT)         |
|  - Streaming Card & 14-Page View  |   RX: Live Streaming Deltas (220 ms)       |  - Persistent bunny_worker.mjs         |
|  - ask_user Option Picker         |       Full Reply (up to 14 pages) + ask    |  - FIFO Session Queue (enqueueMessage) |
+-----------------------------------+                                            +----------------------------------------+
```

## Key Features

- **144×96 Cyber-Deck Pixel Companion Stage**: Features four selectable pixel companions (**Bunny**, **Neko**, **Claw**, and **M-Bot**) across seven live animation states (sleep, idle blink, 10-band real-time voice spectrum while recording, holographic keyboard while thinking/streaming, attention alert, heart reaction, and level-up confetti), backed by NVS-persisted XP and levels.
- **Hold-to-Talk Voice via MiniMax `asr-1.0`**: Records speech from the onboard ES8311 codec, compresses 2:1 to 8 kHz 4-bit IMA-ADPCM over BLE NUS, transcribes in `~0.5s` via the [MiniMax Speech-to-Text API (`asr-1.0`)](https://platform.minimax.cn/docs/guides/speech-to-text), echoes your recognized words on screen immediately, and dispatches to your local Bunny session. If Bunny is already running a turn, new voice requests enter the official FIFO Session Queue (`enqueueMessage`) cleanly without interrupting or steering active work.
- **Real-Time Streaming & 14-Page Full-Text Reader**: Streams incremental deltas from both `sendMessage` and `watchSessionTurn` at `220 ms` intervals. Tap `●` on any long reply to open a 6-line-per-page paginated reader supporting up to **14 pages (84 lines / ~2,350 UTF-8 bytes)**, while automatically filtering internal `<task-report>` payloads.
- **On-Device `ask_user` Questionnaire Cards**: Monitors `questionnaire.ask` runtime events and `questionnaire_requests` across Bunny and its delegated task sessions, presenting interactive option cards directly on the 240×320 display (including multi-step questionnaires and scrollable long questions).
- **9,130-Glyph Zero-RAM CJK Font & Bilingual UI**: Rasterized from SIL OFL 1.1 Noto Sans CJK SC into Flash `.rodata` (`0 B` dynamic SRAM cost), covering printable ASCII, all 6,763 GB2312 Level-1 + Level-2 Hanzi, Big5 Level-1 common characters, and fullwidth/unit/pinyin symbols. Switch between **English** and **Chinese** or toggle **Always-Allow** tool permissions at any time on the device.

## Three-Button Controls

| Screen | `▲` (Up Click) | `▼` (Down Click) | `●` (OK Click) | Long Press (`500 ms`) |
| --- | --- | --- | --- | --- |
| **Cyber-Deck Home** | Move focus up (Speech Card / Stage) | Move focus down | **Open 14-page Full Reader** (or **Settings** when Stage is focused) | **Hold `●` to talk, release to send**; hold `▲ / ▼` to open **Settings** |
| **Recording Voice** | — | **Cancel recording** | — | Release `●` to upload voice to Bunny |
| **Full-Text Reader** | Previous page | Next page | Back to Home | Hold `▲ / ▼` to return to Home |
| **`ask_user` Question Card** | Previous option | Next option | **Confirm highlighted option** | **Hold `●`** to page through long questions; **hold `▲ / ▼`** to dismiss |
| **Settings** | Previous item | Next item | **Toggle Language / Buddy / Approval / Sound / Brightness** | Hold `▲ / ▼` or hold `●` to return to Home |
| **Tool Approval Modal** | Scroll arguments | **Deny** | **Allow once** | **Hold `●`** to enable **Always-Allow** and approve |

## Quick Start

### 1. Run the Host BLE Bridge (`uv`)

Prerequisites:
- macOS / Linux host with Bluetooth LE, Python 3.10+, [`uv`](https://docs.astral.sh/uv/), and Node.js.
- `mcode` CLI installed and signed in on your machine.
- `MINIMAX_API_KEY` exported in your environment for [MiniMax `asr-1.0` Speech-to-Text](https://platform.minimax.cn/docs/guides/speech-to-text).

```bash
export MINIMAX_API_KEY="your-minimax-api-key"
cd tools/mcode_buddy_bridge
uv sync
uv run mcode-buddy-bridge
```

The bridge launches a persistent `bunny_worker.mjs` runtime worker attached to your local Bunny main session, scans for `MCode-*` BLE devices, and connects automatically. See [`tools/mcode_buddy_bridge/README.md`](tools/mcode_buddy_bridge/README.md) for CLI flags (`--prefix`, `--data-dir`, `--env`, `--model`).

### 2. Build, Validate, and Flash Firmware (ESP-IDF `v5.5.3`)

```bash
# Optional: regenerate and pixel-verify LVGL 9 fonts from SIL OFL 1.1 NotoSansCJKsc-Medium.otf
python3 tools/gen_mcode_font.py --font /path/to/NotoSansCJKsc-Medium.otf

# Run all static gates, C host tests, font/layout/pixel-width tests, bridge tests, and ESP32-C3 build
source ~/esp/esp-idf-v5.5.3/export.sh
./tools/validate.sh

# Flash the merged 0x0 image over USB-Serial/JTAG
python -m esptool --chip esp32c3 -p /dev/cu.usbmodem101 -b 460800 \
  --before default_reset --after hard_reset \
  write_flash --flash_mode dio --flash_size 8MB --flash_freq 80m \
  0x0 build/FoloToy-AI-Passport-full.bin
```

## Repository Layout

- `main/` — Companion firmware application: NimBLE NUS transport (`mcode_buddy_ble.c`), zero-allocation JSON line protocol (`mcode_buddy_protocol.c`), IMA-ADPCM voice recorder & non-blocking SFX (`mcode_buddy_adpcm.c`, `mcode_buddy_sfx.c`), pure state machine (`mcode_buddy_state.c`), 144×96 pixel habitat renderer (`mcode_buddy_sprites.c`), NVS persistence (`mcode_buddy_store.c`), and LVGL 9 Cyber-Deck UI (`mcode_buddy_ui.c`).
- `tools/mcode_buddy_bridge/` — `uv`-managed BLE NUS bridge (`bridge.py`, `protocol.py`) and persistent Bunny runtime worker (`bunny_worker.mjs`).
- `tools/gen_mcode_font.py` & `assets/fonts/` — LVGL 9 CJK subset rasterizer with per-pixel readback and zero-clipping verification.
- `tests/` — Host C unit tests (`test_mcode_buddy.c`), glyph coverage gate (`test_mcode_font_coverage.py`), container non-overlap & `adv_w` pixel-width gate (`test_mcode_ui_layout.py`), and bridge unit tests (`test_mcode_bridge.py`).
- `components/bsp/` & `docs/` — Hardware BSP and engineering documentation from [FoloToy AI Passport](docs/README.md).

## Acknowledgements & License

Built on the open-source [FoloToy AI Passport](https://gitee.com/FoloToy/ai-passport) hardware platform and BSP under the [MIT License](/LICENSE). Generated bitmap fonts in `assets/fonts/` derive from `notofonts/noto-cjk` under the SIL Open Font License 1.1 (see [`assets/README.md`](assets/README.md)).
