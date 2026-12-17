// Talks to the relay over a WebSocket.
//
// This is the only client file that knows what messages look like on the
// wire. For now it uses the server's temporary text format (see
// server/protocol.c). When SIG-4 is done, only the format and parse parts
// below need to change.
//
//   phone -> server:   JOIN <name> <role>
//   phone -> server:   POS <seq> <lat> <lon> [heading]   (heading only for the hunter)
//   phone -> server:   CAUGHT
//   server -> phone:   JOINED <id>
//   server -> phone:   PLAYERS <count>, then "<id> <name> <role>" per player
//   server -> phone:   ROUND_START [duration_sec]
//   server -> phone:   CAUGHT <player_id>
//   server -> phone:   AREA_WARN <seconds_left>
//   server -> phone:   AREA_CLEAR
//   server -> phone:   DISQUALIFIED <player_id>
//   server -> phone:   ROUND_END <hunter|hiders> [reason]
//   phone -> server:   SONAR
//   server -> phone:   SONAR <distance_m|none> <yes|no>
//   server -> phone:   ERROR <reason>

const Net = {
  ws: null,
  handlers: {},
  listeners: {},
  buffer: "",
  playersLeft: 0,   // how many player lines we still expect after PLAYERS
  playersList: []
};

// Extra scripts (SIG-11, SIG-12) can subscribe without overwriting join.js handlers.
Net.on = function (name, fn) {
  if (!Net.listeners[name]) Net.listeners[name] = [];
  Net.listeners[name].push(fn);
};

// handlers: onOpen, onClose, onJoined(id), onPlayers(list), onError(reason), onOther(line)
Net.connect = function (url, handlers) {
  Net.handlers = handlers || {};
  Net.buffer = "";
  Net.playersLeft = 0;

  const ws = new WebSocket(url);
  Net.ws = ws;

  // ignore events from an old socket we already replaced
  ws.onopen = () => { if (ws === Net.ws) Net._call("onOpen"); };
  // pass the close code along, 1011 is the relay saying the C server is down
  ws.onclose = (e) => { if (ws === Net.ws) { Net.ws = null; Net._call("onClose", e.code); } };
  ws.onerror = () => {};  // onclose always follows, so we handle it there
  ws.onmessage = (e) => { if (ws === Net.ws) Net._receive(String(e.data)); };
};

// closes on purpose, so no onClose call
Net.close = function () {
  const ws = Net.ws;
  Net.ws = null;
  if (ws) ws.close();
};

Net.isOpen = function () {
  return Net.ws !== null && Net.ws.readyState === WebSocket.OPEN;
};

Net._send = function (text) {
  if (Net.isOpen()) Net.ws.send(text);
};

Net._call = function (name, arg) {
  if (Net.handlers[name]) Net.handlers[name](arg);
  const list = Net.listeners[name];
  if (list) {
    for (const fn of list) fn(arg);
  }
};

// ---------- formats (swap these when SIG-4 is done) ----------

Net.sendJoin = function (name, role) {
  Net._send("JOIN " + name + " " + role);
};

Net.sendPosition = function (seq, lat, lon, heading) {
  // 6 decimals is about 10 cm, way finer than GPS anyway
  let msg = "POS " + seq + " " + lat.toFixed(6) + " " + lon.toFixed(6);
  if (heading !== null && heading !== undefined) msg += " " + Math.round(heading);
  Net._send(msg);
};

Net.sendCaught = function () {
  Net._send("CAUGHT");
};

Net.sendSonar = function () {
  Net._send("SONAR");
};

// ---------- parsing ----------

Net._receive = function (text) {
  // the relay might send one line per message, or a few lines at once,
  // with or without the newline. Make sure each chunk ends a line.
  if (!text.endsWith("\n")) text += "\n";
  Net.buffer += text;

  let nl;
  while ((nl = Net.buffer.indexOf("\n")) !== -1) {
    const line = Net.buffer.slice(0, nl).trim();
    Net.buffer = Net.buffer.slice(nl + 1);
    if (line !== "") Net._handleLine(line);
  }
};

Net._handleLine = function (line) {
  const parts = line.split(" ");

  // we're in the middle of a player list
  if (Net.playersLeft > 0) {
    Net.playersList.push({ id: Number(parts[0]), name: parts[1], role: parts[2] });
    Net.playersLeft--;
    if (Net.playersLeft === 0) Net._call("onPlayers", Net.playersList);
    return;
  }

  if (parts[0] === "JOINED") {
    Net._call("onJoined", Number(parts[1]));
  } else if (parts[0] === "PLAYERS") {
    Net.playersList = [];
    Net.playersLeft = Number(parts[1]);
    if (Net.playersLeft === 0) Net._call("onPlayers", []);
  } else if (parts[0] === "ROUND_START") {
    const duration = parts[1] !== undefined ? Number(parts[1]) : null;
    Net._call("onRoundStart", { duration: Number.isFinite(duration) ? duration : null });
  } else if (parts[0] === "CAUGHT") {
    Net._call("onCaught", Number(parts[1]));
  } else if (parts[0] === "AREA_WARN") {
    const secs = parts[1] !== undefined ? Number(parts[1]) : null;
    Net._call("onAreaWarn", Number.isFinite(secs) ? secs : null);
  } else if (parts[0] === "AREA_CLEAR") {
    Net._call("onAreaClear");
  } else if (parts[0] === "DISQUALIFIED") {
    Net._call("onDisqualified", Number(parts[1]));
  } else if (parts[0] === "ROUND_END") {
    Net._call("onRoundEnd", { winner: parts[1] || "", reason: parts[2] || "" });
  } else if (parts[0] === "SONAR") {
    const dist = parts[1] === "none" ? null : Number(parts[1]);
    const facing = parts[2] === "yes";
    Net._call("onSonar", { distance: Number.isFinite(dist) ? dist : null, facing });
  } else if (parts[0] === "ERROR") {
    Net._call("onError", parts[1]);
  } else {
    // anything else (round start, sonar, etc) goes to whoever handles it later
    Net._call("onOther", line);
  }
};
