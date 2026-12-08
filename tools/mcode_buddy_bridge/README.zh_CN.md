<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# MiniMax Bunny 蓝牙硬件直连桥接器

通过 BLE Nordic UART Service（NUS）将 FoloToy AI Passport **直连到本机 MiniMax Code (MCode) · Bunny 主会话**（自动过滤普通 `mavis` 会话与 `<task-report>` 等内部系统包）。

## 一键启动

```bash
export MINIMAX_API_KEY="你的 MiniMax 订阅 API Key"
cd tools/mcode_buddy_bridge
uv sync
uv run mcode-buddy-bridge
```

## 核心能力

- **按住对讲 + MiniMax `asr-1.0` 极速转写**：将硬件上传的 `8 kHz` IMA-ADPCM 语音解码为 WAV，调用 `https://api.minimax.cn/v1/speech_to_text`（`asr-1.0`，按当前硬件语言自动携带 `language: zh/en`）在约 `0.5s` 内完成识别并回显上屏；若 Bunny 主会话当前正忙，自动通过 `enqueueMessage` 顺序入队，不打断在途回合。
- **全链路流式输出 + 14 页长文通道**：实时监听 `sendMessage` 与 `watchSessionTurn` 增量流，按 `220 ms` 节流推送到硬件屏幕，并通过 `reply` 长文通道支持最多 14 页（84 行）详情翻页。
- **硬件端 `ask_user` 选项卡片回填**：同步 Bunny 主会话及派发子任务会话的 `questionnaire_requests`，支持在硬件上用 `▲ / ▼` 选择、`●` 确认并调用 `replyQuestionnaire` 原地恢复执行。
- **中英文与「始终允许」实时同步**：硬件端切换语言或权限「始终允许 / 手动确认」后即时同步至桥接进程。
