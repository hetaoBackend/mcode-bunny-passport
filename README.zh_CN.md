[English](README.md) · **简体中文**

<h1 align="center">MCode Bunny Passport</h1>

<p align="center">
  <strong>专为 MiniMax Code (MCode) · Bunny 打造的随身 Cyber-Deck 实体交互伴侣</strong><br>
  基于 FoloToy AI Passport 开源硬件（ESP32-C3 · 8 MB Flash · 240×320 圆角竖屏 · 三键分压 ADC · ES8311 音频 · CW2017 电量计）
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Target-ESP32--C3-00e5ff?style=flat-square" alt="ESP32-C3">
  <img src="https://img.shields.io/badge/ESP--IDF-v5.5.3-2563eb?style=flat-square" alt="ESP-IDF v5.5.3">
  <img src="https://img.shields.io/badge/Transport-BLE_NUS-10b981?style=flat-square" alt="BLE NUS">
  <img src="https://img.shields.io/badge/Voice-MiniMax_asr--1.0-8b5cf6?style=flat-square" alt="MiniMax ASR">
  <a href="/LICENSE"><img src="https://img.shields.io/badge/License-MIT-64748b?style=flat-square" alt="MIT License"></a>
</p>

<p align="center">
  <img src="/assets/images/home.jpg" alt="FoloToy AI Passport 硬件外观" width="100%">
</p>

---

**MCode Bunny Passport** 将 FoloToy AI Passport 打造成本机 **MiniMax Code (MCode) · Bunny** 的随身桌面与口袋硬件伴侣：按住中间按键即可直接对 Bunny 说话，在 240×320 屏幕上实时观看流式回复、翻阅多页长文详情，并用三颗实体按键直接完成 `ask_user` 确认提问与工具权限审批。

## 系统架构

```text
+-----------------------------------+        BLE Nordic UART Service (NUS)       +----------------------------------------+
|  FoloToy AI Passport (ESP32-C3)   |  <======================================>  |  mcode-buddy-bridge (Python / uv)      |
|  - 144x96 RGB565 动态像素舞台     |   TX: 8 kHz 4-bit IMA-ADPCM 语音分片       |  - IMA-ADPCM -> 16-bit PCM WAV         |
|  - 9,130 字形 LVGL 9 中文字库     |       ask_reply / permission / status      |  - MiniMax asr-1.0 (~0.5s 语音转写)    |
|  - 流式对话卡 + 14 页长文阅读器   |   RX: 实时流式增量 (220 ms 节流)           |  - 常驻 bunny_worker.mjs 运行时进程    |
|  - ask_user 硬件选项卡片          |       完整长文 (最多 14 页) + ask 问卷     |  - FIFO 顺序入队 (enqueueMessage)      |
+-----------------------------------+                                            +----------------------------------------+
```

## 核心特性

- **144×96 Cyber-Deck 动态像素伙伴舞台**：内置 **机甲兔 Bunny / 终端猫 Neko / 赛博蟹 Claw / 矩阵核 M-Bot** 4 款角色与 7 种实时动画状态（休眠、待命眨眼、按住说话 10 路实时频谱柱、思考/流式全息键盘、提问/审批提醒、爱心反馈、升级彩带），搭配 NVS 持久化的等级与经验条。
- **按住 `●` 对讲（MiniMax `asr-1.0` 毫秒级语音输入）**：板载 ES8311 采集人声并编码为 8 kHz 4-bit IMA-ADPCM 经蓝牙分片上传，电脑端调用 [MiniMax `asr-1.0` 语音识别接口](https://platform.minimax.cn/docs/guides/speech-to-text)（实测约 `0.5s`）转写后立即回显到屏幕，随后发往本机常驻 Bunny 主会话；若当前会话正忙，自动走官方 `enqueueMessage` 顺序入队，绝不打断或混入在途任务。
- **全链路流式输出 + 14 页全文阅读器**：实时监听 `sendMessage` 与 `watchSessionTurn` 增量流，按 `220 ms` 节流刷新硬件对话卡；点按 `●` 可展开 6 行/页、最多 **14 页（84 行 / ~2,350 UTF-8 字节）** 的长文阅读器，并自动过滤 `<task-report>` 等内部子任务系统包。
- **硬件端 `ask_user` 交互式选项卡片**：同步监听 Bunny 主会话及派发子任务会话的 `questionnaire_requests`，直接在硬件屏幕弹出问题与选项胶囊（支持长问题分页阅读与多步问卷推进），按 `●` 即可原地唤醒 Bunny 继续执行。
- **9,130 字形零 RAM 中文字库与双语切换**：基于 SIL OFL 1.1 Noto Sans CJK SC 生成 Flash XIP 字库（`0 B` 动态内存占用），完整覆盖可打印 ASCII、GB2312 一级+二级全部 6,763 个汉字、Big5 一级常用字及全套标点/全角/单位/拼音符号；支持在设备设置中随时一键切换 **中文 / English** 与权限 **始终允许 / 手动确认**。

## 三键直觉操作

| 页面 | `▲`（上键短按） | `▼`（下键短按） | `●`（确定短按） | 长按操作（`500 ms`） |
| --- | --- | --- | --- | --- |
| **Cyber-Deck 主舞台** | 上移焦点（对话卡 / 角色舞台） | 下移焦点 | **展开 14 页全文详情**（选中舞台卡时打开设置） | **按住 `●` 说话，松开即发送**；长按 `▲ / ▼` 直接打开设置 |
| **录音对讲中** | — | **取消本次录音** | — | 松开 `●` 立即上传语音给 Bunny |
| **全文详情阅读页** | 上一页 | 下一页 | 返回主舞台 | 长按 `▲ / ▼` 返回主舞台 |
| **`ask_user` 提问卡片** | 上一个选项 | 下一个选项 | **确认提交当前高亮选项** | **长按 `●`** 翻页阅读长问题；**长按 `▲ / ▼`** 取消/跳过提问 |
| **设置页（Settings）** | 上一项 | 下一项 | **切换 中英文 / 角色 / 始终允许 / 音效 / 亮度** | 长按 `▲ / ▼` 或长按 `●` 一键返回主舞台 |
| **工具权限审批弹窗** | 滚动查看参数 | **拒绝** | **本次同意** | **长按 `●`** 开启「始终允许」并放行 |

## 快速开始

### 1. 启动电脑端 Bunny 蓝牙桥接器（`uv`）

环境准备：
- 支持 BLE 的 macOS / Linux 主机，已安装 Python 3.10+、[`uv`](https://docs.astral.sh/uv/) 与 Node.js。
- 本机已安装并登录 `mcode` CLI。
- 环境变量中已配置支持 [MiniMax `asr-1.0` 语音识别](https://platform.minimax.cn/docs/guides/speech-to-text) 的 `MINIMAX_API_KEY`。

```bash
export MINIMAX_API_KEY="你的 MiniMax API Key"
cd tools/mcode_buddy_bridge
uv sync
uv run mcode-buddy-bridge
```

桥接器启动后会自动拉起常驻 `bunny_worker.mjs` 挂载本机 Bunny 主会话，并扫描直连 `MCode-*` 蓝牙硬件。命令行参数（`--prefix`、`--data-dir`、`--env`、`--model`）详见 [`tools/mcode_buddy_bridge/README.zh_CN.md`](tools/mcode_buddy_bridge/README.zh_CN.md)。

### 2. 构建、全量门禁校验与烧录固件（ESP-IDF `v5.5.3`）

```bash
# 可选：基于 SIL OFL 1.1 NotoSansCJKsc-Medium.otf 重新生成并逐像素校验 LVGL 9 字库
python3 tools/gen_mcode_font.py --font /path/to/NotoSansCJKsc-Medium.otf

# 执行仓库静态检查、C 主机单测、字库覆盖门禁、UI 几何与像素宽度门禁、桥接单测及 ESP32-C3 固件构建
source ~/esp/esp-idf-v5.5.3/export.sh
./tools/validate.sh

# 从 0x0 偏移烧录完整合并固件
python -m esptool --chip esp32c3 -p /dev/cu.usbmodem101 -b 460800 \
  --before default_reset --after hard_reset \
  write_flash --flash_mode dio --flash_size 8MB --flash_freq 80m \
  0x0 build/FoloToy-AI-Passport-full.bin
```

## 目录结构

- `main/` — 固件应用源码：NimBLE NUS 蓝牙通信（`mcode_buddy_ble.c`）、零堆分配 JSON 行协议（`mcode_buddy_protocol.c`）、IMA-ADPCM 语音录制与非阻塞音效（`mcode_buddy_adpcm.c`、`mcode_buddy_sfx.c`）、纯状态机（`mcode_buddy_state.c`）、144×96 像素舞台渲染（`mcode_buddy_sprites.c`）、NVS 持久化（`mcode_buddy_store.c`）与 LVGL 9 UI（`mcode_buddy_ui.c`）。
- `tools/mcode_buddy_bridge/` — 基于 `uv` 的蓝牙桥接器（`bridge.py`、`protocol.py`）与常驻 Bunny 运行时工作进程（`bunny_worker.mjs`）。
- `tools/gen_mcode_font.py` 与 `assets/fonts/` — LVGL 9 中文字库生成器（含逐像素回读与零垂直裁切断言）。
- `tests/` — 主机 C 单测（`test_mcode_buddy.c`）、字库覆盖门禁（`test_mcode_font_coverage.py`）、容器无重叠与 `adv_w` 像素宽度门禁（`test_mcode_ui_layout.py`）及 Python 桥接单测（`test_mcode_bridge.py`）。
- `components/bsp/` 与 `docs/` — [FoloToy AI Passport 硬件 BSP 与工程文档](docs/README.zh_CN.md)。

## 致谢与许可

硬件平台与 BSP 基线构建于开源项目 [FoloToy AI Passport](https://gitee.com/FoloToy/ai-passport)，遵循 [MIT License](/LICENSE)。`assets/fonts/` 中生成的点阵字库派生自 `notofonts/noto-cjk`（SIL Open Font License 1.1，详见 [`assets/README.zh_CN.md`](assets/README.zh_CN.md)）。
