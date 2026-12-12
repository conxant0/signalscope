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

function setText(id, text, cls) {
  $(id).textContent = text;
  $(id).className = cls || "";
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
  already_joined: "You already joined."
};

function onJoinClick() {
  const name = $("name").value.trim();
  const role = document.querySelector("input[name=role]:checked").value;
  const url = cleanRelayUrl($("relay").value);

  if (!validName(name)) {
    setText("join-msg", "Name must be 1-16 letters, numbers, _ or - (no spaces).", "bad");
    return;
  }
  if (!url.startsWith("ws://") && !url.startsWith("wss://")) {
    setText("join-msg", "Enter the relay URL (wss://…).", "bad");
    return;
  }

  // start GPS/compass here because iPhones only ask for permission after a tap
  if (!sensorsStarted) {
    sensorsStarted = true;
    Sensors.start({
      onGps: showGps,
      onGpsError: (err) => setText("gps", Sensors.gpsErrorText(err), "bad"),
      onHeading: showHeading,
      onCompassStatus: (text, ok) => setText("heading", text, ok === false ? "bad" : "warn")
    });
  }
  keepScreenOn();

  me.name = name;
  me.role = role;
  saveRelayUrl(url);
  $("relay").value = url;
  $("join").disabled = true;
  setText("join-msg", "Connecting...", "warn");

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

  setText("me-name", me.name);
  setText("me-role", me.role);
  setText("me-id", String(id));
  setText("conn", "connected", "good");
  $("heading-row").classList.toggle("hidden", me.role !== "hunter");
  $("rejoin").classList.add("hidden");

  $("join-screen").classList.add("hidden");
  $("joined-screen").classList.remove("hidden");

  sendPosition();  // send one right away, then every 2 s
  sendTimer = setInterval(sendPosition, SEND_EVERY_MS);
}

function onServerError(reason) {
  if (me.id === null) {
    // join got turned down, let them try again
    setText("join-msg", errorText[reason] || "Server error: " + reason, "bad");
    Net.close();
    $("join").disabled = false;
  } else {
    console.log("server error:", reason);
  }
}

function onDisconnected() {
  clearInterval(sendTimer);
  sendTimer = null;

  if (me.id === null) {
    // never got in, probably a wrong or dead relay URL
    if ($("join").disabled) {
      setText("join-msg", "Couldn't reach the relay. Check the URL and that the tunnel is running.", "bad");
      $("join").disabled = false;
    }
    return;
  }

  // the server gives a new ID on every connection, so they have to join again
  setText("conn", "disconnected, join again", "bad");
  $("rejoin").classList.remove("hidden");
  me.id = null;
}

function backToJoin() {
  Net.close();
  $("joined-screen").classList.add("hidden");
  $("join-screen").classList.remove("hidden");
  $("join").disabled = false;
  setText("join-msg", "");
}

// ---------- sending position ----------

function sendPosition() {
  if (!Net.isOpen()) return;

  const fix = Sensors.gps;
  if (!fix) {
    setText("last-sent", "waiting for GPS...", "warn");
    return;
  }

  seq++;
  const heading = me.role === "hunter" ? Sensors.heading : null;
  Net.sendPosition(seq, fix.lat, fix.lon, heading);

  const age = Math.round((Date.now() - fix.time) / 1000);
  setText("last-sent", "#" + seq + (age > 5 ? " (GPS " + age + " s old)" : ""), age > 5 ? "warn" : "good");
}

// ---------- showing stuff ----------

function showGps(fix) {
  const acc = Math.round(fix.accuracy);
  const cls = acc <= 15 ? "good" : acc <= 30 ? "warn" : "bad";
  setText("gps", fix.lat.toFixed(5) + ", " + fix.lon.toFixed(5) + " ±" + acc + " m", cls);
}

function showHeading(deg) {
  setText("heading", Math.round(deg) + "° " + Sensors.directionName(deg), "good");
}

function showPlayers(list) {
  const ul = $("players");
  ul.innerHTML = "";
  for (const p of list) {
    const li = document.createElement("li");
    li.textContent = p.name + " (" + p.role + ")" + (p.id === me.id ? " ← you" : "");
    ul.appendChild(li);
  }
}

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
$("join").addEventListener("click", onJoinClick);
$("rejoin").addEventListener("click", backToJoin);

})();
