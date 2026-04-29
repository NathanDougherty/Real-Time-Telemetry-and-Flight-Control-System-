#!/usr/bin/env python3
"""
Replay Engine — reads a flight log (.ndjson) and re-streams it at the
original inter-packet timing (or at a custom speed multiplier).

Usage:
    python replay_engine.py logs/flight_<timestamp>.ndjson [--speed 2.0]
    python replay_engine.py logs/flight_<timestamp>.ndjson --list
"""

import argparse
import json
import pathlib
import sys
import time
import socket
import threading
from typing import Optional

from rich.console import Console
from rich.table import Table
from rich import box


# ── Replay server (re-broadcasts log over TCP on port 9001) ──────────────────

class ReplayServer:
    def __init__(self, port: int = 9001):
        self.port      = port
        self._clients: list[socket.socket] = []
        self._mu       = threading.Lock()
        self._srv      = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self._srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self._srv.bind(("0.0.0.0", port))
        self._srv.listen(8)
        self._srv.settimeout(0.5)
        threading.Thread(target=self._accept, daemon=True).start()

    def _accept(self):
        while True:
            try:
                c, _ = self._srv.accept()
                with self._mu:
                    self._clients.append(c)
            except (socket.timeout, OSError):
                pass

    def broadcast(self, line: str):
        dead = []
        with self._mu:
            for c in self._clients:
                try:
                    c.sendall(line.encode())
                except OSError:
                    dead.append(c)
            for c in dead:
                self._clients.remove(c)

    def client_count(self) -> int:
        with self._mu:
            return len(self._clients)


# ── summary helper ───────────────────────────────────────────────────────────

def print_summary(packets: list[dict], console: Console):
    if not packets:
        console.print("[red]No packets found.[/red]")
        return

    first = packets[0]
    last  = packets[-1]
    duration = last.get("mission_time", 0) - first.get("mission_time", 0)
    peak_alt  = max(p.get("altitude", 0)     for p in packets)
    peak_vel  = max(p.get("velocity", 0)     for p in packets)
    min_vel   = min(p.get("velocity", 0)     for p in packets)
    peak_accel = max(abs(p.get("acceleration", 0)) for p in packets)
    faults    = [p for p in packets if p.get("fault")]
    states    = []
    prev = ""
    for p in packets:
        s = p.get("state", "")
        if s != prev:
            states.append((p.get("mission_time", 0), s))
            prev = s

    t = Table(title="[bold cyan]Flight Summary[/bold cyan]", box=box.ROUNDED)
    t.add_column("Metric",      style="cyan",  width=24)
    t.add_column("Value",       style="white", justify="right")
    t.add_row("Total packets",   str(len(packets)))
    t.add_row("Mission duration", f"{duration:.1f} s")
    t.add_row("Peak altitude",   f"{peak_alt:,.1f} m")
    t.add_row("Peak velocity",   f"{peak_vel:.1f} m/s")
    t.add_row("Max descent rate",f"{min_vel:.1f} m/s")
    t.add_row("Peak |accel|",    f"{peak_accel:.2f} m/s²  ({peak_accel/9.81:.2f} g)")
    t.add_row("Faults detected", str(len(faults)))
    console.print(t)

    if states:
        st = Table(title="[bold]State Transitions[/bold]", box=box.SIMPLE)
        st.add_column("T+",    style="cyan",  width=10)
        st.add_column("State", style="white")
        for ts, s in states:
            st.add_row(f"{ts:.2f}s", s)
        console.print(st)

    if faults:
        console.print("\n[bold red]Fault Events:[/bold red]")
        for p in faults[:10]:
            console.print(f"  T+{p.get('mission_time',0):.2f}s  {p.get('fault_reason','?')}")


# ── main replay loop ──────────────────────────────────────────────────────────

def replay(path: str, speed: float, serve: bool, console: Console):
    log = pathlib.Path(path)
    if not log.exists():
        console.print(f"[red]File not found: {path}[/red]")
        sys.exit(1)

    packets: list[dict] = []
    with log.open() as f:
        for line in f:
            line = line.strip()
            if line:
                try:
                    packets.append(json.loads(line))
                except json.JSONDecodeError:
                    pass

    if not packets:
        console.print("[red]Log file is empty.[/red]")
        sys.exit(1)

    print_summary(packets, console)

    server: Optional[ReplayServer] = None
    if serve:
        server = ReplayServer()
        console.print(f"\n[bold cyan]Re-broadcasting on port {server.port}[/bold cyan]")
        console.print("[dim]Connect your ground_station.py with --port 9001[/dim]")
        console.print("[dim]Waiting 2s for clients to connect...[/dim]")
        time.sleep(2.0)

    console.print(f"\n[bold green]Replaying {len(packets)} packets at {speed}×...[/bold green]")
    console.print("[dim](Press Ctrl-C to stop)[/dim]\n")

    t0_log  = packets[0].get("mission_time", 0.0)
    t0_wall = time.monotonic()

    for i, pkt in enumerate(packets):
        mission_t = pkt.get("mission_time", 0.0)
        elapsed_log  = mission_t - t0_log
        elapsed_wall = time.monotonic() - t0_wall
        target_wall  = elapsed_log / speed

        sleep_for = target_wall - elapsed_wall
        if sleep_for > 0:
            time.sleep(sleep_for)

        # Re-stamp with current wall time
        pkt["ts_ms"] = int(time.time() * 1000)

        line = json.dumps(pkt) + "\n"
        if server:
            server.broadcast(line)

        # Print progress every 50 packets
        if i % 50 == 0:
            state = pkt.get("state", "?")
            alt   = pkt.get("altitude", 0)
            console.print(
                f"  T+{mission_t:7.2f}s  [{state:<9}]  alt={alt:>8,.1f}m",
                highlight=False,
            )

    console.print("\n[bold green]Replay complete.[/bold green]")


def main():
    parser = argparse.ArgumentParser(description="Flight log replay engine")
    parser.add_argument("log",             help="Path to .ndjson flight log")
    parser.add_argument("--speed", "-s",   type=float, default=1.0,
                        help="Playback speed multiplier (default 1.0)")
    parser.add_argument("--list",  "-l",   action="store_true",
                        help="Print flight summary only, do not replay")
    parser.add_argument("--serve", action="store_true",
                        help="Re-broadcast replay on TCP port 9001")
    args = parser.parse_args()

    console = Console()

    if args.list:
        log = pathlib.Path(args.log)
        packets = []
        with log.open() as f:
            for line in f:
                line = line.strip()
                if line:
                    try: packets.append(json.loads(line))
                    except json.JSONDecodeError: pass
        print_summary(packets, console)
        return

    try:
        replay(args.log, args.speed, args.serve, console)
    except KeyboardInterrupt:
        console.print("\n[yellow]Replay interrupted.[/yellow]")


if __name__ == "__main__":
    main()
