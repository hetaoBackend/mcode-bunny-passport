# MiniMax Bunny Hardware Companion · FoloToy AI Passport

专为 **MiniMax Code (MCode) · Bunny** 打造的随身实体交互伴侣（运行于 [FoloToy AI Passport](https://gitee.com/FoloToy/ai-passport)：ESP32-C3 · 8 MB Flash · 240×320 圆角竖屏 · GPIO0 三键分压 · ES8311 音频编解码 · CW2017 电量计）。

## 核心特性

- **144×96 Cyber-Deck 动态像素伙伴舞台**：内置 **机甲兔 Bunny / 终端猫 Neko / 赛博蟹 Claw / 矩阵核 M-Bot** 4 款角色与 7 种实时状态动画（休眠、待命、按住对讲 10 路实时频谱、全息键盘思考、提问/审批提醒、爱心反馈、升级彩带），以及持久化等级与经验条（NVS）。
- **按住 `●` 对讲（MiniMax `asr-1.0` 毫秒级语音输入）**：板载 ES8311 采集语音并编码为 IMA-ADPCM 通过 BLE NUS 上传，电脑端桥接调用 [MiniMax `asr-1.0` Speech-to-Text API](https://platform.minimax.cn/docs/guides/speech-to-text)（实测 `~0.5s`）转写并立即回显到屏幕，随后交由本机常驻 Bunny Runtime 处理（忙碌时自动走 `enqueueMessage` 顺序入队，不打断在途任务）。
- **全链路流式输出 + 14 页长文阅读器**：Bunny 生成回复时按 `220 ms` 节流实时流式刷新到硬件对话卡；点按 `●` 可展开 6 行/页、最多 **14 页（84 行）** 的全文详情阅读器，并自动过滤 `<task-report>` 等内部子任务系统包。
- **硬件端 `ask_user` 选项卡片交互**：当 Bunny（或其派发的子任务）发起 `ask_user` 确认或单选提问时，硬件屏幕直接弹出问题与选项卡片，用 `▲ / ▼` 选定并按 `●` 即可原地回填继续执行。
- **9,100+ 字形高覆盖中英双语 UI**：基于 SIL OFL 1.1 Noto Sans CJK SC 生成 LVGL 9 字库（完整覆盖 GB2312 一二级 6,763 汉字、Big5 常用字及全套标点/单位/拼音符号，纯 Flash XIP 存储、0 字节动态 RAM 占用），支持随时一键切换 **中文 / English** 与权限 **始终允许 / 手动确认**。

## 三键直觉操作

| 页面 | `▲`（上键） | `▼`（下键） | `●`（确定短按） | 长按操作（500 ms） |
| --- | --- | --- | --- | --- |
| **Cyber-Deck 主舞台** | 上移焦点（对话卡 / 角色舞台） | 下移焦点 | **展开 14 页全文详情**（选中舞台卡时打开设置） | **按住 `●` 对着麦克风说话，松开即发送**；长按 `▲ / ▼` 直接打开设置 |
| **录音对讲中** | — | **取消本次录音** | — | 松开 `●` 立即上传语音给 Bunny |
| **全文详情阅读页** | 上一页 | 下一页 | 返回主舞台 | 长按 `▲ / ▼` 返回主舞台 |
| **`ask_user` 提问卡片** | 上一个选项 | 下一个选项 | **确认提交当前高亮选项** | **长按 `●`** 翻页看长问题全文；**长按 `▲ / ▼`** 取消/跳过提问 |
| **设置页（Settings）** | 上一项 | 下一项 | **切换 中英文 / 角色 / 始终允许 / 音效 / 亮度** | 长按 `▲ / ▼` 或长按 `●` 一键返回主舞台 |
| **工具权限审批弹窗** | 滚动查看参数 | **拒绝** | **本次同意** | **长按 `●` 开启「始终允许」并放行** |

## 快速开始

### 1. 启动电脑端 Bunny 蓝牙桥接器（`uv`）

确保本机已安装并登录 `mcode` CLI，且环境变量中配置了支持 [MiniMax Speech-to-Text (`asr-1.0`)](https://platform.minimax.cn/docs/guides/speech-to-text) 的 `MINIMAX_API_KEY`：

```bash
export MINIMAX_API_KEY="your-minimax-api-key"
cd tools/mcode_buddy_bridge
uv sync
uv run mcode-buddy-bridge
```

桥接器启动后会自动拉起常驻 `bunny_worker.mjs` 绑定本机 Bunny 主会话，并通过 BLE 自动扫描连接 `MCode-<MAC后缀>` 硬件。

### 2. 构建、全量门禁校验与烧录固件（ESP-IDF `v5.5.3`）

```bash
# 如需重新生成 LVGL 9 中文字库（需提供 SIL OFL 1.1 NotoSansCJKsc-Medium.otf）
python3 tools/gen_mcode_font.py --font /path/to/NotoSansCJKsc-Medium.otf

# 运行主机 C 单测、字库覆盖门禁、UI 几何/像素宽度门禁、Python 桥接单测及 ESP32-C3 固件构建
source ~/esp/esp-idf-v5.5.3/export.sh
./tools/validate.sh

# 从 0x0 偏移烧录完整合并固件
python -m esptool --chip esp32c3 -p /dev/cu.usbmodem101 -b 460800 \
  --before default_reset --after hard_reset \
  write_flash --flash_mode dio --flash_size 8MB --flash_freq 80m \
  0x0 build/FoloToy-AI-Passport-full.bin
```

## 致谢与许可

硬件 BSP 与工程基线基于 [FoloToy/ai-passport](https://gitee.com/FoloToy/ai-passport) 构建；内置生成的点阵字库派生自 `notofonts/noto-cjk`（SIL Open Font License 1.1）。详见原仓库各组件与文档目录许可说明。
