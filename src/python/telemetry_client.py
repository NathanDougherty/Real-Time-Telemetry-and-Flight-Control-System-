"""Low-level TCP client that yields parsed telemetry dicts."""

import json
import socket
import threading
import time
from collections import deque
from typing import Callable, Optional


class TelemetryClient:
    def __init__(self, host: str = "127.0.0.1", port: int = 9000,
                 maxlen: int = 500):
        self.host    = host
        self.port    = port
        self._buf    = b""
        self._sock: Optional[socket.socket] = None
        self._thread: Optional[threading.Thread] = None
        self._running = threading.Event()
        self.history: deque[dict] = deque(maxlen=maxlen)
        self._callbacks: list[Callable[[dict], None]] = []
        self.latest: Optional[dict] = None
        self.latest_latency_ms: float = 0.0   # measured at recv time
        self.connected = False

    def on_packet(self, cb: Callable[[dict], None]):
        self._callbacks.append(cb)

    def connect(self):
        self._sock = socket.create_connection((self.host, self.port), timeout=5)
        self._sock.settimeout(0.5)
        self.connected = True
        self._running.set()
        self._thread = threading.Thread(target=self._recv_loop, daemon=True)
        self._thread.start()

    def disconnect(self):
        self._running.clear()
        if self._sock:
            try: self._sock.close()
            except Exception: pass
        self.connected = False

    def _recv_loop(self):
        while self._running.is_set():
            try:
                chunk = self._sock.recv(4096)
                if not chunk:
                    break
                self._buf += chunk
                while b"\n" in self._buf:
                    line, self._buf = self._buf.split(b"\n", 1)
                    line = line.strip()
                    if not line:
                        continue
                    try:
                        recv_ms = time.time() * 1000
                        data = json.loads(line)
                        self.latest_latency_ms = recv_ms - data.get("ts_ms", recv_ms)
                        self.latest = data
                        self.history.append(data)
                        for cb in self._callbacks:
                            cb(data)
                    except json.JSONDecodeError:
                        pass
            except (socket.timeout, OSError):
                pass
