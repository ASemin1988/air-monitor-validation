import json
import time
from dataclasses import dataclass
from typing import Any, Dict

import serial


@dataclass
class Reply:
    ok: bool
    payload: str


class ArduinoDUT:
    """
    Line protocol:
      send:  "PING\\n"
      recv:  "OK PONG"
         or  "OK {...json...}"
         or  "ERR ..."
    """

    def __init__(self, port: str, baud: int = 115200, timeout: float = 2.0):
        self.ser = serial.Serial(port=port, baudrate=baud, timeout=timeout)
        # UNO often resets on open
        time.sleep(1.8)
        self.ser.reset_input_buffer()
        self._handshake()

    def close(self) -> None:
        try:
            self.ser.close()
        except Exception:
            pass

    def _readline_nonempty(self, deadline: float) -> str:
        while time.time() < deadline:
            raw = self.ser.readline()
            if not raw:
                continue
            s = raw.decode("utf-8", errors="replace").strip()
            if s:
                return s
        return ""

    def cmd(self, line: str, overall_timeout: float = 3.0) -> Reply:
        """
        Send a command and return the first OK/ERR line we get.
        """
        deadline = time.time() + overall_timeout

        self.ser.reset_input_buffer()
        self.ser.write((line.strip() + "\n").encode("utf-8"))

        resp = self._readline_nonempty(deadline)
        if not resp:
            return Reply(False, "ERR TIMEOUT")

        if resp.startswith("OK "):
            return Reply(True, resp[3:].strip())

        if resp.startswith("ERR"):
            return Reply(False, resp)

        return Reply(False, f"ERR PROTOCOL unexpected: {resp}")

    def _handshake(self) -> None:
        # After opening COM port, UNO may ignore first commands for a moment.
        for _ in range(8):
            r = self.cmd("PING", overall_timeout=1.0)
            if r.ok:
                return
            time.sleep(0.25)

    def cmd_json(self, line: str, overall_timeout: float = 10.0) -> Dict[str, Any]:
        """
        For commands that return JSON: read lines until we get 'OK { ... }'
        or an ERR. Ignore unrelated OK lines (like PONG).
        """
        self.ser.reset_input_buffer()
        self.ser.write((line.strip() + "\n").encode("utf-8"))

        deadline = time.time() + overall_timeout
        last_unexpected = ""

        while time.time() < deadline:
            raw = self.ser.readline()
            if not raw:
                continue

            s = raw.decode("utf-8", errors="replace").strip()
            if not s:
                continue

            if s.startswith("ERR"):
                raise RuntimeError(s)

            if s.startswith("OK "):
                payload = s[3:].strip()

                # JSON response starts with "{"
                if payload.startswith("{"):
                    try:
                        return json.loads(payload)
                    except json.JSONDecodeError as e:
                        last_unexpected = f"ERR JSON decode: {e} payload={payload!r}"
                        continue

                # other OK lines (e.g., PONG) are ignored
                last_unexpected = f"OK {payload}"
                continue

            last_unexpected = s

        raise RuntimeError(f"ERR TIMEOUT waiting JSON. last={last_unexpected!r}")
