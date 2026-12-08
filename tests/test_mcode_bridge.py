#!/usr/bin/env python3
"""Unit tests for Bunny Direct-Audio WAV decoder, Streaming state, and ask_user SQLite/wire sync."""

from __future__ import annotations

import io
import json
import sqlite3
import sys
import tempfile
import unittest
import wave
from pathlib import Path

BRIDGE_ROOT = Path(__file__).resolve().parents[1] / "tools" / "mcode_buddy_bridge"
sys.path.insert(0, str(BRIDGE_ROOT))

from mcode_buddy_bridge import protocol  # noqa: E402


class BunnyBridgeVoiceStreamingAndAskTests(unittest.TestCase):
    def test_adpcm_to_wav_valid_riff(self) -> None:
        wav_bytes = protocol.adpcm_to_wav_bytes(bytes([0x12, 0x84, 0x3F] * 100), sample_rate=8000)
        with wave.open(io.BytesIO(wav_bytes), "rb") as wf:
            self.assertEqual(wf.getnchannels(), 1)
            self.assertEqual(wf.getsampwidth(), 2)
            self.assertEqual(wf.getframerate(), 8000)
            self.assertEqual(wf.getnframes(), 600)

    def test_streaming_and_ask_user_questionnaire_sync(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "bunny" / "data").mkdir(parents=True)
            (root / "v2" / "sqlite").mkdir(parents=True)

            bconn = sqlite3.connect(root / "bunny" / "data" / "bunny.sqlite")
            bconn.execute(
                "CREATE TABLE local_runtime_task_spaces (name TEXT, status TEXT, updated_at_ms INTEGER)"
            )
            bconn.execute(
                "CREATE TABLE local_runtime_assignment_tasks "
                "(session_id TEXT, assigner_session_id TEXT, completion_state TEXT, updated_at_ms INTEGER)"
            )
            bconn.execute(
                "INSERT INTO local_runtime_assignment_tasks VALUES ('mvs_sub_task_1', 'mvs_bunny_root', 'running', 550)"
            )
            bconn.commit()
            bconn.close()

            rconn = sqlite3.connect(root / "v2" / "sqlite" / "runtime-state.sqlite")
            rconn.execute(
                "CREATE TABLE local_runtime_sessions "
                "(session_id TEXT, agent_name TEXT, session_type TEXT, status TEXT, archived INTEGER, updated_at_ms INTEGER)"
            )
            rconn.execute(
                "INSERT INTO local_runtime_sessions VALUES ('mvs_bunny_root', 'bunny', 'root', 'idle', 0, 500)"
            )
            rconn.execute(
                "CREATE TABLE local_runtime_session_locks (session_id TEXT, expires_at_ms INTEGER)"
            )
            rconn.execute(
                "CREATE TABLE local_runtime_message_rows "
                "(session_id TEXT, role TEXT, data_json TEXT, created_at_ms INTEGER)"
            )
            rconn.execute(
                "INSERT INTO local_runtime_message_rows VALUES (?, 'user', ?, 510)",
                (
                    "mvs_bunny_root",
                    json.dumps(
                        {"displayContent": "● [AI Passport 语音直传]", "attachments": [{"mimeType": "audio/wav"}]},
                        ensure_ascii=False,
                    ),
                ),
            )
            # Internal <task-report> / source='communication' user row MUST be filtered out!
            rconn.execute(
                "INSERT INTO local_runtime_message_rows VALUES (?, 'user', ?, 550)",
                (
                    "mvs_bunny_root",
                    json.dumps(
                        {"source": "communication", "msg_content": "<task-report>\n任务：京沪晚间航班清单\n</task-report>"},
                        ensure_ascii=False,
                    ),
                ),
            )
            long_reply = "漕河泾附近好吃的推荐清单：\n" + "\n".join(
                f"{i}. 招牌煲仔饭与蟹粉生煎老字号门店推荐，热乎好吃不踩雷。" for i in range(1, 22)
            )
            rconn.execute(
                "INSERT INTO local_runtime_message_rows VALUES (?, 'assistant', ?, 600)",
                ("mvs_bunny_root", json.dumps({"msg_content": long_reply + " 🎉"}, ensure_ascii=False)),
            )
            rconn.execute(
                "CREATE TABLE questionnaire_requests "
                "(request_id TEXT, session_id TEXT, agent_name TEXT, request_json TEXT, status TEXT, created_at INTEGER)"
            )
            ask_payload = {
                "schemaVersion": 2,
                "id": "ask_feishu_xiaochen",
                "steps": [
                    {
                        "id": "q1_confirm",
                        "header": "飞书发送确认",
                        "question": "要用你的飞书账号给「小宸」发消息：这是我用 AI Passport 发来的。确认发送吗？",
                        "selectionMode": "single",
                        "options": [
                            {"id": "opt_send", "label": "确认发送这条消息"},
                            {"id": "opt_hold", "label": "先不发，我再想想"},
                        ],
                    }
                ],
            }
            # Even if ask_user originates from a delegated task session ('mvs_sub_task_1'), Bridge picks it up!
            rconn.execute(
                "INSERT INTO questionnaire_requests VALUES (?, ?, ?, ?, 'pending', 610)",
                ("ask_feishu_xiaochen", "mvs_sub_task_1", "mavis", json.dumps(ask_payload, ensure_ascii=False)),
            )
            rconn.commit()
            rconn.close()

            st = protocol.BridgeState(data_dir=root)
            st.refresh_from_local_bunny()
            self.assertEqual(len(st.messages), 2)
            for m in st.messages:
                self.assertNotIn("<task-report>", m["text"])
            # Non-BMP 🎉 emoji must be stripped cleanly & long reply preserved (>500 chars)
            self.assertNotIn("🎉", st.messages[1]["text"])
            self.assertGreater(len(st.messages[1]["text"]), 500)
            hb_long = st.to_heartbeat_dict()
            self.assertGreater(len(hb_long["reply"]), 500)
            self.assertLess(len(protocol.encode_json_line(hb_long)), 4096)
            self.assertIsNotNone(st.active_question)

            # Test live streaming chunk overlay + wire line length safety (< 4096 bytes)
            st.set_stream_chunk("正在实时流式输出第一句，接着输出第二句...", streaming=True)
            hb = st.to_heartbeat_dict()
            self.assertTrue(hb["streaming"])
            self.assertEqual(hb["ask"]["id"], "ask_feishu_xiaochen")
            self.assertEqual(len(hb["ask"]["opts"]), 2)
            wire_bytes = protocol.encode_json_line(hb)
            self.assertLess(len(wire_bytes), 4096)

            st.clear_question("ask_feishu_xiaochen")
            st.clear_stream()
            hb2 = st.to_heartbeat_dict()
            self.assertFalse(hb2["streaming"])
            self.assertNotIn("ask", hb2)


if __name__ == "__main__":
    unittest.main()
