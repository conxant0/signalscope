// Join screen and sending position (SIG-10).
// Needs sensors.js and net.js loaded first.
//
// Everything is inside this function so names like $ don't clash with
// other scripts on the page. Other code can read who we are from window.Me.

(() => {

const SEND_EVERY_MS = 2000;  // PRD: every phone sends position about every 2 s

const $ = (id) => document.getElementById(id);

const me = { name: null, role: null, id: null };
let seq = 0;
let sendTimer = null;
let sensorsStarted = false;
let wakeLock = null;
let lastPlayers = [];
const playerStates = new Map();

function setEl(id, text, baseCls, modCls) {
  const el = $(id);
  if (!el) return;
  el.textContent = text;
  el.className = [baseCls, modCls].filter(Boolean).join(" ");
}

function setConn(text, modCls) {
  setEl("conn", text, "status-conn", modCls);
  const dot = $("conn-dot");
  if (dot) dot.className = ["conn-dot", modCls].filter(Boolean).join(" ");
}

// ---------- relay URL ----------

// Fill in the relay URL from ?relay=... in the link, or from last time.
// When testing on the laptop, default to the fake relay.
function loadRelayUrl() {
  const fromLink = new URLSearchParams(location.search).get("relay");
  let saved = null;
  try { saved = localStorage.getItem("relayUrl"); } catch (e) {}

  if (fromLink) $("relay").value = fromLink;
  else if (saved) $("relay").value = saved;
  else if (location.hostname === "localhost" || location.hostname === "127.0.0.1") {
    $("relay").value = "ws://localhost:8765";
  }
}

function saveRelayUrl(url) {
  try { localStorage.setItem("relayUrl", url); } catch (e) {}
}

// people will paste the https:// tunnel link, so just fix it for them
function cleanRelayUrl(url) {
  url = url.trim();
  if (url.startsWith("https://")) url = "wss://" + url.slice(8);
  if (url.startsWith("http://")) url = "ws://" + url.slice(7);
  return url;
}

// ---------- joining ----------

// same rule as the server: 1-16 letters, digits, _ or -
function validName(name) {
  return /^[A-Za-z0-9_-]{1,16}$/.test(name);
}

const errorText = {
  game_full: "The game is full (8 players max).",
  hunter_taken: "Someone is already the hunter. Join as a hider.",
  invalid_message: "The server didn't accept that. Check your name.",
  already_joined: "You already joined.",
  round_in_progress: "A round is running. Wait for it to end, then join."
};

function onJoinClick() {
  const name = $("name").value.trim();
  const role = document.querySelector("input[name=role]:checked").value;
  const url = cleanRelayUrl($("relay").value);

  if (!validName(name)) {
    setEl("join-msg", "Name must be 1–16 letters, numbers, _ or - (no spaces).", "msg-line", "bad");
    $("name").focus();
    return;
  }
  if (!url.startsWith("ws://") && !url.startsWith("wss://")) {
    setEl("join-msg", "Enter the relay URL (wss://…).", "msg-line", "bad");
    $("relay").focus();
    return;
  }

  // start GPS/compass here because iPhones only ask for permission after a tap
  if (!sensorsStarted) {
    sensorsStarted = true;
    Sensors.start({
      onGps: showGps,
      onGpsError: (err) => {
        setEl("gps", Sensors.gpsErrorText(err), "tel-v", "bad");
        setEl("gps-acc", "error", "tel-v", "bad");
      },
      onHeading: showHeading,
      onCompassStatus: (text, ok) => setEl("heading", text, "tel-v", ok === false ? "bad" : "warn")
    });
  }
  keepScreenOn();

  me.name = name;
  me.role = role;
  saveRelayUrl(url);
  $("relay").value = url;
  $("join").disabled = true;
  setEl("join-msg", "Connecting to relay...", "msg-line", "warn");

  Net.connect(url, {
    onOpen: () => Net.sendJoin(me.name, me.role),
    onJoined: onJoined,
    onPlayers: showPlayers,
    onError: onServerError,
    onClose: onDisconnected
  });
}

function onJoined(id) {
  me.id = id;
  seq = 0;  // new connection, new ID, so sequence numbers start over
  lastPlayers = [];
  playerStates.clear();
  renderPlayers();

  document.body.dataset.role = me.role;

  $("header-role").textContent = me.role === "hunter" ? "Hunter" : "Hider";
  $("header-role").classList.remove("hidden");
  $("sensors-link").classList.add("hidden");
  $("session-bar").classList.remove("hidden");

  $("me-name").textContent = me.name;
  $("me-id").textContent = String(id);
  setConn("Connected", "good");
  setEl("last-sent", "-", "tel-v", "");

  const isHunter = me.role === "hunter";
  $("heading-row").classList.toggle("hidden", !isHunter);
  const accCell = $("gps-acc").parentElement;
  if (accCell) accCell.classList.toggle("span-2", !isHunter);

  $("rejoin").classList.add("hidden");
  $("join-screen").classList.add("hidden");
  $("joined-screen").classList.remove("hidden");

  sendPosition();  // send one right away, then every 2 s
  sendTimer = setInterval(sendPosition, SEND_EVERY_MS);
}

function onServerError(reason) {
  if (me.id === null) {
    // join got turned down, let them try again
    setEl("join-msg", errorText[reason] || "Server error: " + reason, "msg-line", "bad");
    Net.close();
    $("join").disabled = false;
  } else {
    console.log("server error:", reason);
  }
}

function onDisconnected(code) {
  clearInterval(sendTimer);
  sendTimer = null;

  if (me.id === null) {
    // never got in. 1011 means the relay answered but the C server isn't running
    if ($("join").disabled) {
      const text = code === 1011
        ? "The relay is up but the game server isn't running. Start the server first."
        : "Couldn't reach the relay. Check the URL and that the tunnel is running.";
      setEl("join-msg", text, "msg-line", "bad");
      $("join").disabled = false;
    }
    return;
  }

  // the server gives a new ID on every connection, so they have to join again
  setConn("Disconnected — join again", "bad");
  $("rejoin").classList.remove("hidden");
  me.id = null;
}

function backToJoin() {
  Net.close();
  clearInterval(sendTimer);
  sendTimer = null;
  me.id = null;  // the old ID is gone once we leave
  lastPlayers = [];
  playerStates.clear();
  renderPlayers();
  setEl("last-sent", "-", "tel-v", "");
  delete document.body.dataset.role;

  $("header-role").classList.add("hidden");
  $("session-bar").classList.add("hidden");
  $("sensors-link").classList.remove("hidden");
  $("joined-screen").classList.add("hidden");
  $("join-screen").classList.remove("hidden");
  $("join").disabled = false;
  setEl("join-msg", "", "msg-line", "");
}

// ---------- sending position ----------

// GPS jumps around a few meters even when standing still, which makes the
// sonar distance shaky. So we average the last few fixes, and trust the
// more accurate ones more.
const SMOOTH_FIXES = 2;  // more = smoother but slower to follow you
const SMOOTH_MAX_AGE_MS = 6000;  // older fixes are from somewhere else already
let recentFixes = [];

function rememberFix(fix) {
  recentFixes.push(fix);
  if (recentFixes.length > SMOOTH_FIXES) recentFixes.shift();
}

function smoothedFix() {
  const now = Date.now();
  const fresh = recentFixes.filter((f) => now - f.time <= SMOOTH_MAX_AGE_MS);
  if (fresh.length === 0) return Sensors.gps;

  let lat = 0, lon = 0, total = 0;
  for (const f of fresh) {
    const w = 1 / Math.max(1, f.accuracy) ** 2;  // ±5 m counts 4x more than ±10 m
    lat += f.lat * w;
    lon += f.lon * w;
    total += w;
  }
  return { lat: lat / total, lon: lon / total, time: fresh[fresh.length - 1].time };
}

function sendPosition() {
  if (!Net.isOpen()) return;

  if (!Sensors.gps) {
    setEl("last-sent", "waiting for GPS...", "tel-v", "warn");
    return;
  }
  const fix = smoothedFix();

  seq++;
  const heading = me.role === "hunter" ? Sensors.heading : null;
  Net.sendPosition(seq, fix.lat, fix.lon, heading);

  const age = Math.round((Date.now() - fix.time) / 1000);
  setEl("last-sent", "UDP #" + seq + (age > 5 ? " (GPS " + age + "s old)" : ""), "tel-v", age > 5 ? "warn" : "good");
}

// ---------- showing stuff ----------

function showGps(fix) {
  rememberFix(fix);
  const acc = Math.round(fix.accuracy);
  const cls = acc <= 15 ? "good" : acc <= 30 ? "warn" : "bad";
  setEl("gps", fix.lat.toFixed(5) + ", " + fix.lon.toFixed(5), "tel-v", cls);
  setEl("gps-acc", "±" + acc + " m", "tel-v", cls);
}

function showHeading(deg) {
  const rounded = String(Math.round(deg) % 360).padStart(3, "0");
  setEl("heading", rounded + "° " + Sensors.directionName(deg), "tel-v", "good");
}

function renderPlayers() {
  const ul = $("players");
  ul.innerHTML = "";
  $("players-count").textContent = lastPlayers.length + " / 8";

  if (lastPlayers.length === 0) {
    const li = document.createElement("li");
    li.className = "roster-empty";
    li.textContent = "No players connected yet.";
    ul.appendChild(li);
    return;
  }

  for (const p of lastPlayers) {
    const li = document.createElement("li");
    li.className = "player-row" + (p.id === me.id ? " is-me" : "");

    const left = document.createElement("div");
    left.className = "player-left";

    const num = document.createElement("span");
    num.className = "player-num";
    num.textContent = "#" + p.id;
    left.appendChild(num);

    const roleTag = document.createElement("span");
    roleTag.className = "role-code" + (p.role === "hunter" ? " hunter" : "");
    roleTag.textContent = p.role === "hunter" ? "Hunter" : "Hider";
    left.appendChild(roleTag);

    const name = document.createElement("span");
    name.className = "player-name";
    name.textContent = p.name;
    left.appendChild(name);

    if (p.id === me.id) {
      const you = document.createElement("span");
      you.className = "you-tag";
      you.textContent = "you";
      left.appendChild(you);
    }

    const state = document.createElement("span");
    const status = playerStates.get(p.id);
    state.className = "player-state" + (status ? " out" : "");
    state.textContent = status || "Active";

    li.appendChild(left);
    li.appendChild(state);
    ul.appendChild(li);
  }
}

function showPlayers(list) {
  lastPlayers = Array.isArray(list) ? list : [];
  renderPlayers();
}

window.SignalscopeRoster = {
  setPlayerState(id, label) {
    playerStates.set(id, label);
    renderPlayers();
  },
  clearStates() {
    playerStates.clear();
    renderPlayers();
  }
};

// ---------- keep the screen on ----------

// if the phone locks, the browser pauses the page and stops sending
async function keepScreenOn() {
  if (!("wakeLock" in navigator)) return;
  try {
    wakeLock = await navigator.wakeLock.request("screen");
  } catch (e) {
    // not allowed right now, no big deal
  }
}

// the wake lock is dropped when you switch apps, so grab it again on return
document.addEventListener("visibilitychange", () => {
  if (document.visibilityState === "visible" && sensorsStarted) keepScreenOn();
});

// ---------- start ----------

window.Me = me;  // { name, role, id }, id is null when not joined
loadRelayUrl();
$("join-form").addEventListener("submit", (e) => {
  e.preventDefault();
  if (!$("join").disabled) onJoinClick();
});
$("rejoin").addEventListener("click", backToJoin);

})();
