# Signalscope

Signalscope is a real-life hide-and-seek game for CMSC 137. One player hunts while the others hide. The hunter’s phone beeps faster as the nearest hider gets closer. The tone changes when the hunter faces that hider.

## Folder layout

- `server/` — The C server runs the game with one TCP listening socket and one UDP socket.
- `relay/` — The Python relay connects each browser to the server. It makes no game decisions.
- `client/` — One HTML page reads GPS and compass data, plays sonar, and shows the result.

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
- Joining during a round gets `ERROR round_in_progress`. Wait for it to end.

More about joining:

- The role is `hunter` or `hider`. A name is 1 to 16 letters, digits, `_` or `-`.
- There can be 8 players and 1 hunter. After that you get `ERROR game_full` or `ERROR hunter_taken`.
- A bad line gets `ERROR invalid_message`. Joining twice gets `ERROR already_joined`. A line over 128 characters gets you disconnected.
- This text format is only for now, until SIG-4 is done. It all lives in `server/protocol.c`.
- If you close `nc`, you come off the list and everyone still connected gets the new one. If you were the hunter, someone else can join as hunter.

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

`tools/fake_relay.py` pretends to be the relay and server. It answers `JOIN` like the server does and prints every `POS` it gets. Delete it once the real relay (SIG-9) works.

```
pip install -r relay/requirements.txt
python tools/fake_relay.py          # ws://127.0.0.1:8765
```

On the laptop, open `http://localhost:8080` and the relay URL is filled in for you. For a phone, tunnel port 8765 too and use that `wss://` link.

## Message formats

SIG-4 defines the text protocol below. The examples use Alex (1), Sam (2), and Jo (3).

### Game rules

- The first player to join starts the round. At least two players must join. Nobody chooses a role at join time.
- At each start, the server randomly picks one hunter. Everyone has an equal chance, including the starter. Everyone else hides.
- Hiders tap “I'm caught” on their own phones. Neither GPS nor QR codes determine catches.
- The hunter wins when no hiders remain in play. The hiders win if time expires first.

The defaults are 10 minutes per round, 2 seconds between position updates and sonar queries, and a 30° facing angle. The team can adjust each setting.

### Transport

- Use UTF-8 text. Separate fields with spaces. Match the capitalization and field order below. Replace `<fields>` with values. Brackets mark optional fields.
- **Browser and relay:** Send one line per WebSocket text message (`wss://` over HTTPS). A final newline is optional.
- **TCP:** The relay opens one connection per browser. The server identifies the sender by that connection. End each line with `\n`. Buffer partial lines and process each complete line in order.
- **UDP:** The relay sends one `POS` line per datagram without a newline. All other messages use TCP through the relay.

### Joining and starting

| From → to | Format | Example |
| --- | --- | --- |
| Phone → server | `JOIN <name>` | `JOIN Alex` |
| Server → new player | `JOINED <id>` | `JOINED 1` |
| Server → all players | `PLAYERS <count>` followed by `<id> <name> <status>` per player | See below |
| First player → server | `START` | `START` |
| Server → all players | `ROUND_START <seconds> <hunter_id> <center_lat> <center_lon> <radius_m>` | `ROUND_START 600 2 14.5995 120.9842 100` |

Send `JOIN` first. Names use 1–16 ASCII letters, digits, underscores, or hyphens. The lobby holds up to 8 players. Each successful join gets a new positive integer ID.

The server sends `JOINED` privately, then broadcasts the full list in join order. Read exactly `count` player lines after the header:

```text
PLAYERS 3
1 Alex lobby
2 Sam lobby
3 Jo lobby
```

The first player on the list can start the round. The server sends `ROUND_START`, then `PLAYERS` with each role. Each phone compares its ID with `hunter_id` to determine its role. The server controls the timer. Phones use `seconds` only for the on-screen countdown.

The server broadcasts a new list after each join, departure, round start, or status change. Status is `lobby`, `hunter`, `hider`, `gone`, `caught`, or `disqualified`.

### Positions and sonar

After joining, send a fresh GPS reading about every 2 seconds. The relay inserts the ID from `JOINED` and drops positions before that reply.

| From → to | Format | Example |
| --- | --- | --- |
| Phone → relay | `POS <seq> <lat> <lon> [heading]` | `POS 1 14.5995 120.9842 90` |
| Relay → server | `POS <id> <seq> <lat> <lon> [heading]` | `POS 2 1 14.5995 120.9842 90` |
| Hunter → server | `SONAR` | `SONAR` |
| Server → hunter only | `SONAR <meters> <yes_or_no>` | `SONAR 25.4 yes` |
| Server → hunter only | `SONAR none no` | `SONAR none no` |

- Start `seq` at 1 per join. Increase it by 1 per update, including across rounds. The server keeps only the highest sequence per player.
- Use decimal degrees for positions and the circle center. Latitude ranges from −90 to 90, longitude from −180 to 180.
- Only the hunter includes a heading. Measure clockwise from north (0°) through east (90°), below 360°. Omit it if unavailable.
- After 5 seconds without a new valid position during play, the server marks the player `gone`. Count from the last accepted update, or round start if none. The round continues. The next valid update restores the role. Caught and disqualified players never become `gone`.
- Every 2 seconds during play, the hunter requests one reading. The server replies once with the nonnegative distance in meters to the nearest active hider. Ignore gone, caught, and disqualified hiders.
- Reply `yes` if the smallest angle between heading and bearing is at most 30°, otherwise `no`. For example, 350° and 10° differ by 20°.
- If the hunter lacks a fresh position or heading, or no hider has a usable position, reply `SONAR none no`. Stop the beep until a valid reading arrives.

### Round events and results

The server reads the circle center and positive radius in meters from its configuration file. The boundary counts as inside.

| From → to | Message | Meaning |
| --- | --- | --- |
| Hider → server | `CAUGHT` | Report your own catch. |
| Server → all players | `CAUGHT 1` | Player 1 is out. |
| Server → affected player | `AREA_WARN 10` | Return within 10 whole seconds, rounded up. |
| Server → affected player | `AREA_CLEAR` | Back inside. Dismiss the warning. |
| Server → all players | `DISQUALIFIED 3` | Player 3 is out. |

During play, warn immediately on exit. Pause the outside timer when the position becomes stale. A fresh outside reading resumes it with `AREA_WARN <seconds_left>`. Returning inside resets it. Disqualify after 10 counted seconds outside. Caught and disqualified players wait for the result.

| Trigger | Server → all players |
| --- | --- |
| Last remaining hider caught or disqualified | `ROUND_END hunter all_hiders_out` |
| Last remaining hider disconnects (forfeit) | `ROUND_END hunter hider_forfeit` |
| Time expires | `ROUND_END hiders time_expired` |
| Hunter disqualified | `ROUND_END hiders hunter_disqualified` |
| Hunter disconnects | `ROUND_END hiders hunter_disconnected` |

Send any `CAUGHT` or `DISQUALIFIED` notice first, then `ROUND_END <winner> <reason>`. Each phone stops sonar and shows a win or loss based on its round role. The server resets the round and sends one final `PLAYERS` list with everyone in the lobby. Send no `PLAYERS` list between the notice and `ROUND_END`.

### Errors and disconnects

- Reject joins during play, including reconnects. Rejoin in the lobby with a new ID.
- For an invalid request, send `ERROR <reason>` only to the sender. Rejections never change game state.
- Reasons: `invalid_message` (bad syntax), `already_joined`, `game_full`, `not_authorized` (wrong player or role), `not_enough_players`, `round_in_progress` (join or start during play), and `round_not_active` (`CAUGHT` or `SONAR` outside play).
- Silently drop malformed UDP packets, unknown IDs, and duplicate or older sequences.
- Closing either WebSocket or TCP closes both. Remove the player and keep the server running. The earliest remaining player becomes the starter. A `gone` player still counts as in play until caught, disqualified, or disconnected.
- If everyone leaves, clear the game without sending messages.

## Workflow

Use one branch per Jira card. Open a pull request into `main` and ask a teammate for review when possible. Test on a real phone and update this README if the run steps change. Close the card after those checks and the merge.
