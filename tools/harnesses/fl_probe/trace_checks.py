"""The [expect] checks `trace.formation` and `trace.path`: the NPC ships of the gameplay trace
(`trace = true`) keep the places of a formation and follow a path."""

from __future__ import annotations

import json
import math
from pathlib import Path
from typing import Any

TRACE_KEYS = ("trace.formation", "trace.path")

Point = tuple[float, float, float]


def parse_points(text: str) -> list[Point]:
    """`x y z, x y z, ...`"""
    points = []
    for part in text.split(","):
        numbers = [float(number) for number in part.split()]
        if len(numbers) != 3:
            raise ValueError(f"a point needs three numbers 'x y z': {part.strip()!r}")
        points.append((numbers[0], numbers[1], numbers[2]))
    return points


def parse_trace_check(key: str, value: str) -> tuple[list[float], list[Point]]:
    """The leading numbers and the points: `trace.formation = <tolerance>, <place>, ...` and
    `trace.path = <distance>, <length>, <point>, <point>, ...`."""
    count = 1 if key == "trace.formation" else 2
    parts = value.split(",", count)
    if len(parts) != count + 1:
        raise ValueError(f"{key} needs {count} number(s) and points: {value!r}")
    points = parse_points(parts[count])
    if key == "trace.path" and len(points) < 2:
        raise ValueError(f"{key} needs two points or more: {value!r}")
    return [float(part) for part in parts[:count]], points


def ship_axes(rot: list[float]) -> list[Point]:
    """The right, up and back axes of a ship from the pitch, yaw and roll of the trace in degrees."""
    pitch, yaw, roll = (math.radians(angle) for angle in rot)
    sx, cx, sy, cy, sz, cz = (math.sin(pitch), math.cos(pitch), math.sin(yaw), math.cos(yaw),
                              math.sin(roll), math.cos(roll))
    return [(cz * cy, sz * cy, -sy),
            (cz * sy * sx - sz * cx, sz * sy * sx + cz * cx, cy * sx),
            (cz * sy * cx + sz * sx, sz * sy * cx - cz * sx, cy * cx)]


def distance_to_path(point: Point, path: list[Point]) -> float:
    best = math.inf
    for start, end in zip(path, path[1:]):
        line = [e - s for s, e in zip(start, end)]
        length_squared = sum(d * d for d in line) or 1.0
        along = sum((p - s) * d for p, s, d in zip(point, start, line)) / length_squared
        along = min(1.0, max(0.0, along))
        best = min(best, math.dist(point, [s + along * d for s, d in zip(start, line)]))
    return best


def npc_states(trace_file: Path) -> list[list[dict[str, Any]]]:
    """Per `state` line of the trace the ships besides the player's."""
    states: list[list[dict[str, Any]]] = []
    player = 0
    if not trace_file.is_file():
        return states
    with trace_file.open(encoding="utf-8") as lines:
        for line in lines:
            event = json.loads(line)
            if event.get("event") == "player":
                player = event.get("ship") or player
            elif event.get("event") == "state":
                states.append([ship for ship in event["objs"] if ship["id"] != player])
    return states


def formation_error(leader: dict[str, Any], others: list[dict[str, Any]], places: list[Point]) -> float:
    """The largest distance between a place behind the leader and the ship nearest to it."""
    axes = ship_axes(leader["rot"])
    worst = 0.0
    for place in places:
        target = [leader["pos"][i] + sum(place[a] * axes[a][i] for a in range(3)) for i in range(3)]
        worst = max(worst, min((math.dist(target, ship["pos"]) for ship in others), default=math.inf))
    return worst


def check_formation(states: list[list[dict[str, Any]]], tolerance: float, places: list[Point]) -> tuple[bool, str]:
    """Whether some ship has another one at every place, the leader's own place left out."""
    best = min((formation_error(leader, [ship for ship in ships if ship is not leader], places)
                for ships in states for leader in ships), default=math.inf)
    return best <= tolerance, f"{best:.1f} m off at best" if best < math.inf else "no NPC ships"


def check_path(states: list[list[dict[str, Any]]], distance: float, length: float,
               path: list[Point]) -> tuple[bool, str]:
    """Whether every NPC ship stays within `distance` of the path and one flies `length` metres."""
    farthest = max((distance_to_path(ship["pos"], path) for ships in states for ship in ships), default=0.0)
    tracks: dict[int, list[Point]] = {}
    for ships in states:
        for ship in ships:
            tracks.setdefault(ship["id"], []).append(ship["pos"])
    flown = max((sum(math.dist(a, b) for a, b in zip(track, track[1:])) for track in tracks.values()), default=0.0)
    return farthest <= distance and flown >= length, f"{farthest:.0f} m from the path at most, {flown:.0f} m flown"


def check_trace(trace_file: Path, checks: list[tuple[str, str]]) -> list[dict[str, Any]]:
    results: list[dict[str, Any]] = []
    states = npc_states(trace_file) if checks else []
    for key, value in checks:
        numbers, points = parse_trace_check(key, value)
        ok, observed = (check_formation(states, *numbers, points) if key == "trace.formation"
                        else check_path(states, *numbers, points))
        results.append({"key": key, "expected": value, "observed": observed, "ok": ok})
    return results
