# WebSocket relay between the browser and the C server. No game logic.
#
# Follows the SIG-4 text protocol. Each browser gets its own TCP connection
# to the server, so the server knows who sent what. Each WebSocket text
# message is one line (final newline optional). Anything else gets
# ERROR invalid_message and never reaches the server. Lines pass through
# unchanged both ways, except positions. Those go to the server over UDP
# with the player's ID in front, without a newline:
#   browser -> relay:  POS <seq> <lat> <lon> [heading]
#   relay -> server:   POS <id> <seq> <lat> <lon> [heading]
# The ID comes from the server's JOINED <id> reply. Positions sent before
# that are dropped.
#
# Run: python relay.py [ws_port] [server_port]   (defaults 8765 and 5137)

import asyncio
import socket
import sys

import websockets

SERVER_HOST = "127.0.0.1"
CONNECT_TIMEOUT = 3  # seconds to reach the C server before giving up


async def handle(ws, server_port, udp):
    try:
        reader, writer = await asyncio.wait_for(
            asyncio.open_connection(SERVER_HOST, server_port), CONNECT_TIMEOUT)
    except (OSError, asyncio.TimeoutError):
        await ws.close(1011, "C server is not running")
        return

    player_id = None

    async def browser_to_server():
        async for message in ws:
            # SIG-4: one text line per WebSocket message, final newline optional.
            line = message[:-1] if isinstance(message, str) and message.endswith("\n") else message
            if not isinstance(line, str) or not line.strip() or "\n" in line:
                await ws.send("ERROR invalid_message\n")
                continue
            parts = line.split()
            if parts[0] == "POS":
                if player_id is not None:
                    packet = " ".join(["POS", player_id] + parts[1:])
                    udp.sendto(packet.encode(), (SERVER_HOST, server_port))
            else:
                writer.write((line + "\n").encode())
                await writer.drain()

    async def server_to_browser():
        nonlocal player_id
        # readline waits for a whole line, so the browser never gets half of one.
        while line := await reader.readline():
            if not line.endswith(b"\n"):
                break  # server closed in the middle of a line, drop the piece
            text = line.decode(errors="replace")
            parts = text.split()
            if len(parts) == 2 and parts[0] == "JOINED":
                player_id = parts[1]
            await ws.send(text)

    # When either side closes, close the other one too.
    tasks = [asyncio.create_task(browser_to_server()),
             asyncio.create_task(server_to_browser())]
    try:
        await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
    finally:
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)
        writer.close()
        await ws.close()


async def main(ws_port=8765, server_port=5137):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
        async with websockets.serve(lambda ws: handle(ws, server_port, udp),
                                    "127.0.0.1", ws_port):
            print(f"relay on ws://127.0.0.1:{ws_port}, server on port {server_port}")
            await asyncio.Future()  # run forever


if __name__ == "__main__":
    ports = [int(arg) for arg in sys.argv[1:3]]
    try:
        asyncio.run(main(*ports))
    except KeyboardInterrupt:
        print("stopped")
