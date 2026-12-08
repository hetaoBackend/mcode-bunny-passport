"""Bunny Direct-Audio + Streaming + ask_user BLE NUS protocol and SQLite reader."""

from __future__ import annotations

import io
import json
import re
import sqlite3
import struct
import time
import wave
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

NUS_SERVICE_UUID = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
NUS_RX_CHAR_UUID = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
NUS_TX_CHAR_UUID = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

DEFAULT_BRIDGE_HOST = "127.0.0.1"
DEFAULT_BRIDGE_PORT = 43921

MD_LINK_RE = re.compile(r"\[([^\]]+)\]\([^)]+\)")
SYS_TAG_RE = re.compile(r"<system-reminder>.*?</system-reminder>", re.S)
QUEST_RESP_RE = re.compile(r"<questionnaire-response\b[^>]*>.*?</questionnaire-response>", re.S)
INTERNAL_BLOCK_RE = re.compile(
    r"<(?:task-report|background-task-finished|cross-session-message|session-notification)\b[^>]*>"
    r"(?:.*?</(?:task-report|background-task-finished|cross-session-message|session-notification)>|.*$)",
    re.S,
)
WAKE_TAG_RE = re.compile(r"<wake\b[^>]*/?>")
HTML_COMMENT_RE = re.compile(r"<!--.*?-->", re.S)

IMA_INDEX_TABLE = (-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8)
IMA_STEP_TABLE = (
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
)


def decode_ima_adpcm(adpcm_bytes: bytes) -> list[int]:
    """Bit-exact IMA-ADPCM 4-bit decoder matching main/mcode_buddy_adpcm.c."""
    predictor = 0
    step_index = 0
    samples: list[int] = []
    for byte_val in adpcm_bytes:
        for nibble in (byte_val & 0x0F, (byte_val >> 4) & 0x0F):
            step = IMA_STEP_TABLE[step_index]
            vpdiff = step >> 3
            if nibble & 4:
                vpdiff += step
            if nibble & 2:
                vpdiff += step >> 1
            if nibble & 1:
                vpdiff += step >> 2
            if nibble & 8:
                predictor -= vpdiff
            else:
                predictor += vpdiff
            if predictor > 32767:
                predictor = 32767
            elif predictor < -32768:
                predictor = -32768
            step_index += IMA_INDEX_TABLE[nibble]
            if step_index < 0:
                step_index = 0
            elif step_index > 88:
                step_index = 88
            samples.append(predictor)
    return samples


def adpcm_to_wav_bytes(adpcm_bytes: bytes, sample_rate: int = 8000) -> bytes:
    samples = decode_ima_adpcm(adpcm_bytes)
    pcm_raw = struct.pack(f"<{len(samples)}h", *samples) if samples else b""
    out = io.BytesIO()
    with wave.open(out, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(pcm_raw)
    return out.getvalue()


def is_internal_user_message(raw_text: str, obj: dict[str, Any]) -> bool:
    """Return True for internal task-reports, wake triggers, or peer-agent messages stored with role='user'."""
    src = str(obj.get("source") or "").strip().lower()
    kind = str(obj.get("kind") or "").strip().lower()
    if src in ("communication", "delegation", "system", "cron", "internal"):
        return True
    if kind in ("undelivered_user", "compaction", "compaction_start", "context_reset"):
        return True
    stripped = (raw_text or "").lstrip()
    for prefix in (
        "<task-report>",
        "<task-report ",
        "<wake",
        "<background-task-finished>",
        "<cross-session-message",
        "<questionnaire-response",
    ):
        if stripped.startswith(prefix):
            return True
    return False


def clean_display_text(raw: str, limit: int = 950) -> str:
    text = SYS_TAG_RE.sub("", raw or "")
    text = QUEST_RESP_RE.sub("", text)
    text = INTERNAL_BLOCK_RE.sub("", text)
    text = WAKE_TAG_RE.sub("", text)
    text = HTML_COMMENT_RE.sub("", text)
    text = MD_LINK_RE.sub(r"\1", text)
    text = text.replace("**", "").replace("\x60", "")
    # Strip supplementary-plane emojis (> U+FFFF) so monochrome BMP LVGL fonts never show tofu boxes
    text = "".join(ch for ch in text if ord(ch) <= 0xFFFF)
    lines = [" ".join(line.lstrip("#>- ").split()) for line in text.splitlines()]
    compact = "\n".join(line for line in lines if line)
    if len(compact) > limit:
        compact = compact[:limit]
    # Also enforce UTF-8 byte ceiling (~2,350 bytes) so full JSON heartbeat always fits < 4,096 B
    encoded = compact.encode("utf-8")
    if len(encoded) > 2350:
        compact = encoded[:2350].decode("utf-8", errors="ignore")
    return compact


def summarize_tool_hint(tool_name: str, tool_input: dict[str, Any] | None) -> str:
    if not isinstance(tool_input, dict):
        return tool_name
    for key in ("command", "description", "path", "file_path", "pattern", "query", "url"):
        val = tool_input.get(key)
        if isinstance(val, str) and val.strip():
            text = " ".join(val.strip().split())
            for marker in ("API_KEY=", "TOKEN=", "SECRET=", "PASSWORD=", "Bearer "):
                if marker in text:
                    text = text.split(marker, 1)[0] + marker + "***"
            return text[:160]
    return tool_name


def build_permission_hook_output(allow: bool, reason: str = "") -> dict[str, Any]:
    decision: dict[str, Any] = {
        "behavior": "allow" if allow else "deny",
    }
    if not allow:
        decision["message"] = reason or "已在 Bunny 硬件端拒绝该操作"
    return {
        "hookSpecificOutput": {
            "hookEventName": "PermissionRequest",
            "decision": decision,
        }
    }


@dataclass
class ActivePrompt:
    prompt_id: str
    tool: str
    hint: str


@dataclass
class ActiveQuestion:
    ask_id: str
    step_id: str
    title: str
    question: str
    options: list[dict[str, str]]
    agent_name: str = "bunny"
    session_id: str = ""
    step_index: int = 0
    total_steps: int = 1

    def to_wire_dict(self) -> dict[str, Any]:
        return {
            "id": self.ask_id[:44],
            "step_id": self.step_id[:32],
            "title": self.title[:40],
            "q": clean_display_text(self.question, limit=250),
            "opts": [
                {
                    "id": str(o.get("id") or f"opt_{idx + 1}")[:32],
                    "label": clean_display_text(str(o.get("label") or f"选项 {idx + 1}"), limit=60),
                }
                for idx, o in enumerate(self.options[:4])
            ],
        }


def parse_questionnaire_request(
    request_id: str,
    raw_request: str | dict[str, Any],
    agent_name: str = "bunny",
    session_id: str = "",
    step_index: int = 0,
) -> ActiveQuestion | None:
    if isinstance(raw_request, str):
        try:
            obj = json.loads(raw_request)
        except json.JSONDecodeError:
            return None
    elif isinstance(raw_request, dict):
        obj = raw_request
    else:
        return None

    steps = obj.get("steps")
    if not isinstance(steps, list) or not steps:
        return None

    idx = max(0, min(step_index, len(steps) - 1))
    step = steps[idx] if isinstance(steps[idx], dict) else None
    if not step:
        return None

    q_text = str(step.get("question") or "").strip()
    raw_opts = step.get("options")
    if not q_text or not isinstance(raw_opts, list) or not raw_opts:
        return None

    opts: list[dict[str, str]] = []
    for i, item in enumerate(raw_opts[:4]):
        if not isinstance(item, dict):
            continue
        lbl = str(item.get("label") or "").strip()
        if not lbl:
            continue
        oid = str(item.get("id") or f"opt_{i + 1}").strip()
        opts.append({"id": oid, "label": lbl})

    if not opts:
        return None

    base_title = str(step.get("header") or obj.get("title") or "请你确认选择").strip()
    title = f"({idx + 1}/{len(steps)}) {base_title}" if len(steps) > 1 else base_title
    return ActiveQuestion(
        ask_id=str(obj.get("id") or request_id),
        step_id=str(step.get("id") or f"step_{idx + 1}"),
        title=title,
        question=q_text,
        options=opts,
        agent_name=agent_name or "bunny",
        session_id=session_id,
        step_index=idx,
        total_steps=len(steps),
    )


@dataclass
class BunnySnapshot:
    bunny_session_id: str | None
    bunny_task_sessions: set[str]
    active_spaces: list[str]
    running_tasks: int
    messages: list[dict[str, str]]
    pending_question: ActiveQuestion | None = None


def read_local_bunny_snapshot(data_dir: Path, ask_step_overrides: dict[str, int] | None = None) -> BunnySnapshot:
    bunny_db = data_dir / "bunny" / "data" / "bunny.sqlite"
    runtime_db = data_dir / "v2" / "sqlite" / "runtime-state.sqlite"

    spaces: list[str] = []
    task_session_ids: set[str] = set()
    bunny_sid: str | None = None
    running_count = 0
    messages: list[dict[str, str]] = []
    pending_question: ActiveQuestion | None = None

    if bunny_db.is_file():
        try:
            conn = sqlite3.connect(f"file:{bunny_db}?mode=ro", uri=True, timeout=1.0)
            for (name,) in conn.execute(
                "SELECT name FROM local_runtime_task_spaces WHERE status='active' "
                "ORDER BY updated_at_ms DESC LIMIT 6"
            ).fetchall():
                if isinstance(name, str) and name.strip():
                    spaces.append(name.strip()[:36])
            for (sid, assigner_sid, _cstate) in conn.execute(
                "SELECT session_id, assigner_session_id, completion_state "
                "FROM local_runtime_assignment_tasks ORDER BY updated_at_ms DESC LIMIT 20"
            ).fetchall():
                if isinstance(sid, str) and sid:
                    task_session_ids.add(sid)
                if bunny_sid is None and isinstance(assigner_sid, str) and assigner_sid:
                    bunny_sid = assigner_sid
            conn.close()
        except sqlite3.Error:
            pass

    if runtime_db.is_file():
        try:
            conn = sqlite3.connect(f"file:{runtime_db}?mode=ro", uri=True, timeout=1.0)
            row = conn.execute(
                "SELECT session_id, status FROM local_runtime_sessions "
                "WHERE agent_name='bunny' AND session_type='root' AND archived=0 "
                "ORDER BY updated_at_ms DESC LIMIT 1"
            ).fetchone()
            if row:
                bunny_sid = str(row[0])
                if str(row[1]) == "running":
                    running_count += 1

            now_ms = int(time.time() * 1000)
            watched_ids = set(task_session_ids)
            if bunny_sid:
                watched_ids.add(bunny_sid)

            try:
                if watched_ids:
                    placeholders = ",".join("?" for _ in watched_ids)
                    leased = conn.execute(
                        f"SELECT count(DISTINCT session_id) FROM local_runtime_session_locks "
                        f"WHERE session_id IN ({placeholders}) AND expires_at_ms > ?",
                        (*watched_ids, now_ms),
                    ).fetchone()
                    if leased and int(leased[0]) > running_count:
                        running_count = int(leased[0])
            except sqlite3.Error:
                pass

            if bunny_sid:
                msg_rows = conn.execute(
                    "SELECT role, data_json FROM local_runtime_message_rows "
                    "WHERE session_id=? AND role IN ('user', 'assistant') "
                    "ORDER BY created_at_ms DESC LIMIT 30",
                    (bunny_sid,),
                ).fetchall()
                collected: list[dict[str, str]] = []
                for role_raw, djson in msg_rows:
                    if not isinstance(djson, str):
                        continue
                    try:
                        obj = json.loads(djson)
                    except json.JSONDecodeError:
                        continue
                    raw_txt = obj.get("displayContent") or obj.get("msg_content") or obj.get("content") or ""
                    if isinstance(raw_txt, list):
                        parts = [str(p.get("text") or "") for p in raw_txt if isinstance(p, dict)]
                        raw_txt = " ".join(parts)
                    raw_str = str(raw_txt)
                    if str(role_raw) == "user" and is_internal_user_message(raw_str, obj):
                        continue
                    cleaned = clean_display_text(raw_str, limit=950)
                    if not cleaned:
                        if str(role_raw) == "user" and obj.get("attachments"):
                            cleaned = "● [AI Passport 语音直传]"
                        else:
                            continue
                    role = "user" if str(role_raw) == "user" else "assistant"
                    if collected and collected[-1]["role"] == role and collected[-1]["text"] == cleaned:
                        continue
                    collected.append({"role": role, "text": cleaned})
                    if len(collected) >= 4:
                        break
                messages = list(reversed(collected))

            # Check pending ask_user questionnaires in Bunny root or delegated task sessions!
            try:
                q_rows = conn.execute(
                    "SELECT request_id, session_id, agent_name, request_json "
                    "FROM questionnaire_requests "
                    "WHERE status IN ('pending', 'open', 'waiting') "
                    "ORDER BY created_at DESC LIMIT 10"
                ).fetchall()
                for req_id, q_sid, q_agent, req_json in q_rows:
                    sid_s = str(q_sid or "")
                    ag_s = str(q_agent or "")
                    if ag_s == "bunny" or (sid_s and sid_s in watched_ids):
                        step_idx = (ask_step_overrides or {}).get(str(req_id), 0)
                        parsed = parse_questionnaire_request(
                            str(req_id), str(req_json or ""), agent_name=ag_s, session_id=sid_s, step_index=step_idx
                        )
                        if parsed is not None:
                            pending_question = parsed
                            break
            except sqlite3.Error:
                pass

            conn.close()
        except sqlite3.Error:
            pass

    return BunnySnapshot(
        bunny_session_id=bunny_sid,
        bunny_task_sessions=task_session_ids,
        active_spaces=spaces,
        running_tasks=running_count,
        messages=messages,
        pending_question=pending_question,
    )


@dataclass
class BridgeState:
    data_dir: Path = field(default_factory=lambda: Path.home() / ".minimax")
    bunny_session_id: str | None = None
    bunny_task_sessions: set[str] = field(default_factory=set)
    spaces: list[str] = field(default_factory=list)
    db_running_tasks: int = 0
    cli_asking_bunny: bool = False
    is_streaming: bool = False
    live_stream_text: str = ""
    pending_user_msg: str = ""
    db_messages: list[dict[str, str]] = field(default_factory=list)
    messages: list[dict[str, str]] = field(default_factory=list)
    active_prompt: ActivePrompt | None = None
    worker_question: ActiveQuestion | None = None
    db_question: ActiveQuestion | None = None
    answered_ask_ids: set[str] = field(default_factory=set)
    ask_step_overrides: dict[str, int] = field(default_factory=dict)
    device_auto_approve: bool = True
    device_lang: str = "zh"
    _prompt_seq: int = 0

    @property
    def active_question(self) -> ActiveQuestion | None:
        if self.worker_question and self.worker_question.ask_id not in self.answered_ask_ids:
            return self.worker_question
        if self.db_question and self.db_question.ask_id not in self.answered_ask_ids:
            return self.db_question
        return None

    def set_stream_chunk(self, text: str, streaming: bool = True) -> None:
        self.live_stream_text = clean_display_text(text, limit=950)
        self.is_streaming = streaming

    def clear_stream(self) -> None:
        self.is_streaming = False
        self.live_stream_text = ""
        self.pending_user_msg = ""
        self.cli_asking_bunny = False

    def set_worker_question(self, ask_dict: dict[str, Any]) -> None:
        ask_id = str(ask_dict.get("id") or "")
        if not ask_id:
            return
        self.answered_ask_ids.discard(ask_id)
        self.worker_question = ActiveQuestion(
            ask_id=ask_id,
            step_id=str(ask_dict.get("step_id") or "step_1"),
            title=str(ask_dict.get("title") or "请你确认选择"),
            question=str(ask_dict.get("q") or ""),
            options=list(ask_dict.get("opts") or []),
            agent_name=str(ask_dict.get("agent_name") or "bunny"),
            session_id=str(ask_dict.get("session_id") or ""),
            step_index=int(ask_dict.get("step_index") or 0),
            total_steps=int(ask_dict.get("total_steps") or 1),
        )

    def clear_question(self, ask_id: str) -> None:
        if ask_id:
            self.answered_ask_ids.add(ask_id)
            self.ask_step_overrides.pop(ask_id, None)
        if self.worker_question and (not ask_id or self.worker_question.ask_id == ask_id):
            self.worker_question = None
        if self.db_question and (not ask_id or self.db_question.ask_id == ask_id):
            self.db_question = None

    def refresh_from_local_bunny(self) -> bool:
        snap = read_local_bunny_snapshot(self.data_dir, self.ask_step_overrides)
        before = json.dumps(self.to_heartbeat_dict(), ensure_ascii=False, sort_keys=True)

        if snap.bunny_session_id:
            self.bunny_session_id = snap.bunny_session_id
        self.bunny_task_sessions = snap.bunny_task_sessions
        self.spaces = snap.active_spaces
        self.db_running_tasks = snap.running_tasks
        if snap.messages:
            self.db_messages = snap.messages
            self.messages = list(snap.messages)[-4:]
        self.db_question = snap.pending_question

        after = json.dumps(self.to_heartbeat_dict(), ensure_ascii=False, sort_keys=True)
        return before != after

    def is_bunny_related_session(self, session_id: str) -> bool:
        if not session_id:
            return False
        if self.bunny_session_id and session_id == self.bunny_session_id:
            return True
        return session_id in self.bunny_task_sessions

    def apply_hook_event(self, payload: dict[str, Any], allow_non_bunny: bool = False) -> str | None:
        sid = str(payload.get("session_id") or "")
        agent_name = str(payload.get("agent_name") or payload.get("agent_type") or "")
        if not allow_non_bunny and agent_name != "bunny" and not self.is_bunny_related_session(sid):
            return None

        event = str(payload.get("hook_event_name") or "")
        tool_name = str(payload.get("tool_name") or "tool")
        tool_input = payload.get("tool_input") if isinstance(payload.get("tool_input"), dict) else {}

        if event == "PermissionRequest":
            self._prompt_seq += 1
            pid = str(payload.get("tool_use_id") or f"bunny_req_{self._prompt_seq}")
            hint = summarize_tool_hint(tool_name, tool_input)
            self.active_prompt = ActivePrompt(prompt_id=pid, tool=tool_name, hint=hint)
            return pid
        if event in ("Stop", "SessionEnd"):
            self.active_prompt = None
        return None

    def clear_prompt(self, prompt_id: str) -> None:
        if self.active_prompt and self.active_prompt.prompt_id == prompt_id:
            self.active_prompt = None

    def to_heartbeat_dict(self) -> dict[str, Any]:
        q = self.active_question
        running = self.db_running_tasks + (1 if (self.cli_asking_bunny or self.is_streaming) else 0)
        waiting = (1 if self.active_prompt else 0) + (1 if q else 0)

        raw_timeline: list[dict[str, str]] = [dict(m) for m in self.messages[-4:]]
        if self.pending_user_msg:
            if not raw_timeline or raw_timeline[-1]["role"] != "user" or raw_timeline[-1]["text"] != self.pending_user_msg:
                raw_timeline.append({"role": "user", "text": self.pending_user_msg})

        if self.live_stream_text:
            if raw_timeline and raw_timeline[-1]["role"] == "assistant" and not self.pending_user_msg:
                raw_timeline[-1] = {"role": "assistant", "text": self.live_stream_text}
            else:
                raw_timeline.append({"role": "assistant", "text": self.live_stream_text})
        elif self.cli_asking_bunny and not q:
            raw_timeline.append(
                {
                    "role": "assistant",
                    "text": "Bunny is thinking..." if self.device_lang == "en" else "Bunny 正在思考并准备回复...",
                }
            )

        raw_timeline = raw_timeline[-4:]
        full_reply = ""
        if raw_timeline and raw_timeline[-1]["role"] == "assistant":
            full_reply = clean_display_text(raw_timeline[-1]["text"], limit=950)

        msgs: list[dict[str, str]] = [
            {"role": m["role"], "text": m["text"][:140]} for m in raw_timeline
        ]

        snap: dict[str, Any] = {
            "spaces_count": len(self.spaces),
            "running": running,
            "waiting": waiting,
            "streaming": bool(self.is_streaming),
            "messages": msgs,
        }
        if full_reply:
            snap["reply"] = full_reply
        if self.active_prompt is not None:
            snap["prompt"] = {
                "id": self.active_prompt.prompt_id,
                "tool": self.active_prompt.tool,
                "hint": self.active_prompt.hint,
            }
        if q is not None:
            snap["ask"] = q.to_wire_dict()
        return snap


def encode_json_line(obj: dict[str, Any]) -> bytes:
    return (json.dumps(obj, ensure_ascii=False) + "\n").encode("utf-8")
