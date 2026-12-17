// Sonar beep for the hunter (SIG-11).
// Needs net.js and join.js loaded first.
//
// While joined as hunter, asks the server for sonar every 2 s and plays a
// Web Audio beep whose rate speeds up as distance shrinks, with a higher
// pitch when facing the nearest hider.

(() => {

const SONAR_EVERY_MS = 2000;
const MIN_DIST_M = 5;      // fastest beep at or below this distance
const MAX_DIST_M = 100;    // slowest beep at or above this distance
const MIN_BEEP_MS = 180;
const MAX_BEEP_MS = 1500;
const FACING_HZ = 880;     // higher pitch when facing the hider
const AWAY_HZ = 440;       // lower pitch when facing away
const BEEP_SEC = 0.08;
// GPS is off by a few meters, so up close the direction to the hider is
// basically random. Under this we just say "very close" and use the high tone.
const VERY_CLOSE_M = 10;

const $ = (id) => document.getElementById(id);

let requestTimer = null;
let beepTimer = null;
let audioCtx = null;
let muted = false;
let latest = { distance: null, facing: false };

function setText(id, text, cls) {
  $(id).textContent = text;
  $(id).className = cls || "";
}

// ---------- Web Audio ----------

// Mobile browsers only allow audio after a user tap.
function unlockAudio() {
  const Ctx = window.AudioContext || window.webkitAudioContext;
  if (!Ctx) return;
  if (!audioCtx) audioCtx = new Ctx();
  if (audioCtx.state === "suspended") audioCtx.resume().catch(() => {});
}

function playBeep(facing) {
  if (muted || !audioCtx || audioCtx.state !== "running") return;

  const now = audioCtx.currentTime;
  const osc = audioCtx.createOscillator();
  const gain = audioCtx.createGain();

  osc.type = facing ? "triangle" : "sine";
  osc.frequency.setValueAtTime(facing ? FACING_HZ : AWAY_HZ, now);

  gain.gain.setValueAtTime(0.001, now);
  gain.gain.exponentialRampToValueAtTime(0.25, now + 0.01);
  gain.gain.exponentialRampToValueAtTime(0.001, now + BEEP_SEC);

  osc.connect(gain);
  gain.connect(audioCtx.destination);
  osc.start(now);
  osc.stop(now + BEEP_SEC + 0.01);
}

// Shorter distance -> shorter delay between beeps.
function beepIntervalMs(distance) {
  const clamped = Math.max(MIN_DIST_M, Math.min(MAX_DIST_M, distance));
  const t = (clamped - MIN_DIST_M) / (MAX_DIST_M - MIN_DIST_M);
  return Math.round(MIN_BEEP_MS + t * (MAX_BEEP_MS - MIN_BEEP_MS));
}

function stopBeepLoop() {
  clearTimeout(beepTimer);
  beepTimer = null;
}

function flashRing(facing) {
  const ring = $("sonar-ring");
  ring.classList.remove("facing", "away", "pulse");
  ring.classList.add(facing ? "facing" : "away", "pulse");
  setTimeout(() => ring.classList.remove("pulse"), 140);
}

function scheduleNextBeep() {
  stopBeepLoop();
  if (latest.distance === null || window.Me.role !== "hunter" || window.Me.id === null) {
    return;
  }

  playBeep(latest.facing);
  flashRing(latest.facing);
  const delay = beepIntervalMs(latest.distance);
  beepTimer = setTimeout(scheduleNextBeep, delay);
}

// ---------- sonar lifecycle ----------

function requestSonar() {
  if (!Net.isOpen() || window.Me.role !== "hunter" || window.Me.id === null) return;
  Net.sendSonar();
}

function onJoined() {
  if (window.Me.role !== "hunter") {
    $("sonar-screen").classList.add("hidden");
    return;
  }

  latest = { distance: null, facing: false };
  setText("sonar-dist", "waiting...", "warn");
  setText("sonar-facing", "-", "");
  setText("sonar-rate", "-", "");
  $("sonar-screen").classList.remove("hidden");

  requestSonar();
  clearInterval(requestTimer);
  requestTimer = setInterval(requestSonar, SONAR_EVERY_MS);
}

function onSonar(data) {
  if (window.Me.role !== "hunter" || window.Me.id === null) return;

  const veryClose = data.distance !== null && data.distance < VERY_CLOSE_M;
  if (veryClose) data = { distance: data.distance, facing: true };
  latest = data;

  if (data.distance === null) {
    setText("sonar-dist", "no hider signal", "warn");
    setText("sonar-facing", "-", "");
    setText("sonar-rate", "paused", "warn");
    stopBeepLoop();
    return;
  }

  const interval = beepIntervalMs(data.distance);
  setText("sonar-dist", Math.round(data.distance) + " m", "sonar-dist-hero " + (data.distance <= 15 ? "good" : ""));
  if (veryClose) setText("sonar-facing", "very close!", "good");
  else setText("sonar-facing", data.facing ? "yes (within 30°)" : "no", data.facing ? "good" : "warn");
  setText("sonar-rate", (interval / 1000).toFixed(2) + " s", "");

  const pct = Math.round((1 - (Math.max(MIN_DIST_M, Math.min(MAX_DIST_M, data.distance)) - MIN_DIST_M) / (MAX_DIST_M - MIN_DIST_M)) * 100);
  const bar = $("sonar-bar");
  bar.style.width = Math.max(8, pct) + "%";
  bar.className = "bar-fill" + (data.facing ? " facing" : "");

  if (beepTimer === null) {
    scheduleNextBeep();
  }
}

function stopSonar() {
  clearInterval(requestTimer);
  requestTimer = null;
  stopBeepLoop();
  latest = { distance: null, facing: false };
  $("sonar-screen").classList.add("hidden");
}

function toggleMute() {
  unlockAudio();
  muted = !muted;
  $("sonar-mute").textContent = muted ? "Unmute sonar" : "Mute sonar";
}

// ---------- wire up ----------

$("join").addEventListener("click", unlockAudio);
$("sonar-mute").addEventListener("click", toggleMute);
$("rejoin").addEventListener("click", stopSonar);

Net.on("onJoined", onJoined);
Net.on("onSonar", onSonar);
Net.on("onClose", stopSonar);

})();
