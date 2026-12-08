#!/usr/bin/env python3
"""Local mock Archipelago WebSocket server for Astroneer smoke testing.

Pure Python 3 stdlib (asyncio, hashlib, base64, struct, json) with zero
third-party dependencies. Implements RFC-6455 WebSockets and the core
Archipelago protocol needed by the Astroneer UE4SS client mod.
"""

from __future__ import annotations

import argparse
import asyncio
import base64
import hashlib
import json
import signal
import struct
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Set, Tuple

REPO_ROOT = Path(__file__).resolve().parent.parent
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 38281
INITIAL_TEST_ITEM_ID = 361420202  # +500 Bytes
CLIENT_STATUS_GOAL = 30

# RFC-6455 opcodes
OP_CONT = 0x0
OP_TEXT = 0x1
OP_BIN = 0x2
OP_CLOSE = 0x8
OP_PING = 0x9
OP_PONG = 0xA


# ---------------------------------------------------------------------------
# Game Data Loading (from apworld/astroneer/game_data.py or id_manifest.json)
# ---------------------------------------------------------------------------


@dataclass
class GameCatalog:
    base_item_id: int
    base_location_id: int
    starter_known_assets: List[str]
    planets: List[Dict[str, Any]]
    item_names: Dict[int, str]
    location_names: Dict[int, str]
    all_location_ids: List[int]


def load_game_catalog() -> GameCatalog:
    """Load item/location IDs and slot_data constants from game_data.py or id_manifest.json."""
    # Prefer apworld/astroneer/game_data.py (standalone, zero Archipelago imports)
    try:
        if str(REPO_ROOT) not in sys.path:
            sys.path.insert(0, str(REPO_ROOT))
        from apworld.astroneer import game_data as gd  # type: ignore

        planets = [
            {
                "name": p.name,
                "planet_enum": p.planet_enum,
                "gateway_chambers": p.gateway_chambers,
                "probe_asset": p.probe_asset,
            }
            for p in gd.PLANET_DEFS
        ]
        item_names = {item.code: item.name for item in gd.ITEM_DEFS}
        location_names = {loc.code: loc.name for loc in gd.LOCATION_DEFS}
        all_location_ids = [loc.code for loc in gd.LOCATION_DEFS]
        return GameCatalog(
            base_item_id=gd.BASE_ITEM_ID,
            base_location_id=gd.BASE_LOCATION_ID,
            starter_known_assets=list(gd.STARTER_KNOWN_ASSETS),
            planets=planets,
            item_names=item_names,
            location_names=location_names,
            all_location_ids=all_location_ids,
        )
    except Exception:
        pass

    # Fallback: mod/ue4ss/data/id_manifest.json
    manifest_path = REPO_ROOT / "mod" / "ue4ss" / "data" / "id_manifest.json"
    if manifest_path.is_file():
        raw = json.loads(manifest_path.read_text(encoding="utf-8"))
        planets = [
            {
                "name": p["name"],
                "planet_enum": p["planet_enum"],
                "gateway_chambers": p["gateway_chambers"],
                "probe_asset": p["probe_asset"],
            }
            for p in raw.get("planets", [])
        ]
        item_names = {int(i["id"]): str(i["name"]) for i in raw.get("items", [])}
        location_names = {int(l["id"]): str(l["name"]) for l in raw.get("locations", [])}
        all_location_ids = [int(l["id"]) for l in raw.get("locations", [])]
        return GameCatalog(
            base_item_id=int(raw.get("base_item_id", 361420000)),
            base_location_id=int(raw.get("base_location_id", 361420000)),
            starter_known_assets=list(raw.get("starter_known_assets", [])),
            planets=planets,
            item_names=item_names,
            location_names=location_names,
            all_location_ids=all_location_ids,
        )

    return GameCatalog(
        base_item_id=361420000,
        base_location_id=361420000,
        starter_known_assets=[],
        planets=[],
        item_names={INITIAL_TEST_ITEM_ID: "+500 Bytes"},
        location_names={},
        all_location_ids=[],
    )


# ---------------------------------------------------------------------------
# Minimal RFC-6455 WebSocket Transport
# ---------------------------------------------------------------------------


class WebSocketError(Exception):
    pass


def compute_accept_key(sec_websocket_key: str) -> str:
    digest = hashlib.sha1((sec_websocket_key.strip() + WS_GUID).encode("ascii")).digest()
    return base64.b64encode(digest).decode("ascii")


def encode_ws_frame(opcode: int, payload: bytes, fin: bool = True) -> bytes:
    """Encode an unmasked server-to-client RFC-6455 WebSocket frame."""
    first_byte = (0x80 if fin else 0x00) | (opcode & 0x0F)
    length = len(payload)
    if length < 126:
        header = struct.pack("!BB", first_byte, length)
    elif length < 65536:
        header = struct.pack("!BBH", first_byte, 126, length)
    else:
        header = struct.pack("!BBQ", first_byte, 127, length)
    return header + payload


async def read_ws_frame(reader: asyncio.StreamReader) -> Tuple[bool, int, bytes]:
    """Read a single RFC-6455 frame and return (fin, opcode, payload)."""
    head = await reader.readexactly(2)
    b0, b1 = head[0], head[1]
    fin = bool(b0 & 0x80)
    opcode = b0 & 0x0F
    masked = bool(b1 & 0x80)
    length = b1 & 0x7F

    if length == 126:
        (length,) = struct.unpack("!H", await reader.readexactly(2))
    elif length == 127:
        (length,) = struct.unpack("!Q", await reader.readexactly(8))

    mask_key = await reader.readexactly(4) if masked else b""
    payload = await reader.readexactly(length) if length > 0 else b""

    if masked and payload:
        payload = bytes(b ^ mask_key[i & 3] for i, b in enumerate(payload))

    return fin, opcode, payload


async def perform_ws_handshake(
    reader: asyncio.StreamReader, writer: asyncio.StreamWriter
) -> Dict[str, str]:
    """Read HTTP Upgrade request and send 101 Switching Protocols response."""
    raw_headers = await reader.readuntil(b"\r\n\r\n")
    text = raw_headers.decode("iso-8859-1")
    lines = text.split("\r\n")
    if not lines or not lines[0].startswith("GET "):
        raise WebSocketError(f"Invalid HTTP request line: {lines[0] if lines else ''!r}")

    headers: Dict[str, str] = {}
    for line in lines[1:]:
        if not line:
            continue
        if ":" in line:
            k, v = line.split(":", 1)
            headers[k.strip().lower()] = v.strip()

    ws_key = headers.get("sec-websocket-key")
    if not ws_key:
        writer.write(b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n")
        await writer.drain()
        raise WebSocketError("Missing Sec-WebSocket-Key header")

    accept = compute_accept_key(ws_key)
    response = (
        "HTTP/1.1 101 Switching Protocols\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        f"Sec-WebSocket-Accept: {accept}\r\n"
        "\r\n"
    )
    writer.write(response.encode("ascii"))
    await writer.drain()
    return headers


class WebSocketClient:
    def __init__(
        self,
        client_id: int,
        peer: str,
        reader: asyncio.StreamReader,
        writer: asyncio.StreamWriter,
    ) -> None:
        self.client_id = client_id
        self.peer = peer
        self.reader = reader
        self.writer = writer
        self.slot_name: str = ""
        self.game: str = ""
        self.tags: List[str] = []
        self.connected: bool = False
        self.notify_keys: Set[str] = set()
        self.closed: bool = False
        self._write_lock = asyncio.Lock()

    async def send_packets(self, packets: List[Dict[str, Any]]) -> None:
        if self.closed:
            return
        payload = json.dumps(packets, separators=(",", ":")).encode("utf-8")
        frame = encode_ws_frame(OP_TEXT, payload)
        async with self._write_lock:
            if self.closed:
                return
            self.writer.write(frame)
            await self.writer.drain()

    async def send_pong(self, payload: bytes) -> None:
        if self.closed:
            return
        frame = encode_ws_frame(OP_PONG, payload)
        async with self._write_lock:
            if self.closed:
                return
            self.writer.write(frame)
            await self.writer.drain()

    async def close(self, code: int = 1000, reason: str = "") -> None:
        if self.closed:
            return
        self.closed = True
        try:
            payload = struct.pack("!H", code) + reason.encode("utf-8")
            async with self._write_lock:
                self.writer.write(encode_ws_frame(OP_CLOSE, payload))
                await self.writer.drain()
        except Exception:
            pass
        try:
            self.writer.close()
            await self.writer.wait_closed()
        except Exception:
            pass


# ---------------------------------------------------------------------------
# Archipelago DataStorage Operations
# ---------------------------------------------------------------------------


def apply_storage_operation(current: Any, op: str, val: Any) -> Any:
    """Apply a single Archipelago DataStorage Set operation."""
    if op == "replace":
        return val
    if op == "default":
        return current
    if op == "add":
        if isinstance(current, (int, float)) and isinstance(val, (int, float)):
            return current + val
        if isinstance(current, list) and isinstance(val, list):
            return current + val
        return val
    if op == "mul":
        return current * val
    if op == "pow":
        return current ** val
    if op == "mod":
        return current % val
    if op == "floor":
        return int(current // 1)
    if op == "ceil":
        return int(-(-current // 1))
    if op == "max":
        return max(current, val)
    if op == "min":
        return min(current, val)
    if op == "and":
        return int(current) & int(val)
    if op == "or":
        return int(current) | int(val)
    if op == "xor":
        return int(current) ^ int(val)
    if op == "left_shift":
        return int(current) << int(val)
    if op == "right_shift":
        return int(current) >> int(val)
    if op == "remove" and isinstance(current, list):
        return [x for x in current if x != val]
    if op == "pop" and isinstance(current, dict):
        copy = dict(current)
        copy.pop(val, None)
        return copy
    if op == "update" and isinstance(current, dict) and isinstance(val, dict):
        copy = dict(current)
        copy.update(val)
        return copy
    return current


# ---------------------------------------------------------------------------
# Mock Archipelago Server
# ---------------------------------------------------------------------------


class MockAPServer:
    def __init__(
        self,
        host: str = DEFAULT_HOST,
        port: int = DEFAULT_PORT,
        echo_bounce: bool = False,
        quiet: bool = False,
    ) -> None:
        self.host = host
        self.port = port
        self.echo_bounce = echo_bounce
        self.quiet = quiet
        self.catalog = load_game_catalog()

        self._server: Optional[asyncio.base_events.Server] = None
        self._next_client_id = 1
        self.clients: Dict[int, WebSocketClient] = {}
        self.checked_locations: Set[int] = set()
        self.received_items: List[Dict[str, Any]] = [
            {
                "item": INITIAL_TEST_ITEM_ID,
                "location": -2,
                "player": 1,
                "flags": 0,
            }
        ]
        self.data_storage: Dict[str, Any] = {}
        self.goal_completed: bool = False
        self._stop_event = asyncio.Event()

    def log(self, msg: str) -> None:
        if not self.quiet:
            ts = time.strftime("%H:%M:%S")
            print(f"[{ts}] {msg}", flush=True)

    @property
    def bound_port(self) -> int:
        if self._server and self._server.sockets:
            return int(self._server.sockets[0].getsockname()[1])
        return self.port

    def build_room_info(self) -> Dict[str, Any]:
        return {
            "cmd": "RoomInfo",
            "version": {"major": 0, "minor": 5, "build": 1, "class": "Version"},
            "generator_version": {"major": 0, "minor": 5, "build": 1, "class": "Version"},
            "tags": ["AP"],
            "password": False,
            "permissions": {"release": 0, "collect": 0, "remaining": 0},
            "hint_cost": 10,
            "location_check_points": 1,
            "games": ["Astroneer"],
            "datapackage_checksums": {},
            "seed_name": "smoke-test-seed",
            "time": time.time(),
        }

    def build_slot_data(self) -> Dict[str, Any]:
        return {
            "base_item_id": self.catalog.base_item_id,
            "base_location_id": self.catalog.base_location_id,
            "goal": 0,
            "core_hunt_count": 3,
            "catalog_checks": True,
            "snail_missions": False,
            "rail_missions": False,
            "chronos_missions": False,
            "gateway_chambers_mode": 0,
            "wanderer_probes": False,
            "byte_milestones": False,
            "blueprint_grouping": 0,
            "death_link": True,
            "starter_known_assets": list(self.catalog.starter_known_assets),
            "planets": list(self.catalog.planets),
        }

    async def start(self) -> None:
        self._server = await asyncio.start_server(
            self._handle_tcp_client, self.host, self.port
        )
        self.log(
            f"Mock AP server listening on ws://{self.host}:{self.bound_port} "
            f"({len(self.catalog.item_names)} items, {len(self.catalog.location_names)} locations loaded)"
        )

    async def stop(self) -> None:
        self._stop_event.set()
        for client in list(self.clients.values()):
            await client.close(1001, "Server shutting down")
        self.clients.clear()
        if self._server is not None:
            self._server.close()
            await self._server.wait_closed()
            self._server = None
        self.log("Mock AP server stopped.")

    async def _handle_tcp_client(
        self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter
    ) -> None:
        peer_info = writer.get_extra_info("peername")
        peer = f"{peer_info[0]}:{peer_info[1]}" if peer_info else "unknown"
        cid = self._next_client_id
        self._next_client_id += 1

        try:
            await perform_ws_handshake(reader, writer)
        except Exception as exc:
            self.log(f"[client #{cid} {peer}] WebSocket handshake failed: {exc}")
            try:
                writer.close()
                await writer.wait_closed()
            except Exception:
                pass
            return

        client = WebSocketClient(cid, peer, reader, writer)
        self.clients[cid] = client
        self.log(f"[client #{cid} {peer}] Connected (WebSocket upgraded)")

        try:
            await client.send_packets([self.build_room_info()])
            await self._read_loop(client)
        except (asyncio.IncompleteReadError, ConnectionResetError, BrokenPipeError):
            self.log(f"[client #{cid} {peer}] Disconnected")
        except Exception as exc:
            self.log(f"[client #{cid} {peer}] Error: {exc}")
        finally:
            self.clients.pop(cid, None)
            await client.close()

    async def _read_loop(self, client: WebSocketClient) -> None:
        fragments: List[bytes] = []
        frag_opcode: Optional[int] = None

        while not client.closed:
            fin, opcode, payload = await read_ws_frame(client.reader)

            if opcode == OP_CLOSE:
                self.log(f"[client #{client.client_id}] Received Close frame")
                await client.close(1000, "Normal closure")
                break
            if opcode == OP_PING:
                await client.send_pong(payload)
                continue
            if opcode == OP_PONG:
                continue

            if opcode in (OP_TEXT, OP_BIN):
                if fin:
                    message = payload
                    msg_opcode = opcode
                else:
                    fragments = [payload]
                    frag_opcode = opcode
                    continue
            elif opcode == OP_CONT:
                if frag_opcode is None:
                    continue
                fragments.append(payload)
                if not fin:
                    continue
                message = b"".join(fragments)
                msg_opcode = frag_opcode
                fragments = []
                frag_opcode = None
            else:
                continue

            if msg_opcode == OP_TEXT:
                await self._handle_text_message(client, message.decode("utf-8", errors="replace"))

    async def _handle_text_message(self, client: WebSocketClient, text: str) -> None:
        try:
            packets = json.loads(text)
        except json.JSONDecodeError as exc:
            self.log(f"[client #{client.client_id}] Invalid JSON: {exc}")
            return

        if not isinstance(packets, list):
            self.log(f"[client #{client.client_id}] Ignoring non-list packet payload")
            return

        for pkt in packets:
            if not isinstance(pkt, dict):
                continue
            cmd = pkt.get("cmd", "")
            await self._dispatch_packet(client, cmd, pkt)

    async def _dispatch_packet(
        self, client: WebSocketClient, cmd: str, pkt: Dict[str, Any]
    ) -> None:
        if cmd == "Connect":
            await self._on_connect(client, pkt)
        elif cmd == "ConnectUpdate":
            tags = pkt.get("tags")
            if isinstance(tags, list):
                client.tags = [str(t) for t in tags]
                self.log(f"[client #{client.client_id}] ConnectUpdate tags={client.tags}")
        elif cmd == "LocationChecks":
            await self._on_location_checks(client, pkt)
        elif cmd == "StatusUpdate":
            status = pkt.get("status")
            if status == CLIENT_STATUS_GOAL:
                self.goal_completed = True
                self.log(f"[client #{client.client_id}] GOAL COMPLETED! (status={status})")
            else:
                self.log(f"[client #{client.client_id}] StatusUpdate status={status}")
        elif cmd == "Bounce":
            await self._on_bounce(client, pkt)
        elif cmd == "Get":
            await self._on_get(client, pkt)
        elif cmd == "Set":
            await self._on_set(client, pkt)
        elif cmd == "SetNotify":
            keys = pkt.get("keys", [])
            if isinstance(keys, list):
                for k in keys:
                    if isinstance(k, str):
                        client.notify_keys.add(k)
                self.log(f"[client #{client.client_id}] SetNotify keys={keys}")
        elif cmd == "Sync":
            await client.send_packets(
                [{"cmd": "ReceivedItems", "index": 0, "items": list(self.received_items)}]
            )
            self.log(f"[client #{client.client_id}] Sync -> resent {len(self.received_items)} item(s)")
        else:
            self.log(f"[client #{client.client_id}] Unhandled cmd={cmd!r} pkt={pkt}")

    async def _on_connect(self, client: WebSocketClient, pkt: Dict[str, Any]) -> None:
        slot_name = str(pkt.get("name") or "AstroneerTest")
        game = str(pkt.get("game") or "Astroneer")
        tags = [str(t) for t in pkt.get("tags", [])] if isinstance(pkt.get("tags"), list) else []

        client.slot_name = slot_name
        client.game = game
        client.tags = tags
        client.connected = True

        self.log(
            f"[client #{client.client_id}] Connect slot={slot_name!r} game={game!r} tags={tags}"
        )

        missing = [
            loc_id for loc_id in self.catalog.all_location_ids if loc_id not in self.checked_locations
        ]
        connected_pkt = {
            "cmd": "Connected",
            "team": 0,
            "slot": 1,
            "players": [
                {
                    "team": 0,
                    "slot": 1,
                    "alias": slot_name,
                    "name": slot_name,
                }
            ],
            "missing_locations": missing,
            "checked_locations": sorted(self.checked_locations),
            "slot_data": self.build_slot_data(),
            "slot_info": {
                "1": {
                    "name": slot_name,
                    "game": game,
                    "type": 1,
                    "group_members": [],
                }
            },
            "hint_points": 0,
        }
        welcome_pkt = {
            "cmd": "PrintJSON",
            "data": [
                {
                    "text": f"Connected to Mock Archipelago Server as {slot_name} (Astroneer smoke test).",
                }
            ],
        }
        initial_items_pkt = {
            "cmd": "ReceivedItems",
            "index": 0,
            "items": list(self.received_items),
        }

        await client.send_packets([connected_pkt, welcome_pkt, initial_items_pkt])
        item_label = self.catalog.item_names.get(INITIAL_TEST_ITEM_ID, f"Item #{INITIAL_TEST_ITEM_ID}")
        self.log(
            f"[client #{client.client_id}] Sent Connected + PrintJSON + initial ReceivedItems ({item_label} [{INITIAL_TEST_ITEM_ID}])"
        )

    async def _on_location_checks(self, client: WebSocketClient, pkt: Dict[str, Any]) -> None:
        locations = pkt.get("locations", [])
        if not isinstance(locations, list):
            return

        newly_checked: List[int] = []
        for raw_id in locations:
            try:
                loc_id = int(raw_id)
            except (TypeError, ValueError):
                continue
            name = self.catalog.location_names.get(loc_id, f"Unknown Location #{loc_id}")
            is_new = loc_id not in self.checked_locations
            self.checked_locations.add(loc_id)
            if is_new:
                newly_checked.append(loc_id)
            tag = "NEW" if is_new else "DUP"
            self.log(f"[client #{client.client_id}] LocationCheck [{tag}] {loc_id}: {name}")

        if newly_checked:
            update_pkt = {
                "cmd": "RoomUpdate",
                "checked_locations": newly_checked,
            }
            await self.broadcast_connected([update_pkt])

    async def _on_bounce(self, client: WebSocketClient, pkt: Dict[str, Any]) -> None:
        tags = pkt.get("tags", [])
        games = pkt.get("games", [])
        slots = pkt.get("slots", [])
        data = pkt.get("data", {})
        self.log(
            f"[client #{client.client_id}] Bounce tags={tags} games={games} slots={slots} data={data}"
        )

        bounced: Dict[str, Any] = {"cmd": "Bounced", "data": data}
        if tags:
            bounced["tags"] = tags
        if games:
            bounced["games"] = games
        if slots:
            bounced["slots"] = slots

        for other in list(self.clients.values()):
            if not other.connected:
                continue
            if other.client_id == client.client_id and not self.echo_bounce:
                continue
            if tags and not any(t in other.tags for t in tags):
                continue
            await other.send_packets([bounced])

    async def _on_get(self, client: WebSocketClient, pkt: Dict[str, Any]) -> None:
        keys = pkt.get("keys", [])
        if not isinstance(keys, list):
            return
        result: Dict[str, Any] = {}
        for k in keys:
            if not isinstance(k, str):
                continue
            result[k] = self.data_storage.get(k)
        self.log(f"[client #{client.client_id}] Get keys={keys} -> {result}")
        await client.send_packets([{"cmd": "Retrieved", "keys": result}])

    async def _on_set(self, client: WebSocketClient, pkt: Dict[str, Any]) -> None:
        key = pkt.get("key")
        if not isinstance(key, str) or not key:
            return
        default_val = pkt.get("default", 0)
        want_reply = bool(pkt.get("want_reply", False))
        operations = pkt.get("operations", [])

        original_val = self.data_storage.get(key)
        current = original_val if original_val is not None else default_val

        if isinstance(operations, list):
            for op_obj in operations:
                if not isinstance(op_obj, dict):
                    continue
                op_name = str(op_obj.get("operation", ""))
                op_val = op_obj.get("value")
                current = apply_storage_operation(current, op_name, op_val)

        self.data_storage[key] = current
        self.log(
            f"[client #{client.client_id}] Set key={key!r}: {original_val!r} -> {current!r}"
        )

        reply: Dict[str, Any] = {
            "cmd": "SetReply",
            "key": key,
            "value": current,
            "original_value": original_val,
        }

        recipients: Set[int] = set()
        if want_reply:
            recipients.add(client.client_id)
        for other in self.clients.values():
            if other.connected and key in other.notify_keys:
                recipients.add(other.client_id)

        for cid in recipients:
            target = self.clients.get(cid)
            if target is not None:
                await target.send_packets([reply])

    async def broadcast_connected(self, packets: List[Dict[str, Any]]) -> int:
        sent = 0
        for client in list(self.clients.values()):
            if client.connected and not client.closed:
                await client.send_packets(packets)
                sent += 1
        return sent

    # -----------------------------------------------------------------------
    # Interactive Command Helpers
    # -----------------------------------------------------------------------

    async def cmd_give(self, item_id: int) -> None:
        index = len(self.received_items)
        entry = {
            "item": item_id,
            "location": -2,
            "player": 1,
            "flags": 0,
        }
        self.received_items.append(entry)
        pkt = {"cmd": "ReceivedItems", "index": index, "items": [entry]}
        count = await self.broadcast_connected([pkt])
        name = self.catalog.item_names.get(item_id, f"Item #{item_id}")
        self.log(f"Sent ReceivedItems #{index}: {name} ({item_id}) to {count} client(s)")

    async def cmd_death(self, cause: str = "MockServer triggered DeathLink") -> None:
        pkt = {
            "cmd": "Bounced",
            "tags": ["DeathLink"],
            "data": {
                "time": time.time(),
                "source": "MockServer",
                "cause": cause,
            },
        }
        count = await self.broadcast_connected([pkt])
        self.log(f"Sent DeathLink Bounce (cause={cause!r}) to {count} client(s)")

    def print_status(self) -> None:
        print("=== Mock AP Server Status ===", flush=True)
        print(f"Endpoint:          ws://{self.host}:{self.bound_port}", flush=True)
        print(f"Connected clients: {len(self.clients)}", flush=True)
        for c in self.clients.values():
            print(
                f"  - #{c.client_id} {c.peer} slot={c.slot_name!r} game={c.game!r} "
                f"connected={c.connected} tags={c.tags}",
                flush=True,
            )
        print(f"Checked locations: {len(self.checked_locations)}", flush=True)
        for loc_id in sorted(self.checked_locations):
            name = self.catalog.location_names.get(loc_id, f"Unknown #{loc_id}")
            print(f"  - {loc_id}: {name}", flush=True)
        print(f"Goal completed:    {self.goal_completed}", flush=True)

    async def handle_stdin_line(self, line: str) -> bool:
        """Process one interactive command. Returns False to request shutdown."""
        stripped = line.strip()
        if not stripped:
            return True
        parts = stripped.split()
        cmd = parts[0].lower()

        if cmd in ("quit", "exit", "q"):
            return False
        if cmd == "help":
            print(
                "Commands:\n"
                "  give <item_id>      Send ReceivedItems to connected clients\n"
                "  death [cause]       Send a DeathLink Bounce from MockServer\n"
                "  status              Show connected clients and checked locations\n"
                "  quit                Shut down cleanly",
                flush=True,
            )
            return True
        if cmd == "status":
            self.print_status()
            return True
        if cmd == "give":
            if len(parts) < 2:
                print("Usage: give <item_id>", flush=True)
                return True
            try:
                item_id = int(parts[1])
            except ValueError:
                print(f"Invalid item_id: {parts[1]!r}", flush=True)
                return True
            await self.cmd_give(item_id)
            return True
        if cmd == "death":
            cause = " ".join(parts[1:]) if len(parts) > 1 else "MockServer triggered DeathLink"
            await self.cmd_death(cause)
            return True
        print(f"Unknown command: {cmd!r} (type 'help' for commands)", flush=True)
        return True

    async def run_forever(self) -> None:
        await self.start()
        loop = asyncio.get_running_loop()

        for sig in (signal.SIGINT, signal.SIGTERM):
            try:
                loop.add_signal_handler(sig, self._stop_event.set)
            except NotImplementedError:
                pass

        stdin_task: Optional[asyncio.Task[None]] = None
        if sys.stdin is not None and sys.stdin.isatty():
            stdin_task = asyncio.create_task(self._stdin_loop())

        try:
            await self._stop_event.wait()
        finally:
            if stdin_task is not None and not stdin_task.done():
                stdin_task.cancel()
                try:
                    await stdin_task
                except asyncio.CancelledError:
                    pass
            await self.stop()

    async def _stdin_loop(self) -> None:
        loop = asyncio.get_running_loop()
        reader = asyncio.StreamReader()
        protocol = asyncio.StreamReaderProtocol(reader)
        try:
            await loop.connect_read_pipe(lambda: protocol, sys.stdin)
        except Exception as exc:
            self.log(f"Interactive stdin disabled: {exc}")
            return

        self.log("Interactive commands ready (type 'help' for commands).")
        while not self._stop_event.is_set():
            raw = await reader.readline()
            if not raw:
                break
            keep_running = await self.handle_stdin_line(raw.decode("utf-8", errors="replace"))
            if not keep_running:
                self._stop_event.set()
                break


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Local mock Archipelago WebSocket server for Astroneer smoke testing."
    )
    parser.add_argument(
        "--host",
        default=DEFAULT_HOST,
        help=f"Bind address (default: {DEFAULT_HOST}).",
    )
    parser.add_argument(
        "--port",
        type=int,
        default=DEFAULT_PORT,
        help=f"Bind port (default: {DEFAULT_PORT}).",
    )
    parser.add_argument(
        "--echo-bounce",
        action="store_true",
        help="Echo Bounce packets back to the sending client as well as other clients.",
    )
    return parser.parse_args(argv)


def main(argv: Optional[List[str]] = None) -> int:
    args = parse_args(argv)
    server = MockAPServer(
        host=args.host,
        port=args.port,
        echo_bounce=args.echo_bounce,
    )
    try:
        asyncio.run(server.run_forever())
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
