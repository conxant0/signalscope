# Signalscope

Signalscope is a real-life hide-and-seek project for CMSC 137. Phones send position updates and game messages to a C server. A Python relay passes game messages between the server and browser. The hunter's phone plays a sonar beep that speeds up as distance to the nearest hider decreases. It changes tone when the hunter faces that hider.

## Folder layout

- `server/` — C server. One UDP socket receives position packets. One TCP socket handles joins, sonar queries, self-reported catches, and round events.
- `relay/` — Python WebSocket relay. It passes game messages between the browser and C server.
- `client/` — One HTML page. It reads GPS and compass heading. It plays the hunter's sonar beep. The beep speeds up as distance to the nearest hider decreases. It changes tone when the hunter faces that hider.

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

### How a round works

- **Start.** The first player to join starts the round. A round can start only when at least two players have joined. Before each round, the server randomly chooses one joined player as the hunter. Every player has an equal chance, including the player who starts the round. All other players hide. A round lasts 10 minutes by default.
- **Search.** Every 2 seconds, the hunter’s phone asks how far away the nearest hider is and whether the hunter faces that hider. The closer the hunter gets, the faster the phone beeps. The tone changes when the hunter points the phone within 30° of that hider’s direction.
- **Report a catch.** Each hider taps “I'm caught” on their own phone. The game does not use GPS or QR codes to detect catches.
- **Stay inside the circle.** The server warns a player as soon as it detects that they are outside. The server disqualifies the player after 10 consecutive seconds outside. Returning sooner resets the count. This delay allows for brief GPS errors.
- **See the result.** The hunter wins when every hider is caught or disqualified. The hiders win if time runs out first. Each phone shows whether its player won or lost.

The team can adjust the round length, the intervals for GPS updates and sonar requests, and the facing angle. A server configuration file sets the circle’s center and radius.

**Project choices beyond the proposal:**

- Sonar skips hiders who are caught, disqualified, or marked as gone.
- If the server disqualifies the hunter, the round ends and the hiders win.

### How messages travel

Each phone’s browser talks to a Python relay over WebSocket (`wss://` for HTTPS pages). Only the C server applies the game rules. The relay uses two ways to communicate with the server:

- **TCP** carries game messages in order. Each browser has its own TCP connection through the relay, so the server knows who sent each request.
- **UDP** carries position updates. Each update has a number so the server can ignore updates that arrive late.

The examples use JSON, a text format that pairs field names with values. The message and field names are suggestions, not requirements from the proposal.

- Send one UTF-8 JSON object per WebSocket text message or UDP packet. The `type` string names the message.
- On TCP, end each object with a newline (`\n`). Do not insert line breaks inside an object. A single read can contain part of a message or several messages.
- Check that each message contains valid JSON and that its fields match the required types.

### Game messages (TCP)

All messages pass through the relay. In this three-player example, Alex joins first and starts the round after two others join. The server chooses player 2 as the hunter.

| What happens | Sender → recipient | JSON example |
| --- | --- | --- |
| Alex joins (first message) | Phone → server | `{"type":"join","display_name":"Alex"}` |
| The server assigns Alex an ID | Server → Alex | `{"type":"joined","player_id":1}` |
| Alex requests a start | First player → server | `{"type":"round_start"}` |
| The round starts | Server → all players | `{"type":"round_started","hunter_id":2,"duration_seconds":600,"area_center_latitude":14.5995,"area_center_longitude":120.9842,"area_radius_meters":100}` |
| The hunter’s phone asks for a sonar reading | Hunter → server | `{"type":"sonar_query"}` |
| The hunter faces the nearest hider, 25.4 meters away | Server → hunter only | `{"type":"sonar_result","distance_meters":25.4,"is_facing_hider":true}` |
| Alex taps “I'm caught” | Hider → server | `{"type":"self_caught"}` |
| The server tells everyone Alex is out | Server → all players | `{"type":"player_caught","player_id":1}` |
| Player 3 leaves the circle | Server → player 3 only | `{"type":"area_warning"}` |
| Player 3 stays outside for 10 consecutive seconds | Server → all players | `{"type":"player_disqualified","player_id":3}` |

### Round results (TCP)

The server sends `round_ended` to everyone when the round ends. If a catch or disqualification ends the round, the server sends that notice first.

In the example, play continues after Alex reports the catch. When the server disqualifies player 3, it sends `player_disqualified` followed by `round_ended`. The hunter wins because both hiders are out.

| What ended the round | JSON example |
| --- | --- |
| The last hider is caught or disqualified | `{"type":"round_ended","reason":"all_hiders_out","winner":"hunter"}` |
| Time runs out | `{"type":"round_ended","reason":"time_expired","winner":"hiders"}` |
| The server disqualifies the hunter (project choice) | `{"type":"round_ended","reason":"hunter_disqualified","winner":"hiders"}` |

### Position updates (UDP)

By default, each phone sends its location about every 2 seconds. The browser omits `player_id`. The relay adds the ID from `joined` before it sends the packet to the server.

Hider’s phone to relay:

```json
{"type":"position","sequence_number":1,"latitude":14.5995,"longitude":120.984436}
```

Hunter’s phone to relay:

```json
{"type":"position","sequence_number":1,"latitude":14.5995,"longitude":120.9842,"heading_degrees":90}
```

The same hunter update from relay to server:

```json
{"type":"position","player_id":2,"sequence_number":1,"latitude":14.5995,"longitude":120.9842,"heading_degrees":90}
```

- Only the hunter sends `heading_degrees`, a compass reading from 0° up to but not including 360°.
- Each phone increases `sequence_number` with each update. This number must be a positive integer. The server keeps only the latest update per player and ignores duplicate or lower numbers.
- After 5 seconds without a position update from a player, the server marks that player as gone. The server must keep running if a phone disconnects.

### Field guide

- `display_name` is the player’s name as text. The server assigns each player an integer `player_id`. Each phone compares its ID with `hunter_id` to determine its player’s role.
- `duration_seconds` is a positive whole number. The default is 600 seconds.
- `latitude` and `area_center_latitude` range from −90 to 90. `longitude` and `area_center_longitude` range from −180 to 180. All four use decimal degrees.
- `area_radius_meters` measures the distance from the center to the edge of the circle. `distance_meters` measures the distance from the hunter to the nearest hider that sonar can detect. Both are numbers in meters.
- For `is_facing_hider`, the server compares the hunter’s heading with the direction to the nearest hider that sonar can detect. By default, a difference of 30° or less means `true`. A larger difference means `false`.

## Workflow

One branch per Jira card. Open a pull request into `main`. Get a teammate to look it over (if possible). A card is done when the pull request is merged.
