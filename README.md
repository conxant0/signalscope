# Signalscope

Signalscope is a real-life hide and seek project for CMSC 137. A C server takes position updates and game messages from phones, a Python relay passes those messages to the browser, and the page shows a short radar when the seeker pings.

## Folder layout

- `server/` — C server. One UDP socket for position packets (id, seq, lat, lon, about once a second). One TCP socket for join, ping, caught, and round start/end.
- `relay/` — Python WebSocket relay. It forwards messages between the browser and the C server.
- `client/` — One HTML page. It reads GPS and draws a north-up radar for 3 seconds when the seeker pings.

## How to build and run

### Server

The server uses POSIX sockets. It builds on Linux, Mac, or WSL, not plain Windows.

```
cd server
make
```

That writes `server/signalscope-server`. `make clean` removes the binary and object files.

#### Running the server

```
cd server
make
./signalscope-server        # uses port 5137
./signalscope-server 6000   # or give it a port
```

To try it, open two or three more terminals and connect with `nc`:

```
nc localhost 5137
JOIN alice hunter
```

You get back `JOINED <id>`. Then every terminal gets the new list: a `PLAYERS <count>` line, then `<id> <name> <role>` for each player.

- The role is `hunter` or `hider`. A name is 1 to 16 letters, digits, `_` or `-`.
- There can be 8 players and 1 hunter. After that you get `ERROR game_full` or `ERROR hunter_taken`.
- A bad line gets `ERROR invalid_message`. Joining twice gets `ERROR already_joined`. A line over 128 characters gets you disconnected.
- This text format is only for now, until SIG-4 is done. It all lives in `server/protocol.c`.
- If you close `nc`, you stay on the list until the server restarts. Handling that is SIG-18.

### Relay

Python 3.10+.

```
cd relay
pip install -r requirements.txt
python relay.py
```

### Client

Open the page over HTTPS with a Cloudflared Quick Tunnel. No account or domain required.

Requirements:
- Python 3.10+ and [cloudflared](https://developers.cloudflare.com/tunnel/downloads/).
- Internet access on the laptop and phone. They do not need the same Wi-Fi.

Open two terminals in the repository root. On WSL, run both commands in WSL.

Terminal 1 — serve only `client/`:

```sh
python3 -m http.server 8080 --bind 127.0.0.1 --directory client
```

Terminal 2 — start the tunnel after the HTTP server starts:

```sh
cloudflared tunnel --url http://127.0.0.1:8080
```

Open the generated `https://…trycloudflare.com` URL on the phone.
Check that no certificate warning appears. The current page is blank, titled `Signalscope`.

The relay needs its own HTTPS tunnel too. An HTTPS page can't open a plain `ws://` connection. Start a second tunnel to the relay port:

```sh
cloudflared tunnel --url http://127.0.0.1:<relay port>
```

Have the client connect to that URL with `wss://` instead of `https://`.

Quick Tunnel URLs change every time cloudflared restarts. After each restart, update the relay URL the client uses.

### Sensor test page

`client/sensors.html` checks that a phone's GPS and compass work. It doesn't talk to the relay or server.

1. Start the HTTP server and tunnel as above.
2. On the phone, open `https://…trycloudflare.com/sensors.html`.
3. Tap **Start GPS + compass** and allow location (and motion on iPhone).
4. Go outside for a real GPS fix. Accuracy under ~15 m is good for the game.

The page shows latitude, longitude, accuracy, update count, compass heading, and the browser's user agent. If the compass shows "only relative heading", that phone can't give a north-based heading.

## Message formats

TODO: SIG-4.

## Workflow

One branch per Jira card. Open a pull request into `main`. Get a teammate to look it over (if possible). A card is done when the pull request is merged.
