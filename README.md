# Signalscope

Signalscope is a real-life hide and seek project for CMSC 137. A C server takes position updates and game messages from phones, a Python relay passes those messages to the browser, and the page shows a short radar when the seeker pings.

## Folder layout

- `server/` — C server. One UDP socket for position packets (id, seq, lat, lon, about once a second). One TCP socket for join, ping, caught, and round start/end.
- `relay/` — Python WebSocket relay. It forwards messages between the browser and the C server. No game logic.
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

TODO: fill this in per Jira card SIG-4.

## Workflow

One branch per Jira card, named after the key, like `SIG-6-tcp-join`. Open a pull request into `main`. Get a teammate to look it over if possible. A card is done when the pull request is merged, the change has been tested on a real phone, and the README is updated if it changes how to run things.
