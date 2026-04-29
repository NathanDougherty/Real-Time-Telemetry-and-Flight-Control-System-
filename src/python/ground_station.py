#!/usr/bin/env python3
"""
Ground Station — real-time telemetry dashboard.

Usage:
    python ground_station.py [--host HOST] [--port PORT]
"""

import argparse
import sys
import time
import math
from collections import deque
from typing import Optional

from rich.console import Console
from rich.layout import Layout
from rich.live import Live
from rich.panel import Panel
from rich.table import Table
from rich.text import Text
from rich.progress import BarColumn, Progress, TextColumn
from rich import box

from telemetry_client import TelemetryClient

# ── colour palette ──────────────────────────────────────────────────────────
STATE_STYLE = {
    "IDLE":      "dim white",
    "IGNITION":  "bold yellow",
    "ASCENT":    "bold green",
    "DESCENT":   "bold cyan",
    "LANDING":   "bold blue",
    "ABORT":     "bold red blink",
}

FUEL_COLORS = [
    (0.6, "green"),
    (0.3, "yellow"),
    (0.0, "red"),
]


def fuel_color(fraction: float) -> str:
    for threshold, color in FUEL_COLORS:
        if fraction >= threshold:
            return color
    return "red"


# ── sparkline helpers ────────────────────────────────────────────────────────
SPARK_CHARS = "▁▂▃▄▅▆▇█"

def sparkline(values: list[float], width: int = 30) -> str:
    if not values:
        return " " * width
    chunk = max(1, len(values) // width)
    sampled = [values[i] for i in range(0, len(values), chunk)][-width:]
    lo, hi = min(sampled), max(sampled)
    span = hi - lo or 1
    chars = [SPARK_CHARS[min(7, int((v - lo) / span * 7))] for v in sampled]
    return "".join(chars).ljust(width)


# ── ASCII rocket ─────────────────────────────────────────────────────────────
ROCKET_IDLE = [
    "   /\\   ",
    "  /  \\  ",
    " / || \\ ",
    "/______\\",
    "  |  |  ",
    "  |__|  ",
]
ROCKET_FIRE = [
    "   /\\   ",
    "  /  \\  ",
    " / || \\ ",
    "/______\\",
    "  |  |  ",
    " [bold red]🔥[/bold red]    [bold red]🔥[/bold red]",
]

def rocket_art(state: str) -> list[str]:
    return ROCKET_FIRE if state in ("IGNITION", "ASCENT") else ROCKET_IDLE


# ── layout builder ───────────────────────────────────────────────────────────
class GroundStation:
    MAX_ALTITUDE = 2_500.0    # expected peak ~1.8-2.5 km
    MAX_FUEL     = 120.0

    def __init__(self, client: TelemetryClient):
        self.client    = client
        self.alt_hist:  deque[float] = deque(maxlen=200)
        self.vel_hist:  deque[float] = deque(maxlen=200)
        self.accel_hist: deque[float] = deque(maxlen=200)
        self.latency_hist: deque[float] = deque(maxlen=60)
        self.fault_log: deque[str]  = deque(maxlen=8)
        self.event_log: deque[str]  = deque(maxlen=20)
        self._last_state = ""
        self._mission_start: Optional[float] = None

    def _record(self, d: dict):
        self.alt_hist.append(d.get("altitude", 0))
        self.vel_hist.append(d.get("velocity", 0))
        self.accel_hist.append(d.get("acceleration", 0))

        # Latency measured at recv time in telemetry_client, not here
        self.latency_hist.append(self.client.latest_latency_ms)

        state = d.get("state", "")
        if state != self._last_state:
            ts = d.get("mission_time", 0)
            self.event_log.append(
                f"[cyan]T+{ts:6.1f}s[/cyan]  [bold]{self._last_state}[/bold] → "
                f"[bold]{state}[/bold]"
            )
            self._last_state = state

        if d.get("fault"):
            reason = d.get("fault_reason", "unknown")
            self.fault_log.append(f"[red]⚠ {reason}[/red]")

        if self._mission_start is None and state not in ("IDLE",):
            self._mission_start = time.time()

    # ── individual panels ────────────────────────────────────────────────────

    def _panel_header(self, d: dict) -> Panel:
        state = d.get("state", "---")
        mt    = d.get("mission_time", 0.0)
        style = STATE_STYLE.get(state, "white")

        lat   = self.client.latest_latency_ms
        lat_c = "green" if lat < 10 else ("yellow" if lat < 50 else "red")

        txt = Text()
        txt.append("  🚀  ROCKET TELEMETRY — GROUND STATION  ", style="bold white on dark_blue")
        txt.append(f"\n  Mission Clock: T+{mt:8.2f}s   ", style="bold")
        txt.append(f"STATE: ", style="bold")
        txt.append(f"{state:<10}", style=style)
        txt.append(f"  Latency: ", style="dim")
        txt.append(f"{lat:5.1f} ms", style=f"bold {lat_c}")
        return Panel(txt, style="dark_blue", padding=(0, 1))

    def _panel_primary(self, d: dict) -> Panel:
        alt  = d.get("altitude",     0.0)
        vel  = d.get("velocity",     0.0)
        acc  = d.get("acceleration", 0.0)
        fuel = d.get("fuel_kg",      0.0)
        thr  = d.get("thrust_n",     0.0)
        mass = d.get("mass_kg",      0.0)

        g_load = abs(acc) / 9.81

        t = Table(box=box.SIMPLE_HEAD, show_header=True, header_style="bold cyan",
                  expand=True)
        t.add_column("Parameter",  style="dim cyan", width=22)
        t.add_column("Value",      style="bold white", justify="right")
        t.add_column("Unit",       style="dim", width=8)
        t.add_column("Trend",      style="green", width=32)

        t.add_row("Altitude",
                  f"{alt:>10,.1f}",
                  "m",
                  f"[green]{sparkline(list(self.alt_hist))}[/green]")
        t.add_row("Velocity",
                  f"{vel:>+10.2f}",
                  "m/s",
                  f"[cyan]{sparkline(list(self.vel_hist))}[/cyan]")
        t.add_row("Acceleration",
                  f"{acc:>+10.2f}",
                  "m/s²",
                  f"[yellow]{sparkline(list(self.accel_hist))}[/yellow]")
        t.add_row("G-Load",       f"{g_load:>10.2f}", "g",  "")
        t.add_row("Thrust",       f"{thr:>10,.0f}",   "N",  "")
        t.add_row("Vehicle Mass", f"{mass:>10.1f}",   "kg", "")

        # Fuel gauge
        fuel_frac = max(0.0, fuel / self.MAX_FUEL)
        bar_len   = 28
        filled    = int(bar_len * fuel_frac)
        bar       = "█" * filled + "░" * (bar_len - filled)
        fc        = fuel_color(fuel_frac)
        t.add_row("Fuel",
                  f"{fuel:>10.1f}",
                  "kg",
                  f"[{fc}]{bar}[/{fc}] {fuel_frac*100:4.0f}%")

        return Panel(t, title="[bold]PRIMARY TELEMETRY[/bold]", border_style="cyan")

    def _panel_sensors(self, d: dict) -> Panel:
        baro = d.get("baro_alt",      0.0)
        imu_a = d.get("imu_accel",   0.0)
        imu_v = d.get("imu_vel",     0.0)
        fp    = d.get("fuel_pressure", 0.0)
        true_alt = d.get("altitude",  0.0)
        diverge = abs(baro - true_alt)

        div_color = "green" if diverge < 10 else ("yellow" if diverge < 25 else "red")

        t = Table(box=box.SIMPLE, show_header=True, header_style="bold magenta",
                  expand=True)
        t.add_column("Sensor",        style="dim magenta", width=22)
        t.add_column("Reading",       style="bold white",  justify="right")
        t.add_column("Unit",          style="dim",          width=8)
        t.add_column("Status",        width=16)

        t.add_row("Barometer (Alt)",
                  f"{baro:>10.1f}", "m",
                  f"[{div_color}]Δ{diverge:.1f}m[/{div_color}]")
        t.add_row("IMU Accel",
                  f"{imu_a:>+10.3f}", "m/s²", "[green]OK[/green]")
        t.add_row("IMU Velocity",
                  f"{imu_v:>+10.3f}", "m/s",  "[green]OK[/green]")
        fp_color = "green" if fp > 50 else ("yellow" if fp > 15 else "red")
        t.add_row("Fuel Pressure",
                  f"{fp:>10.1f}", "bar",
                  f"[{fp_color}]{'OK' if fp > 15 else 'LOW'}[/{fp_color}]")

        return Panel(t, title="[bold]SENSOR SUITE[/bold]", border_style="magenta")

    def _panel_rocket(self, d: dict) -> Panel:
        state = d.get("state", "IDLE")
        alt   = d.get("altitude", 0.0)
        lines = rocket_art(state)

        # Build altitude progress bar (vertical feel)
        frac = min(1.0, alt / self.MAX_ALTITUDE)
        bar_h = 8
        filled = int(bar_h * frac)
        v_bar = "\n".join(
            ["[green]█[/green]" if i < filled else "[dim]░[/dim]"
             for i in range(bar_h - 1, -1, -1)]
        )

        art = "\n".join(lines)
        content = f"{art}\n\n{v_bar}\n\n[dim]{alt:,.0f} m[/dim]"
        style = STATE_STYLE.get(state, "white")
        return Panel(
            Text.from_markup(content),
            title=f"[{style}] {state} [/{style}]",
            border_style=style.split()[0],
            width=18,
        )

    def _panel_events(self) -> Panel:
        lines = list(self.event_log)[-12:] or ["[dim]Waiting for events...[/dim]"]
        return Panel(
            Text.from_markup("\n".join(lines)),
            title="[bold]STATE TRANSITIONS[/bold]",
            border_style="blue",
        )

    def _panel_faults(self, d: dict) -> Panel:
        fault_active = d.get("fault", False)
        if self.fault_log:
            content = "\n".join(list(self.fault_log)[-6:])
        else:
            content = "[dim green]No faults detected[/dim green]"

        border = "red" if fault_active else "green"
        title  = "[bold red]⚠ FAULT MONITOR[/bold red]" if fault_active else "[bold green]FAULT MONITOR[/bold green]"
        return Panel(Text.from_markup(content), title=title, border_style=border)

    def _panel_latency(self) -> Panel:
        lats = list(self.latency_hist)
        if not lats:
            return Panel("[dim]No data[/dim]", title="LATENCY", border_style="dim")
        avg = sum(lats) / len(lats)
        mn  = min(lats)
        mx  = max(lats)
        spark = sparkline(lats, width=36)
        color = "green" if avg < 10 else ("yellow" if avg < 50 else "red")
        content = (
            f"[{color}]{spark}[/{color}]\n"
            f"avg [bold]{avg:.1f}[/bold] ms  "
            f"min [bold]{mn:.1f}[/bold] ms  "
            f"max [bold]{mx:.1f}[/bold] ms"
        )
        return Panel(
            Text.from_markup(content),
            title="[bold]STREAM LATENCY[/bold]",
            border_style=color,
        )

    # ── top-level render ──────────────────────────────────────────────────────

    def render(self, d: dict) -> Layout:
        self._record(d)

        layout = Layout()
        layout.split_column(
            Layout(name="header",  size=5),
            Layout(name="body"),
            Layout(name="footer", size=5),
        )
        layout["body"].split_row(
            Layout(name="left",   ratio=5),
            Layout(name="rocket", ratio=2),
            Layout(name="right",  ratio=4),
        )
        layout["left"].split_column(
            Layout(name="primary"),
            Layout(name="sensors"),
        )
        layout["right"].split_column(
            Layout(name="events"),
            Layout(name="faults"),
        )

        layout["header"].update(self._panel_header(d))
        layout["primary"].update(self._panel_primary(d))
        layout["sensors"].update(self._panel_sensors(d))
        layout["rocket"].update(self._panel_rocket(d))
        layout["events"].update(self._panel_events())
        layout["faults"].update(self._panel_faults(d))
        layout["footer"].update(self._panel_latency())

        return layout


# ── entry point ───────────────────────────────────────────────────────────────

def main():
    parser = argparse.ArgumentParser(description="Rocket Ground Station")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9000)
    args = parser.parse_args()

    console = Console()
    client  = TelemetryClient(args.host, args.port)
    gs      = GroundStation(client)

    console.print(f"[bold cyan]Connecting to {args.host}:{args.port}...[/bold cyan]")
    connected = False
    for attempt in range(8):
        try:
            client.connect()
            connected = True
            break
        except (ConnectionRefusedError, OSError):
            if attempt < 7:
                console.print(f"[yellow]Waiting for server... ({attempt+1}/8)[/yellow]")
                time.sleep(0.8)
    if not connected:
        console.print("[bold red]Could not connect. Start the server first:[/bold red]  [yellow]./build/telemetry_server[/yellow]")
        sys.exit(1)

    console.print("[bold green]Connected! Starting dashboard...[/bold green]")
    time.sleep(0.3)

    dummy = {
        "state": "IDLE", "altitude": 0, "velocity": 0,
        "acceleration": 0, "fuel_kg": 120, "thrust_n": 0,
        "mass_kg": 350, "baro_alt": 0, "imu_accel": 0,
        "imu_vel": 0, "fuel_pressure": 280, "fault": False,
        "fault_reason": "", "mission_time": 0, "ts_ms": time.time() * 1000,
    }

    with Live(gs.render(dummy), console=console, refresh_per_second=20,
              screen=True) as live:
        try:
            while True:
                d = client.latest or dummy
                live.update(gs.render(d))
                time.sleep(0.05)   # 20 Hz UI refresh
        except KeyboardInterrupt:
            pass

    client.disconnect()
    console.print("[bold]Ground station shutdown.[/bold]")


if __name__ == "__main__":
    main()
