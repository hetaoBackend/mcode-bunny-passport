<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# MiniMax Bunny BLE Hardware Bridge

Connects a FoloToy AI Passport directly to your local **MiniMax Code (MCode) · Bunny** coordinator session over Bluetooth LE Nordic UART Service (NUS).

## Quick Start

```bash
export MINIMAX_API_KEY="your-minimax-api-key"
cd tools/mcode_buddy_bridge
uv sync
uv run mcode-buddy-bridge
```

## Capabilities

- **Hold-to-Talk Voice via MiniMax `asr-1.0`**: Decodes 8 kHz 4-bit IMA-ADPCM voice frames from the AI Passport into 16-bit PCM WAV, transcribes them in `~0.5s` via `https://api.minimax.cn/v1/speech_to_text` (`asr-1.0`), echoes the recognized text immediately on the device, and dispatches to Bunny (using `enqueueMessage` FIFO queueing whenever Bunny is already busy).
- **Live Streaming & 14-Page Reader**: Streams Bunny's incremental deltas to the device at `220 ms` intervals and delivers up to `2,350` UTF-8 bytes (`~14` pages) for full-text reading while filtering out internal `<task-report>` system payloads.
- **Hardware `ask_user` Option Cards**: Watches `questionnaire.ask` events and `questionnaire_requests` across Bunny and its delegated task sessions so you can pick options directly on the hardware screen.
- **Bilingual & Always-Allow Sync**: Syncs Chinese and English language selection and the hardware **Always-Allow** permission toggle over BLE in real time.
