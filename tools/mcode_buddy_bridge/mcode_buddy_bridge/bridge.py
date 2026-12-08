#!/usr/bin/env python3
"""Direct BLE NUS Bridge between FoloToy AI Passport and local MiniMax Bunny.

- Direct audio (.wav) forwarding to Bunny Runtime (no intermediate ASR!)
- Real-time streaming deltas pushed to AI Passport Speech & Detail Cards
- Interactive ask_user (questionnaire_requests) option selection on AI Passport
- Auto-Allow / manual permission synchronization
"""

from __future__ import annotations

import argparse
import asyncio
import base64
import json
import logging
import shutil
import tempfile
import time
from pathlib import Path
from typing import Any

try:
    from .protocol import (
        DEFAULT_BRIDGE_HOST,
        DEFAULT_BRIDGE_PORT,
        NUS_RX_CHAR_UUID,
        NUS_SERVICE_UUID,
        NUS_TX_CHAR_UUID,
        ActivePrompt,
        BridgeState,
        adpcm_to_wav_bytes,
        encode_json_line,
    )
except ImportError:
    from protocol import (  # type: ignore
        DEFAULT_BRIDGE_HOST,
        DEFAULT_BRIDGE_PORT,
        NUS_RX_CHAR_UUID,
        NUS_SERVICE_UUID,
        NUS_TX_CHAR_UUID,
        ActivePrompt,
        BridgeState,
        adpcm_to_wav_bytes,
        encode_json_line,
    )

LOG = logging.getLogger("bunny_buddy_bridge")
WORKER_EVT_PREFIX = "@@BUNNY_EVT@@"
STREAM_PUSH_INTERVAL_SEC = 0.22


class BunnyBleBridge:
    def __init__(self, prefix: str, data_dir: Path, build_env: str = "auto", model: str = "") -> None:
        self.prefix = prefix
        self.build_env = build_env
        self.model = model
        self.state = BridgeState(data_dir=data_dir)
        self.state.refresh_from_local_bunny()
        self._rx_buf = bytearray()
        self._client: Any = None
        self._pending_waiters: dict[str, asyncio.Future[str]] = {}
        self._push_event = asyncio.Event()
        self._voice_buf = bytearray()
        self._voice_rate = 8000
        self._voice_lang = "zh"
        self._voice_active = False
        self._voice_timeout_handle: asyncio.TimerHandle | None = None
        self._worker_proc: asyncio.subprocess.Process | None = None
        self._worker_ready = asyncio.Event()
        self._last_stream_push = 0.0
        self._stream_flush_handle: asyncio.TimerHandle | None = None
        self._voice_dir = Path(tempfile.gettempdir()) / "mcode-bunny-voice"
        self._voice_dir.mkdir(parents=True, exist_ok=True)

    def _request_ble_push(self, throttled: bool = False) -> None:
        if not throttled:
            if self._stream_flush_handle is not None:
                self._stream_flush_handle.cancel()
                self._stream_flush_handle = None
            self._last_stream_push = time.monotonic()
            self._push_event.set()
            return

        now = time.monotonic()
        elapsed = now - self._last_stream_push
        if elapsed >= STREAM_PUSH_INTERVAL_SEC:
            self._last_stream_push = now
            self._push_event.set()
        elif self._stream_flush_handle is None:
            delay = max(0.05, STREAM_PUSH_INTERVAL_SEC - elapsed)
            loop = asyncio.get_running_loop()
            self._stream_flush_handle = loop.call_later(delay, self._flush_throttled_push)

    def _flush_throttled_push(self) -> None:
        self._stream_flush_handle = None
        self._last_stream_push = time.monotonic()
        self._push_event.set()

    def _save_voice_wav(self, adpcm_bytes: bytes, sample_rate: int) -> Path:
        wav_bytes = adpcm_to_wav_bytes(adpcm_bytes, sample_rate=sample_rate)
        ts_ms = int(time.time() * 1000)
        wav_path = self._voice_dir / f"passport_voice_{ts_ms}.wav"
        wav_path.write_bytes(wav_bytes)
        # Keep the 40 most recent recordings so Bunny session history attachments stay readable
        existing = sorted(self._voice_dir.glob("passport_voice_*.wav"), key=lambda p: p.stat().st_mtime)
        for old in existing[:-40]:
            try:
                old.unlink(missing_ok=True)
            except OSError:
                pass
        return wav_path

    async def _send_to_worker(self, cmd: dict[str, Any]) -> bool:
        proc = self._worker_proc
        if proc is None or proc.stdin is None or proc.returncode is not None:
            LOG.warning("Bunny Runtime Worker 未就绪，无法发送指令: %s", cmd.get("op"))
            return False
        await self._worker_ready.wait()
        line = (json.dumps(cmd, ensure_ascii=False) + "\n").encode("utf-8")
        proc.stdin.write(line)
        await proc.stdin.drain()
        return True

    async def bunny_worker_loop(self) -> None:
        node_bin = shutil.which("node") or "/opt/homebrew/bin/node"
        worker_script = Path(__file__).resolve().parent / "bunny_worker.mjs"
        while True:
            self._worker_ready.clear()
            LOG.info("正在启动常驻 Bunny Runtime Worker (%s)...", worker_script.name)
            try:
                worker_cmd = [
                    node_bin,
                    str(worker_script),
                    "--data-dir",
                    str(self.state.data_dir),
                    "--env",
                    self.build_env,
                ]
                if self.model:
                    worker_cmd.extend(["--model", self.model])
                proc = await asyncio.create_subprocess_exec(
                    *worker_cmd,
                    stdin=asyncio.subprocess.PIPE,
                    stdout=asyncio.subprocess.PIPE,
                    stderr=asyncio.subprocess.PIPE,
                )
                self._worker_proc = proc

                async def _drain_stderr(stderr: asyncio.StreamReader) -> None:
                    while True:
                        raw_err = await stderr.readline()
                        if not raw_err:
                            break
                        txt_err = raw_err.decode("utf-8", errors="replace").strip()
                        if txt_err:
                            LOG.debug("[worker] %s", txt_err)

                stderr_task = asyncio.create_task(_drain_stderr(proc.stderr))  # type: ignore[arg-type]

                assert proc.stdout is not None
                while True:
                    raw = await proc.stdout.readline()
                    if not raw:
                        break
                    line = raw.decode("utf-8", errors="replace").strip()
                    if not line.startswith(WORKER_EVT_PREFIX):
                        continue
                    try:
                        evt = json.loads(line[len(WORKER_EVT_PREFIX) :])
                    except json.JSONDecodeError:
                        continue
                    self._handle_worker_event(evt)

                await stderr_task
                rc = await proc.wait()
                LOG.warning("Bunny Runtime Worker 已退出 (code=%s)，2 秒后自动拉起...", rc)
            except asyncio.CancelledError:
                if self._worker_proc and self._worker_proc.returncode is None:
                    self._worker_proc.terminate()
                raise
            except Exception as exc:  # noqa: BLE001
                LOG.warning("Bunny Runtime Worker 异常 (%s)，3 秒后重试...", exc)
            finally:
                self._worker_proc = None
                self._worker_ready.clear()
            await asyncio.sleep(2.5)

    def _handle_worker_event(self, evt: dict[str, Any]) -> None:
        kind = str(evt.get("event") or "")
        if kind == "ready":
            sid = str(evt.get("bunny_session_id") or "")
            if sid:
                self.state.bunny_session_id = sid
            self._worker_ready.set()
            LOG.info(
                "常驻 Bunny Runtime 已就绪! session=%s asr=%s(ready=%s) main=%s task=%s",
                sid,
                evt.get("asr_model"),
                evt.get("asr_ready"),
                evt.get("main_model"),
                evt.get("task_model"),
            )
            asyncio.create_task(
                self._send_to_worker({"op": "set_auto_approve", "auto_approve": self.state.device_auto_approve})
            )
            self.state.refresh_from_local_bunny()
            self._request_ble_push()
        elif kind == "voice_decoded":
            spoken = str(evt.get("text") or "").strip()
            if spoken:
                self.state.pending_user_msg = spoken
                self.state.cli_asking_bunny = True
                LOG.info("MiniMax ASR (asr-1.0) 识别完成 (%sms): %s", evt.get("decode_ms"), spoken)
                self._request_ble_push()
        elif kind == "turn_queued":
            spoken = str(evt.get("user_display") or "").strip()
            if spoken:
                self.state.pending_user_msg = spoken
            self.state.cli_asking_bunny = True
            q_hint = (
                "Queued — replying right after current turn..."
                if self.state.device_lang == "en"
                else "已入队，等上一条回复收尾后立即处理..."
            )
            self.state.set_stream_chunk(q_hint, streaming=False)
            LOG.info("当前会话忙碌，新语音已按顺序排入队列 (不打断/不 steer 旧回合): %s", spoken)
            self._request_ble_push()
        elif kind == "turn_started":
            self.state.pending_user_msg = str(evt.get("user_display") or "● [AI Passport 语音直传]")
            self.state.cli_asking_bunny = True
            self.state.is_streaming = True
            self.state.live_stream_text = ""
            self._request_ble_push()
        elif kind == "stream":
            txt = str(evt.get("text") or "").strip()
            if txt:
                self.state.cli_asking_bunny = False
                self.state.set_stream_chunk(txt, streaming=True)
                self._request_ble_push(throttled=True)
        elif kind == "turn_done":
            txt = str(evt.get("text") or "").strip()
            self.state.refresh_from_local_bunny()
            if txt and (
                not self.state.messages
                or self.state.messages[-1]["role"] != "assistant"
            ):
                self.state.messages.append({"role": "assistant", "text": txt[:950]})
                self.state.messages = self.state.messages[-4:]
            self.state.clear_stream()
            LOG.info("Bunny 回合输出完成 (awaiting_user=%s): %s", evt.get("awaiting_user"), txt[:80])
            self._request_ble_push()
        elif kind == "turn_error":
            err_msg = str(evt.get("message") or "语音请求异常")
            self.state.clear_stream()
            self.state.messages.append({"role": "assistant", "text": f"Bunny 提示: {err_msg[:180]}"})
            self.state.messages = self.state.messages[-6:]
            LOG.warning("Bunny 回合错误: %s", err_msg)
            self._request_ble_push()
        elif kind == "ask":
            ask_obj = evt.get("ask")
            if isinstance(ask_obj, dict):
                self.state.cli_asking_bunny = False
                self.state.is_streaming = False
                self.state.set_worker_question(ask_obj)
                LOG.info(
                    "收到 Bunny ask_user 问卷并推送硬件卡片: id=%s q=%s opts=%d",
                    ask_obj.get("id"),
                    str(ask_obj.get("q") or "")[:50],
                    len(ask_obj.get("opts") or []),
                )
                self._request_ble_push()
        elif kind == "ask_clear":
            ask_id = str(evt.get("id") or "")
            self.state.clear_question(ask_id)
            self._request_ble_push()
        elif kind == "ask_submitted":
            self.state.cli_asking_bunny = True
            self._request_ble_push()
        elif kind == "permission":
            pid = str(evt.get("id") or "")
            if pid:
                self.state.active_prompt = ActivePrompt(
                    prompt_id=pid,
                    tool=str(evt.get("tool") or "tool"),
                    hint=str(evt.get("hint") or ""),
                )
                self._request_ble_push()
        elif kind == "permission_clear":
            self.state.clear_prompt(str(evt.get("id") or ""))
            self._request_ble_push()

    def _on_notify(self, _sender: Any, data: bytearray) -> None:
        self._rx_buf.extend(data)
        while b"\n" in self._rx_buf:
            raw_line, _, rest = self._rx_buf.partition(b"\n")
            self._rx_buf = bytearray(rest)
            text = raw_line.decode("utf-8", errors="replace").strip()
            if not text:
                continue
            try:
                msg = json.loads(text)
            except json.JSONDecodeError:
                continue
            self._handle_device_message(msg)

    def _handle_device_message(self, msg: dict[str, Any]) -> None:
        cmd = msg.get("cmd")
        if cmd == "permission":
            pid = str(msg.get("id") or "")
            dec = str(msg.get("decision") or "")
            if dec == "always":
                self.state.device_auto_approve = True
                LOG.info("硬件已开启「始终允许」并放行: id=%s", pid)
            else:
                LOG.info("收到硬件审批结果: id=%s decision=%s", pid, dec)
            self.state.clear_prompt(pid)
            fut = self._pending_waiters.pop(pid, None)
            if fut and not fut.done():
                fut.set_result(dec)
            asyncio.create_task(
                self._send_to_worker(
                    {
                        "op": "permission_reply",
                        "id": pid,
                        "decision": dec,
                        "auto_approve": self.state.device_auto_approve,
                    }
                )
            )
            self._request_ble_push()
        elif cmd == "ask_reply":
            ask_id = str(msg.get("id") or "")
            step_id = str(msg.get("step_id") or "")
            option_id = str(msg.get("option_id") or "")
            idx = int(msg.get("idx") if msg.get("idx") is not None else -1)
            cur_q = self.state.active_question
            agent_name = cur_q.agent_name if cur_q else "bunny"
            LOG.info(
                "收到硬件 ask_user 选择: id=%s step=%s option=%s idx=%d",
                ask_id,
                step_id,
                option_id,
                idx,
            )
            if cur_q and cur_q.ask_id == ask_id and idx >= 0 and cur_q.step_index + 1 < cur_q.total_steps:
                self.state.ask_step_overrides[ask_id] = cur_q.step_index + 1
            else:
                self.state.clear_question(ask_id)
                if idx >= 0:
                    self.state.cli_asking_bunny = True
            asyncio.create_task(
                self._send_to_worker(
                    {
                        "op": "ask_reply",
                        "id": ask_id,
                        "step_id": step_id,
                        "option_id": option_id,
                        "idx": idx,
                        "agent_name": agent_name,
                    }
                )
            )
            self._request_ble_push()
        elif cmd == "voice_begin":
            self._voice_buf.clear()
            self._voice_rate = int(msg.get("rate") or 8000)
            self._voice_lang = "en" if str(msg.get("lang") or "zh") == "en" else "zh"
            self._voice_active = True
            self._arm_voice_watchdog()
            LOG.info(
                "开始接收硬件原声流 (expected=%s bytes @ %dHz, lang=%s)...",
                msg.get("bytes"),
                self._voice_rate,
                self._voice_lang,
            )
        elif cmd == "voice_chunk" and self._voice_active:
            b64_str = str(msg.get("d") or "")
            if b64_str:
                try:
                    self._voice_buf.extend(base64.b64decode(b64_str))
                except Exception:  # noqa: BLE001
                    pass
            self._arm_voice_watchdog()
        elif cmd == "voice_end" and self._voice_active:
            self._finalize_voice_stream()
        elif cmd == "bunny_ask":
            prompt_text = str(msg.get("prompt") or "").strip()
            if prompt_text:
                asyncio.create_task(self._send_to_worker({"op": "send_text", "prompt": prompt_text}))
        elif msg.get("ack") == "status":
            data = msg.get("data") or {}
            self.state.device_auto_approve = bool(data.get("auto", True))
            self.state.device_lang = "en" if str(data.get("lang") or "zh") == "en" else "zh"
            asyncio.create_task(
                self._send_to_worker({"op": "set_auto_approve", "auto_approve": self.state.device_auto_approve})
            )
            LOG.info("硬件状态: %s", json.dumps(data, ensure_ascii=False))

    def _arm_voice_watchdog(self) -> None:
        if self._voice_timeout_handle is not None:
            self._voice_timeout_handle.cancel()
        loop = asyncio.get_running_loop()
        self._voice_timeout_handle = loop.call_later(3.0, self._on_voice_watchdog)

    def _on_voice_watchdog(self) -> None:
        self._voice_timeout_handle = None
        if self._voice_active:
            LOG.warning("语音流超过 3.0s 未收到 voice_end，自动提交已接收的 %d 字节音频", len(self._voice_buf))
            self._finalize_voice_stream()

    def _finalize_voice_stream(self) -> None:
        if self._voice_timeout_handle is not None:
            self._voice_timeout_handle.cancel()
            self._voice_timeout_handle = None
        self._voice_active = False
        raw_adpcm = bytes(self._voice_buf)
        self._voice_buf.clear()
        asyncio.create_task(self._forward_voice_direct_to_bunny(raw_adpcm, self._voice_rate, self._voice_lang))

    async def _forward_voice_direct_to_bunny(self, adpcm_bytes: bytes, sample_rate: int, lang: str) -> None:
        if len(adpcm_bytes) < 600:
            self.state.messages.append(
                {
                    "role": "assistant",
                    "text": "录音时间太短啦，请按住确定键说完再松手。"
                    if lang != "en"
                    else "Recording too short — hold OK while speaking, then release.",
                }
            )
            self.state.messages = self.state.messages[-6:]
            self._request_ble_push()
            return

        wav_path = await asyncio.to_thread(self._save_voice_wav, adpcm_bytes, sample_rate)
        duration_sec = (len(adpcm_bytes) * 2) / float(max(1, sample_rate))
        LOG.info(
            "硬件语音已解码为 WAV (%s, %.1fs, %d bytes ADPCM)，免 ASR 直传 Bunny...",
            wav_path.name,
            duration_sec,
            len(adpcm_bytes),
        )
        self.state.pending_user_msg = (
            "● [AI Passport 语音直传]" if lang != "en" else "● [AI Passport Voice]"
        )
        self.state.cli_asking_bunny = True
        self._request_ble_push()

        ok = await self._send_to_worker(
            {
                "op": "send_voice",
                "wav_path": str(wav_path),
                "lang": lang,
                "spaces": list(self.state.spaces),
            }
        )
        if not ok:
            self.state.clear_stream()
            self.state.messages.append({"role": "assistant", "text": "Bunny 运行时正在启动，请稍后重试。"})
            self.state.messages = self.state.messages[-6:]
            self._request_ble_push()

    async def send_obj(self, obj: dict[str, Any]) -> bool:
        client = self._client
        if client is None or not client.is_connected:
            return False
        payload = encode_json_line(obj)
        for i in range(0, len(payload), 180):
            await client.write_gatt_char(NUS_RX_CHAR_UUID, payload[i : i + 180], response=False)
        return True

    async def local_bunny_watcher(self) -> None:
        while True:
            if not self.state.is_streaming and self.state.refresh_from_local_bunny():
                self._request_ble_push()
            await asyncio.sleep(1.2)

    async def handle_hook_client(
        self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter
    ) -> None:
        try:
            raw = await asyncio.wait_for(reader.readline(), timeout=2.0)
            if not raw:
                return
            payload = json.loads(raw.decode("utf-8"))
            self.state.refresh_from_local_bunny()
            prompt_id = self.state.apply_hook_event(payload)

            if prompt_id:
                if self.state.device_auto_approve:
                    self.state.clear_prompt(prompt_id)
                    resp: dict[str, Any] = {"ok": True, "id": prompt_id, "decision": "always"}
                else:
                    self._request_ble_push()
                    loop = asyncio.get_running_loop()
                    fut: asyncio.Future[str] = loop.create_future()
                    self._pending_waiters[prompt_id] = fut
                    try:
                        decision = await asyncio.wait_for(fut, timeout=11.0)
                        resp = {"ok": True, "id": prompt_id, "decision": decision}
                    except asyncio.TimeoutError:
                        self._pending_waiters.pop(prompt_id, None)
                        self.state.clear_prompt(prompt_id)
                        self._request_ble_push()
                        resp = {"ok": True, "id": prompt_id, "decision": "timeout"}
            else:
                if self.state.is_bunny_related_session(str(payload.get("session_id") or "")):
                    self._request_ble_push()
                resp = {"ok": True}

            writer.write(encode_json_line(resp))
            await writer.drain()
        except Exception:  # noqa: BLE001
            pass
        finally:
            writer.close()
            try:
                await writer.wait_closed()
            except Exception:  # noqa: BLE001
                pass

    async def ble_loop(self) -> None:
        from bleak import BleakClient, BleakScanner

        prefixes = tuple(p.strip() for p in self.prefix.split(",") if p.strip())
        while True:
            LOG.info("正在扫描 AI Passport (%s-*)...", ", ".join(prefixes))
            devices = await BleakScanner.discover(timeout=4.0, return_adv=True)
            target = None
            display_name = ""
            for dev, adv in devices.values():
                live_name = adv.local_name or dev.name or ""
                uuids = [u.lower() for u in (adv.service_uuids or [])]
                if any(live_name.startswith(p) for p in prefixes) or NUS_SERVICE_UUID in uuids:
                    if not prefixes or any(live_name.startswith(p) for p in prefixes):
                        target = dev
                        display_name = live_name or str(dev.address)
                        break

            if target is None:
                await asyncio.sleep(2.0)
                continue

            LOG.info(
                "发现硬件 %s，正在直连本机 Bunny (%s)...",
                display_name,
                self.state.bunny_session_id or "auto",
            )
            try:
                async with BleakClient(target) as client:
                    self._client = client
                    await client.start_notify(NUS_TX_CHAR_UUID, self._on_notify)
                    self.state.refresh_from_local_bunny()
                    await self.send_obj({"cmd": "status"})
                    await self.send_obj(self.state.to_heartbeat_dict())
                    LOG.info(
                        "已将 %s 直连到本机 Bunny! 已同步 %d 条对话气泡 (ask=%s)",
                        display_name,
                        len(self.state.messages),
                        self.state.active_question.ask_id if self.state.active_question else "none",
                    )

                    last_status = time.time()
                    while client.is_connected:
                        try:
                            await asyncio.wait_for(self._push_event.wait(), timeout=8.0)
                        except asyncio.TimeoutError:
                            pass
                        self._push_event.clear()
                        if not client.is_connected:
                            break
                        await self.send_obj(self.state.to_heartbeat_dict())
                        if time.time() - last_status >= 30.0:
                            await self.send_obj({"cmd": "status"})
                            last_status = time.time()
            except Exception as exc:  # noqa: BLE001
                LOG.warning("蓝牙断开 (%s)，3 秒后自动重连...", exc)
            finally:
                self._client = None
            await asyncio.sleep(3.0)


async def async_main(args: argparse.Namespace) -> None:
    bridge = BunnyBleBridge(
        prefix=args.prefix,
        data_dir=Path(args.data_dir).expanduser(),
        build_env=args.env,
        model=args.model,
    )
    server = await asyncio.start_server(bridge.handle_hook_client, args.host, args.port)
    LOG.info(
        "Bunny 原声直传+流式桥接已启动 (Bunny 会话=%s, 气泡=%d, Hook端口=%s:%d)",
        bridge.state.bunny_session_id or "初始化中",
        len(bridge.state.messages),
        args.host,
        args.port,
    )
    async with server:
        await asyncio.gather(
            bridge.bunny_worker_loop(),
            bridge.ble_loop(),
            bridge.local_bunny_watcher(),
        )


def main() -> int:
    ap = argparse.ArgumentParser(description="MiniMax Bunny Hardware Companion BLE Bridge")
    ap.add_argument("--prefix", default="MCode", help="BLE device name prefix")
    ap.add_argument("--data-dir", default="~/.minimax", help="MiniMax Code active data directory")
    ap.add_argument("--env", default="auto", help="MiniMax Code environment (auto, prod, or staging)")
    ap.add_argument("--model", default="", help="Optional provider/model override for Bunny sessions")
    ap.add_argument("--host", default=DEFAULT_BRIDGE_HOST)
    ap.add_argument("--port", type=int, default=DEFAULT_BRIDGE_PORT)
    args = ap.parse_args()

    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s [%(levelname)s] %(message)s",
        datefmt="%H:%M:%S",
    )
    try:
        asyncio.run(async_main(args))
    except KeyboardInterrupt:
        LOG.info("Bunny 桥接已停止")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
