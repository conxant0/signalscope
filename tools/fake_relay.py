# Fake relay for testing the phone page without the real relay or C server.
#
# It pretends to be relay + server: answers JOIN the same way server/protocol.c
# does and prints every POS line it gets. No real game logic.
# Delete this once the real relay (SIG-9) works.
#
# Run:  python tools/fake_relay.py          (listens on port 8765)
#       python tools/fake_relay.py 9000     (or pick a port)

import asyncio
import re
import sys

import websockets

MAX_PLAYERS = 8
NAME_RE = re.compile(r"^[A-Za-z0-9_-]{1,16}$")

players = {}  # websocket -> {"id", "name", "role"}
next_id = 1
sonar_step = 0
FAKE_SONAR = [
    (80, "no"),
    (60, "no"),
    (40, "yes"),
    (25, "yes"),
    (12, "yes"),
    (5, "yes"),
    (15, "no"),
    (35, "no"),
]


def player_list_msg():
    lines = [f"PLAYERS {len(players)}"]
    for p in players.values():
        lines.append(f"{p['id']} {p['name']} {p['role']}")
    return "\n".join(lines) + "\n"


async def send_players_to_all():
    msg = player_list_msg()
    for ws in list(players):
        try:
            await ws.send(msg)
        except websockets.ConnectionClosed:
            pass


async def handle_join(ws, parts):
    global next_id

    if len(parts) != 3 or not NAME_RE.match(parts[1]) or parts[2] not in ("hunter", "hider"):
        await ws.send("ERROR invalid_message\n")
        return
    if ws in players:
        await ws.send("ERROR already_joined\n")
        return
    if len(players) >= MAX_PLAYERS:
        await ws.send("ERROR game_full\n")
        return
    if parts[2] == "hunter" and any(p["role"] == "hunter" for p in players.values()):
        await ws.send("ERROR hunter_taken\n")
        return

    players[ws] = {"id": next_id, "name": parts[1], "role": parts[2]}
    print(f"player {next_id} joined: {parts[1]} ({parts[2]})")
    await ws.send(f"JOINED {next_id}\n")
    next_id += 1
    await send_players_to_all()


async def handler(ws):
    try:
        async for message in ws:
            for line in str(message).splitlines():
                parts = line.split()
                if not parts:
                    continue
                if parts[0] == "JOIN":
                    await handle_join(ws, parts)
                elif parts[0] == "POS":
                    p = players.get(ws)
                    who = f"player {p['id']} {p['name']}" if p else "not joined"
                    print(f"{who}: {line}")
                elif parts[0] == "SONAR":
                    global sonar_step
                    p = players.get(ws)
                    if not p or p["role"] != "hunter":
                        await ws.send("ERROR not_authorized\n")
                        continue
                    dist, facing = FAKE_SONAR[sonar_step % len(FAKE_SONAR)]
                    sonar_step += 1
                    print(f"sonar -> {dist} m, facing={facing}")
                    await ws.send(f"SONAR {dist} {facing}\n")
                else:
                    await ws.send("ERROR invalid_message\n")
    except websockets.ConnectionClosed:
        pass  # phone locked or lost signal without saying bye, that's fine
    finally:
        # unlike the real server for now, drop them from the list right away
        p = players.pop(ws, None)
        if p:
            print(f"player {p['id']} left")
            await send_players_to_all()


async def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
    async with websockets.serve(handler, "127.0.0.1", port):
        print(f"fake relay on ws://127.0.0.1:{port}")
        await asyncio.Future()  # run forever


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        print("stopped")  # Ctrl-C, no need for a scary traceback
