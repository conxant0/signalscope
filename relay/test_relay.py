# Tests for relay.py. A small TCP server and UDP socket stand in for the
# C server, so these run without building it.
#
# Run from relay/:  python -m unittest -v

import asyncio
import socket
import unittest

import websockets

import relay


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class RelayTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.server_port = free_port()
        self.ws_port = free_port()

        # Fake server, TCP side: hands each new connection to the test.
        self.connected = asyncio.Queue()
        self.writers = []

        async def on_connect(reader, writer):
            self.writers.append(writer)
            await self.connected.put((reader, writer))

        self.tcp = await asyncio.start_server(on_connect, "127.0.0.1", self.server_port)

        # Fake server, UDP side, on the same port number.
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("127.0.0.1", self.server_port))
        self.udp.settimeout(1)

        self.relay = asyncio.create_task(relay.main(self.ws_port, self.server_port))
        await asyncio.sleep(0.1)

    async def asyncTearDown(self):
        self.relay.cancel()
        await asyncio.gather(self.relay, return_exceptions=True)
        for writer in self.writers:
            writer.close()
        self.tcp.close()
        await self.tcp.wait_closed()
        self.udp.close()

    async def open_browser(self):
        ws = await websockets.connect(f"ws://127.0.0.1:{self.ws_port}")
        reader, writer = await asyncio.wait_for(self.connected.get(), 1)
        return ws, reader, writer

    async def recv_udp(self):
        data, _ = await asyncio.to_thread(self.udp.recvfrom, 1024)
        return data

    async def test_lines_pass_through_both_ways(self):
        ws, reader, writer = await self.open_browser()

        # SIG-4 requests from the browser reach the server unchanged.
        for request in ("JOIN Alex", "START", "SONAR", "CAUGHT"):
            await ws.send(request)
            self.assertEqual(await asyncio.wait_for(reader.readline(), 1), (request + "\n").encode())

        # TCP can split a line. The browser still gets whole lines.
        writer.write(b"JOINED 1\nROUND_START 600 2 14.5995 ")
        await writer.drain()
        await asyncio.sleep(0.05)
        writer.write(b"120.9842 100\nSONAR 25.4 yes\n")
        await writer.drain()

        got = [await asyncio.wait_for(ws.recv(), 1) for _ in range(3)]
        self.assertEqual(got, ["JOINED 1\n", "ROUND_START 600 2 14.5995 120.9842 100\n",
                               "SONAR 25.4 yes\n"])
        await ws.close()

    async def test_invalid_websocket_messages_never_reach_server(self):
        ws, reader, writer = await self.open_browser()
        for message in ("START\nSONAR", b"START", "START\n\n", "", "  "):
            with self.subTest(message=message):
                await ws.send(message)
                self.assertEqual(await asyncio.wait_for(ws.recv(), 1), "ERROR invalid_message\n")

        # A valid request still works and is the first line the server sees.
        await ws.send("JOIN Alex\n")
        self.assertEqual(await asyncio.wait_for(reader.readline(), 1), b"JOIN Alex\n")
        await ws.close()

    async def test_position_goes_over_udp_with_player_id(self):
        ws, reader, writer = await self.open_browser()

        # No ID yet, so the relay can't say whose position this is. Dropped.
        await ws.send("POS 1 14.5995 120.9842")
        # The relay handles browser messages in order. Once this line reaches
        # the server, the relay has already dropped POS 1.
        await ws.send("JOIN Sam")
        self.assertEqual(await asyncio.wait_for(reader.readline(), 1), b"JOIN Sam\n")

        writer.write(b"JOINED 2\n")
        await writer.drain()
        await asyncio.wait_for(ws.recv(), 1)

        # Hunter position with heading, then hider position without one.
        await ws.send("POS 1 14.5995 120.9842 90")
        self.assertEqual(await self.recv_udp(), b"POS 2 1 14.5995 120.9842 90")
        await ws.send("POS 2 14.5995 120.9842\n")
        self.assertEqual(await self.recv_udp(), b"POS 2 2 14.5995 120.9842")
        await ws.close()

    async def test_closing_browser_closes_server_connection(self):
        ws, reader, writer = await self.open_browser()
        await ws.close()
        self.assertEqual(await asyncio.wait_for(reader.read(), 1), b"")

    async def test_partial_server_line_is_dropped_on_disconnect(self):
        ws, reader, writer = await self.open_browser()
        writer.write(b"JOINED 1\nROUND_START 600")  # second line never finishes
        await writer.drain()
        writer.close()

        self.assertEqual(await asyncio.wait_for(ws.recv(), 1), "JOINED 1\n")
        with self.assertRaises(websockets.ConnectionClosed):
            await asyncio.wait_for(ws.recv(), 1)

    async def test_closing_server_connection_closes_browser(self):
        ws, reader, writer = await self.open_browser()
        writer.close()
        with self.assertRaises(websockets.ConnectionClosed):
            await asyncio.wait_for(ws.recv(), 1)

    async def test_browser_is_told_when_server_is_down(self):
        # Restart the relay pointed at a port where nothing listens.
        self.relay.cancel()
        await asyncio.gather(self.relay, return_exceptions=True)
        self.relay = asyncio.create_task(relay.main(self.ws_port, free_port()))
        await asyncio.sleep(0.1)

        ws = await websockets.connect(f"ws://127.0.0.1:{self.ws_port}")
        with self.assertRaises(websockets.ConnectionClosed) as closed:
            await asyncio.wait_for(ws.recv(), relay.CONNECT_TIMEOUT + 1)
        self.assertIsNotNone(closed.exception.rcvd)
        self.assertEqual(closed.exception.rcvd.code, 1011)


if __name__ == "__main__":
    unittest.main()
