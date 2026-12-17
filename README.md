# Signalscope

Signalscope is a real-life hide and seek project for CMSC 137. Phones send their position to a C server through a Python relay. The hunter's phone beeps faster as it gets closer to the nearest hider, and changes tone when it faces them. Hiders tap "I'm caught" themselves.

## Folder layout

- `server/` — C server. One UDP socket for position packets (id, seq, lat, lon, heading for the hunter, every 2 s). One TCP socket for join, sonar, caught, and round start/end.
- `relay/` — Python WebSocket relay. It forwards messages between the browser and the C server.
- `client/` — One HTML page. It reads GPS and the compass, plays the hunter's sonar beep, and shows the round screens.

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
./signalscope-server 5137 60   # port and round length in seconds (default 600)
```

To try it, open two or three more terminals and connect with `nc`:

```
nc localhost 5137
JOIN alice hunter
```

You get back `JOINED <id>`. Then every terminal gets the new list: a `PLAYERS <count>` line, then `<id> <name> <role>` for each player.

To start a round, type `start` in the server's own terminal. You need a hunter and at least one hider. Everyone gets `ROUND_START <seconds>`.

- A hider types `CAUGHT` when they're found. Everyone gets `CAUGHT <id>`.
- The round ends with `ROUND_END hunter all_hiders_caught` or `ROUND_END hiders time_up`. Type `start` again for another round.
- If the hunter disconnects, the round ends with `ROUND_END hiders seeker_disconnected`, so a new hunter can join. If every hider disconnects, it ends with `ROUND_END hunter no_active_hiders`.
- Joining during a round gets `ERROR round_in_progress`. Wait for it to end.

More about joining:

- The role is `hunter` or `hider`. A name is 1 to 16 letters, digits, `_` or `-`.
- There can be 8 players and 1 hunter. After that you get `ERROR game_full` or `ERROR hunter_taken`.
- A bad line gets `ERROR invalid_message`. Joining twice gets `ERROR already_joined`. A line over 128 characters gets you disconnected.
- This text format is only for now, until SIG-4 is done. It all lives in `server/protocol.c`.
- If you close `nc`, you come off the list and everyone still connected gets the new one. If you were the hunter, someone else can join as hunter.

#### Sending positions (SIG-5)

The server also listens for UDP on the same port. Each packet is one position update. The relay adds the player's ID, which the phone doesn't send:

```
POS <id> <seq> <lat> <lon> [heading]
```

- `seq` goes up by 1 with each update from that phone. The server keeps only the newest one and ignores late or repeated packets.
- `lat` and `lon` are decimal degrees. Only the hunter sends `heading`, a whole number from 0 to 359.
- The server never answers over UDP. A bad packet, or one for an ID that hasn't joined, is ignored.
- A player who sent a position and then goes 5 seconds without one is marked gone. Their next update brings them back.

To try it, join a player with `nc` as above (say they got ID 1), then in another terminal:

```
echo "POS 1 1 14.599500 120.984200 90" | nc -u -w1 localhost 5137
```

The server doesn't print positions by default, so the terminal stays quiet enough to type `start`. Type `positions` in the server's terminal to turn position lines on (`player 1 #1 at 14.599500, 120.984200 facing 90`, plus a line for each ignored packet), and again to turn them off. Stop sending, and after 5 seconds it prints `player 1 is gone`.

#### Sonar (SIG-7)

The hunter sends `SONAR` over TCP. The server answers only the hunter:

```
SONAR <distance_m> <yes|no>
SONAR none no
```

- The distance is in meters to the nearest hider who isn't caught, isn't gone, and has sent a position.
- `yes` means the hunter's heading is within 30° of the direction to that hider. A hunter with no heading always gets `no`.
- `SONAR none no` means there's no hider to point at: no round is running, the hunter has no position yet, or no hider qualifies.
- A hider who sends `SONAR` gets `ERROR not_authorized`.

#### Play area (SIG-16)

The play area is a circle. Put its center and radius in `server/play_area.conf`:

```
cp play_area.conf.example play_area.conf   # then edit the numbers
./signalscope-server 5137 600              # reads play_area.conf
./signalscope-server 5137 600 other.conf   # or name the file
```

The server prints the circle when it starts, or `play area: OFF` if there's no valid file. During a round, for players who aren't caught or disqualified:

- On the first position outside, the server sends that player `AREA_WARN <seconds_left>`, and again with each outside update so the countdown stays right.
- Back inside, they get `AREA_CLEAR` and the countdown resets to 10.
- The countdown only runs while their position is fresh. If their phone goes quiet (gone), it pauses until the next update.
- After 10 counted seconds outside, everyone gets `DISQUALIFIED <id>`. A disqualified hider is skipped by sonar and can't send `CAUGHT`.
- If the hunter is disqualified: `ROUND_END hiders seeker_disqualified`. If the last hider is disqualified: `ROUND_END hunter all_hiders_eliminated`.

### Relay

Python 3.10+.

```
cd relay
pip install -r requirements.txt
python relay.py
```

Run the relay in the same place as the server (both in WSL, or both on the same Linux or Mac). Positions go to the server over UDP on `127.0.0.1`, and on many setups Windows doesn't pass UDP on localhost into WSL. If phones join fine but the hunter's sonar always says "no hider signal", check this first: type `positions` in the server terminal and see if position lines show up.

To run the tests: `cd relay` then `python -m unittest -v`.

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
Check that no certificate warning appears. You should see the Signalscope join screen.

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

### Join screen and sending position

`client/index.html` is the game page. Enter a name, pick Hunter or Hider, paste the relay URL, and tap **Join**. After joining, the phone sends its position every 2 s. The hunter's position also carries the compass heading.

- `client/sensors.js`: GPS and compass, shared with `sensors.html`.
- `client/net.js`: the WebSocket connection. It's the only client file that knows the message format, so only this file changes when SIG-4 is done.
- `client/join.js`: the join screen and the 2 s sending loop.

The relay URL can also go in the link, like `https://…trycloudflare.com/?relay=wss://…trycloudflare.com`, so teammates don't have to type it. The page remembers the last one used.

For now the page uses the server's temporary text format:

```
JOIN <name> <role>                  -> JOINED <id>, then PLAYERS
POS <seq> <lat> <lon> [heading]     heading only from the hunter
```

`seq` starts at 1 and goes up by one per position. It starts over after a reconnect, since the server gives a new ID.

#### Testing without the real relay

`tools/fake_relay.py` pretends to be the relay and server. It answers `JOIN` like the server does and prints every `POS` it gets. It only knows joining, not rounds or sonar, so use the real relay and server when you can.

```
pip install -r relay/requirements.txt
python tools/fake_relay.py          # ws://127.0.0.1:8765
```

On the laptop, open `http://localhost:8080` and the relay URL is filled in for you. For a phone, tunnel port 8765 too and use that `wss://` link.

## Message formats

The full list of messages is at the top of `server/protocol.h` and `client/net.js`. The server and relay sections above show how each one is used.

## Workflow

One branch per Jira card. Open a pull request into `main`. Get a teammate to look it over (if possible). A card is done when the pull request is merged.
