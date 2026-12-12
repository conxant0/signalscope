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

### Transport and validation

- Browser ↔ relay: WebSocket (`wss://` for HTTPS pages).
- Relay ↔ server: one TCP connection per browser for game messages. Positions use UDP.
- The server controls game state and permissions. The relay routes messages without game decisions.
- Use UTF-8 JSON objects with a string `type`. Maximum: 4096 bytes, excluding the TCP newline.
- WebSocket: one object per text message. UDP: one object per datagram.
- TCP: one object followed by `\n`. No literal newlines inside objects. Handle partial messages and multiple messages per read.
- Require all example fields. Reject unknown fields, duplicate keys, undefined message types, binary WebSocket messages, and non-finite numbers. Key order does not matter.

### Players and rounds

- Player IDs: integers from 1 through 2147483647, unique until server restart. This includes `host_player_id` and `seeker_id`.
- Each new connection gets a new ID. Reconnection restores neither identity nor role.
- First player becomes host. The host starts and can end rounds.
- Start requires at least two players. The server selects one connected player as seeker. Each player has equal probability. Others become active hiders.
- The host can be the seeker. Only the seeker can ping or report catches.
- Catches are manual. The server checks the target's status, not distance. Caught players remain connected but inactive.
- The server checks every active player against the play area. The area is a circle with a fixed center and radius for the round.
- A player has 10 seconds of recorded time outside the area before disqualification. Missing or stale positions pause this timer.
- Disqualified players remain connected but inactive. Hiders cannot appear on radar or become catch targets.
- Host departure transfers control to the earliest-joined remaining player. Play continues unless a round-ending condition applies.
- `all_hiders_eliminated`: no active hiders remain after a catch or disqualification.
- `no_active_hiders`: the last active hider leaves. Departures do not count as catches.
- `seeker_disqualified`: the seeker remains outside the play area for 10 recorded seconds.
- If the seeker leaves or gets disqualified, the server ends the round with `seeker_disconnected` or `seeker_disqualified`, respectively.
- If no players remain, clear the game. A new round can start after a round ends.
- Proposed default: reject joins during an active round.

### Reliable messages

The relay forwards these objects unchanged between WebSocket and TCP. Browser game requests require a successful join.

- The server identifies the requester from the joined TCP connection.
- The relay takes UDP player IDs only from that connection’s `joined` response.

| Sender → recipient | JSON example |
| --- | --- |
| Browser → server, first message | `{"type":"join","display_name":"Alex"}` |
| Server → new player | `{"type":"joined","player_id":1,"is_host":true}` |
| Server → all players | `{"type":"players","host_player_id":1,"players":[{"player_id":1,"display_name":"Alex","status":"lobby"},{"player_id":2,"display_name":"Sam","status":"lobby"}]}` |
| Server → all players after host departure | `{"type":"host_changed","host_player_id":2}` |
| Host → server | `{"type":"round_start","area_center_latitude":14.5995,"area_center_longitude":120.9842,"area_radius_meters":100}` |
| Server → all players | `{"type":"round_started","seeker_id":1,"area_center_latitude":14.5995,"area_center_longitude":120.9842,"area_radius_meters":100}` |
| Seeker → server | `{"type":"ping"}` |
| Server → seeker only | `{"type":"radar","latitude":14.5995,"longitude":120.9842,"positions":[{"player_id":2,"latitude":14.5996,"longitude":120.9843}]}` |
| Seeker → server | `{"type":"caught","player_id":2}` |
| Server → all players | `{"type":"player_caught","player_id":2}` |
| Server → affected player | `{"type":"area_warning","grace_remaining_seconds":10}` |
| Server → affected player | `{"type":"area_clear"}` |
| Server → all players | `{"type":"player_disqualified","player_id":2}` |
| Host → server | `{"type":"round_end"}` |
| Server → all players | `{"type":"round_ended","reason":"seeker_disqualified"}` |
| Server or relay → requester only | `{"type":"error","code":"invalid_message","message":"The message is invalid."}` |

Field rules:
- `display_name`: 1–24 ASCII letters, digits, spaces, underscores, or hyphens. Require at least one letter or digit. Duplicate names are valid.
- `players`: at most 16 objects, in join order. During a round, status is `seeker`, `hider`, `caught`, or `disqualified`. After a round ends, all connected players have status `lobby`.
- `area_center_latitude` and `area_center_longitude`: decimal degrees. They use the same coordinate limits as positions.
- `area_radius_meters`: positive finite number. It gives the area radius in meters.
- The server measures great-circle distance in meters. A player at or inside the radius is in the area.
- `grace_remaining_seconds`: number of whole seconds remaining in the 10-second grace period. The server rounds down.
- `is_host`: Boolean. `players` and `positions`: arrays of objects. Coordinates: numbers. Other fields: strings unless specified as integers.
- `radar`: top-level coordinates locate the seeker. Include only active hiders with recent positions. Empty `positions` is valid.
- For seekers and hiders, positions are recent for five seconds after server receipt. Otherwise, they are stale.
- Missing or stale seeker position: return `position_unavailable`.
- Send hider coordinates only to the current seeker in a successful radar response. Exclude caught and disqualified hiders.
- Show each snapshot for three seconds. A new snapshot replaces the previous one and restarts the three-second timer.
- Clear the radar immediately on round end or disconnect.
- The server enforces an eight-second cooldown from each successful ping, using a monotonic clock. Failed pings do not consume the cooldown.
- Reset the cooldown each round. The first ping is immediately available. Show a countdown on the seeker’s Ping button.
- During cooldown, return `ping_cooldown`. This does not reset or extend the cooldown.
- Use error `code` for client decisions, not `message`.

Notification order:
- Join: `joined` to newcomer → `players` to all.
- Start: `round_started` includes the seeker and play area, then `players` with `seeker` and `hider` statuses.
- Catch: if active hiders remain, send `player_caught` → updated `players` snapshot. Otherwise send `player_caught` → `round_ended` with `all_hiders_eliminated` → final lobby `players` snapshot.
- Area return: `area_clear` to the affected player. Area exit or timer resume: `area_warning` to the affected player. The warning starts or resumes the grace timer.
- Disqualification: if the round continues, send `player_disqualified` → updated `players` snapshot. If the seeker is disqualified, send `player_disqualified` → `round_ended` with `seeker_disqualified` → final lobby `players` snapshot. If the last active hider is disqualified, use `all_hiders_eliminated` and the same order.
- Departure with players remaining: remove player → `host_changed` if needed → `round_ended` if needed → one updated `players` snapshot. Use lobby statuses only if the round ends or no round is active. Use `seeker_disconnected` for a departing seeker. Use `no_active_hiders` when the last active hider leaves. If both conditions occur in one event, use `seeker_disconnected`.
- If the final player leaves, clear the game and send no notification. If the departure ends the round while other players remain, send `round_ended` and one final lobby `players` snapshot.
- Host ends round: `round_ended` → final lobby `players` snapshot.
- For an event that ends a round, send one final lobby `players` snapshot. Do not send an intermediate snapshot. Send no host notification when nobody remains.

### Positions

After joining, send about once per second when GPS is available.

Browser → relay:
```json
{"type":"position","sequence_number":1,"latitude":14.5995,"longitude":120.9842}
```

Relay → server through UDP, with the assigned ID:
```json
{"type":"position","player_id":1,"sequence_number":1,"latitude":14.5995,"longitude":120.9842}
```

- Browser positions must not include `player_id`.
- `sequence_number`: integer, starts at 1, increases by one per position. Reconnect before exceeding 2147483647.
- Coordinates: decimal degrees. Latitude: -90 to 90. Longitude: -180 to 180.
- After each joined player’s first valid position, the server sends an initial private `area_clear` if the player is inside, or `area_warning` if outside. It sends no repeated status message while the player remains in the same state.
- An outside position starts the timer if it is inactive. If stale GPS paused an active timer, the first fresh outside position sends a new `area_warning` with the current remaining time and resumes the timer.
- An in-area position sends `area_clear` only when the player had an active warning. It then clears the timer.
- The server uses a monotonic clock to count only time with a recent outside position. It pauses the timer when the latest position becomes stale and resumes it on the next valid outside position.
- After 10 accumulated seconds outside, the server disqualifies the player. Missing or stale positions alone do not cause disqualification.
- Drop invalid UDP packets, unknown IDs, and duplicate or older sequences. No acknowledgements or retries. New positions replace old positions.
- Use UDP only on localhost or a trusted private network. IDs do not authenticate packets or prevent network attackers.

### Errors and disconnects

| Error code | Condition |
| --- | --- |
| `invalid_message` | Invalid JSON, fields, types, values, or WebSocket message type |
| `message_too_large` | Object exceeds 4096 bytes |
| `not_joined` / `already_joined` | Game request before join / repeated join |
| `game_full` | Already 16 players |
| `round_active` | Join or start during a round |
| `round_inactive` | Ping, catch, or end outside a round |
| `not_authorized` | Wrong role |
| `not_enough_players` | Fewer than two players at start |
| `invalid_target` | Catch target is not an active hider |
| `position_unavailable` | Seeker position missing or stale |
| `ping_cooldown` | Ping before the eight-second cooldown expires |
| `invalid_area` | Area center or radius is invalid |

- Rejected requests do not change game state.
- Relay: return errors for invalid browser positions. Server: silently drop invalid UDP packets.
- Return errors for invalid TCP objects when the connection is identifiable. Close TCP for oversized objects without a newline.
- Closing either WebSocket or TCP closes its paired connection. The server removes the player. Never replace TCP within the same browser session.
- Proposed default: WebSocket ping every 20 seconds. Close after 20 seconds without a matching pong. Network failures can delay departure detection.

## Workflow

One branch per Jira card. Open a pull request into `main`. Get a teammate to look it over (if possible). A card is done when the pull request is merged.
