#!/usr/bin/env python3
"""Zero-third-party-dependency MCode Hook forwarder.

Reads one MiniMax Code Hook event JSON from stdin and forwards it to the local
mcode-buddy-bridge daemon over 127.0.0.1 TCP. If the bridge is not running or
the user does not press a hardware button before timeout, exits 0 with empty
stdout so MiniMax Code Desktop falls back cleanly without blocking work.
"""

from __future__ import annotations

import argparse
import json
import os
import socket
import sys

try:
    from .protocol import DEFAULT_BRIDGE_HOST, DEFAULT_BRIDGE_PORT, build_permission_hook_output
except ImportError:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from protocol import DEFAULT_BRIDGE_HOST, DEFAULT_BRIDGE_PORT, build_permission_hook_output  # type: ignore


def forward_event(payload: dict, host: str, port: int, timeout_sec: float) -> dict | None:
    req = json.dumps(payload, ensure_ascii=False).encode("utf-8") + b"\n"
    with socket.create_connection((host, port), timeout=1.5) as sock:
        sock.sendall(req)
        sock.settimeout(timeout_sec)
        buf = bytearray()
        while True:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf.extend(chunk)
            if b"\n" in chunk:
                break
    line = bytes(buf).split(b"\n", 1)[0].strip()
    if not line:
        return None
    return json.loads(line.decode("utf-8"))


def main() -> int:
    ap = argparse.ArgumentParser(description="Forward MCode Hook event to MCode Desktop Buddy")
    ap.add_argument("--host", default=os.environ.get("MCODE_BUDDY_HOST", DEFAULT_BRIDGE_HOST))
    ap.add_argument("--port", type=int, default=int(os.environ.get("MCODE_BUDDY_PORT", DEFAULT_BRIDGE_PORT)))
    ap.add_argument("--decision-timeout", type=float, default=11.5,
                    help="Max seconds to wait for hardware OK/DOWN on PermissionRequest (<15s MCode Hook cap)")
    args = ap.parse_args()

    raw = sys.stdin.read().strip()
    if not raw:
        return 0
    try:
        payload = json.loads(raw)
    except json.JSONDecodeError:
        return 0

    is_perm = payload.get("hook_event_name") == "PermissionRequest"
    wait_s = args.decision_timeout if is_perm else 1.5

    try:
        resp = forward_event(payload, args.host, args.port, wait_s)
    except OSError:
        # Bridge daemon not running -> fail-open silently
        return 0

    if is_perm and isinstance(resp, dict):
        decision = resp.get("decision")
        if decision in ("once", "always"):
            print(json.dumps(build_permission_hook_output(True), ensure_ascii=False))
        elif decision == "deny":
            print(json.dumps(build_permission_hook_output(False), ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
