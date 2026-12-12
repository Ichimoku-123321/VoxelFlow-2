"""VoxelFlow 8D-3 Pure-Stdlib Python SDK (AF_UNIX /tmp/voxelflow.sock)."""

from __future__ import annotations

import os
import socket
from contextlib import contextmanager
from typing import Iterator, List, Optional, Tuple


DEFAULT_SOCK_PATH = "/tmp/voxelflow.sock"


class VFClient:
    """Synchronous line-oriented client for VoxelFlow's AF_UNIX command server."""

    def __init__(self, sock_path: Optional[str] = None, timeout: float = 5.0) -> None:
        self.sock_path = sock_path or os.environ.get("VOXELFLOW_SOCK") or DEFAULT_SOCK_PATH
        self.timeout = timeout
        self._sock: Optional[socket.socket] = None
        self._rfile = None
        self._batch_buf: Optional[List[str]] = None

    def connect(self) -> "VFClient":
        if self._sock is not None:
            return self
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.settimeout(self.timeout)
        s.connect(self.sock_path)
        self._sock = s
        self._rfile = s.makefile("r", encoding="utf-8", newline="\n")
        return self

    def close(self) -> None:
        if self._rfile is not None:
            try:
                self._rfile.close()
            except OSError:
                pass
            self._rfile = None
        if self._sock is not None:
            try:
                self._sock.close()
            except OSError:
                pass
            self._sock = None

    def __enter__(self) -> "VFClient":
        return self.connect()

    def __exit__(self, exc_type, exc, tb) -> None:
        self.close()

    def cmd(self, line: str) -> str:
        """Send a single command line and return the server's reply line."""
        clean = line.strip()
        if not clean:
            return ""
        if self._batch_buf is not None:
            self._batch_buf.append(clean)
            return "QUEUED"
        if self._sock is None:
            self.connect()
        assert self._sock is not None and self._rfile is not None
        self._sock.sendall((clean + "\n").encode("utf-8"))
        resp = self._rfile.readline()
        return resp.rstrip("\r\n")

    @contextmanager
    def batch(self) -> Iterator[List[str]]:
        """Buffer commands and transmit them in one syscall, returning all replies."""
        if self._sock is None:
            self.connect()
        assert self._sock is not None and self._rfile is not None
        buf: List[str] = []
        replies: List[str] = []
        prev = self._batch_buf
        self._batch_buf = buf
        try:
            yield replies
        finally:
            self._batch_buf = prev
        if buf:
            payload = ("\n".join(buf) + "\n").encode("utf-8")
            self._sock.sendall(payload)
            for _ in buf:
                line = self._rfile.readline()
                if not line:
                    break
                replies.append(line.rstrip("\r\n"))

    # --- Convenience wrappers ---

    def set(self, x, y, z, block: str, meta: Optional[int] = None) -> str:
        if meta is None:
            return self.cmd(f"set {x} {y} {z} {block}")
        return self.cmd(f"set {x} {y} {z} {block} {meta}")

    def box(self, x0, y0, z0, x1, y1, z1, block: str) -> str:
        return self.cmd(f"box {x0} {y0} {z0} {x1} {y1} {z1} {block}")

    def boxh(self, x0, y0, z0, x1, y1, z1, block: str) -> str:
        return self.cmd(f"boxh {x0} {y0} {z0} {x1} {y1} {z1} {block}")

    def clear(self, x0, y0, z0, x1, y1, z1) -> str:
        return self.cmd(f"clear {x0} {y0} {z0} {x1} {y1} {z1}")

    def tp(self, x, y, z, yaw: Optional[float] = None, pitch: Optional[float] = None) -> str:
        if yaw is not None and pitch is not None:
            return self.cmd(f"tp {x} {y} {z} {yaw} {pitch}")
        return self.cmd(f"tp {x} {y} {z}")

    def tick(self, n: int = 1) -> str:
        return self.cmd(f"tick {int(n)}")

    def pos(self) -> Tuple[float, float, float]:
        reply = self.cmd("pos")
        parts = reply.split()
        if len(parts) >= 4 and parts[0] == "POS":
            return (float(parts[1]), float(parts[2]), float(parts[3]))
        raise RuntimeError(f"Unexpected pos reply: {reply!r}")

    def hit(self) -> str:
        return self.cmd("hit")

    def get(self, x, y, z) -> str:
        return self.cmd(f"get {x} {y} {z}")

    def body_detach(self, x, y, z) -> int:
        reply = self.cmd(f"body_detach {x} {y} {z}")
        for tok in reply.split():
            if tok.startswith("body_id="):
                return int(tok.split("=", 1)[1])
        return 0

    def body_drydock(self, bid: int, on: bool) -> str:
        return self.cmd(f"body_drydock {int(bid)} {1 if on else 0}")

    def body_list(self) -> str:
        return self.cmd("body list")
