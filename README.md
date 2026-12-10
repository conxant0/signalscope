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

### Relay

Python 3.10+.

```
cd relay
pip install -r requirements.txt
python relay.py
```

### Client

Serve the `client/` directory over HTTPS. Use GitHub Pages with `client/` as the site root, or a cloudflared tunnel. The page is `client/index.html`. Browsers only expose GPS on a secure origin.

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
- Host departure transfers control to the earliest-joined remaining player. Play continues unless a round-ending condition applies.
- End reasons: `all_caught` after a catch leaves no active hiders, `host_ended`, `seeker_disconnected`, or `no_active_hiders` after the last active hider leaves.
- Departures do not count as catches. `seeker_disconnected` takes priority if both seeker and last hider are absent.
- No remaining players: clear the game. After a round ends, another can start.
- Proposed default: reject joins during active rounds.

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
| Host → server | `{"type":"round_start"}` |
| Server → all players | `{"type":"round_started","seeker_id":1}` |
| Seeker → server | `{"type":"ping"}` |
| Server → seeker only | `{"type":"radar","latitude":14.5995,"longitude":120.9842,"positions":[{"player_id":2,"latitude":14.5996,"longitude":120.9843}]}` |
| Seeker → server | `{"type":"caught","player_id":2}` |
| Server → all players | `{"type":"player_caught","player_id":2}` |
| Host → server | `{"type":"round_end"}` |
| Server → all players | `{"type":"round_ended","reason":"all_caught"}` |
| Server or relay → requester only | `{"type":"error","code":"invalid_message","message":"The message is invalid."}` |

Field rules:
- `display_name`: 1–24 ASCII letters, digits, spaces, underscores, or hyphens. Require at least one letter or digit. Duplicate names are valid.
- `players`: at most 16 objects, in join order. Status: `lobby`, `seeker`, `hider`, or `caught`. Outside rounds, all statuses are `lobby`.
- `is_host`: Boolean. `players` and `positions`: arrays of objects. Coordinates: numbers. Other fields: strings unless specified as integers.
- `radar`: top-level coordinates locate the seeker. Include only active hiders with recent positions. Empty `positions` is valid.
- For seekers and hiders, positions are recent for five seconds after server receipt. Otherwise, they are stale.
- Missing or stale seeker position: return `position_unavailable`.
- Send hider coordinates only to the current seeker in a successful radar response.
- Show each snapshot for three seconds. A new snapshot replaces the previous one and restarts the three-second timer.
- Clear the radar immediately on round end or disconnect.
- The server enforces an eight-second cooldown from each successful ping, using a monotonic clock. Failed pings do not consume the cooldown.
- Reset the cooldown each round. The first ping is immediately available. Show a countdown on the seeker’s Ping button.
- During cooldown, return `ping_cooldown`. This does not reset or extend the cooldown.
- Use error `code` for client decisions, not `message`.

Notification order:
- Join: `joined` to newcomer → `players` to all.
- Start: `round_started` → `players`.
- Catch: `player_caught` → `players`. If no active hiders remain: `round_ended` with `all_caught` → lobby `players`.
- Departure: remove player → `host_changed` if needed → `round_ended` if needed → `players`.
- Host ends round: `round_ended` → lobby `players`.
- Send no host notification when nobody remains.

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

- Rejected requests do not change game state.
- Relay: return errors for invalid browser positions. Server: silently drop invalid UDP packets.
- Return errors for invalid TCP objects when the connection is identifiable. Close TCP for oversized objects without a newline.
- Closing either WebSocket or TCP closes its paired connection. The server removes the player. Never replace TCP within the same browser session.
- Proposed default: WebSocket ping every 20 seconds. Close after 20 seconds without a matching pong. Network failures can delay departure detection.

## Workflow

One branch per Jira card. Open a pull request into `main`. Get a teammate to look it over (if possible). A card is done when the pull request is merged.
