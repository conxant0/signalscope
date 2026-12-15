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
