// Sonar beep for the hunter (SIG-11).
// Needs net.js and join.js loaded first.
//
// During a round, asks the server for sonar every 1 s and plays a Web Audio
// beep whose rate speeds up as distance shrinks, with a higher pitch when
// facing the nearest hider.

(() => {

const SONAR_EVERY_MS = 1000;
const MIN_DIST_M = 2;      // fastest beep at or below this distance
const MAX_DIST_M = 12;     // slowest beep at or above this distance
const MIN_BEEP_MS = 140;
const MAX_BEEP_MS = 1600;
const MIN_GAIN = 0.12;     // quieter when far
const MAX_GAIN = 0.38;     // louder when close
const FACING_HZ = 880;     // higher pitch when facing the hider
const AWAY_HZ = 440;       // lower pitch when facing away
const BEEP_SEC = 0.08;
// GPS is off by a few meters, so up close the direction to the hider is
// basically random. Under this we just say "very close" and use the high tone.
const VERY_CLOSE_M = 5;

const $ = (id) => document.getElementById(id);

let requestTimer = null;
let beepTimer = null;
let audioCtx = null;
let muted = false;
let latest = { distance: null, facing: false };

function setEl(id, text, cls) {
  const el = $(id);
  if (!el) return;
  el.textContent = text;
  el.className = cls || "";
}

function setMeter(litCount, facing) {
  const wrap = $("sonar-ticks");
  if (!wrap) return;
  const segs = wrap.children;
  for (let i = 0; i < segs.length; i++) {
    const on = i < litCount;
    segs[i].className = "sonar-seg" + (on ? (facing ? " on facing" : " on") : "");
  }
}

// ---------- Web Audio ----------

// Mobile browsers only allow audio after a user tap.
function unlockAudio() {
  const Ctx = window.AudioContext || window.webkitAudioContext;
  if (!Ctx) return;
  if (!audioCtx) audioCtx = new Ctx();
  if (audioCtx.state === "suspended") audioCtx.resume().catch(() => {});
}

function closeness(distance) {
  const clamped = Math.max(MIN_DIST_M, Math.min(MAX_DIST_M, distance));
  return 1 - (clamped - MIN_DIST_M) / (MAX_DIST_M - MIN_DIST_M);
}

function playBeep(facing, distance) {
  if (muted || !audioCtx || audioCtx.state !== "running") return;

  const now = audioCtx.currentTime;
  const osc = audioCtx.createOscillator();
  const gain = audioCtx.createGain();
  const peak = MIN_GAIN + closeness(distance) * (MAX_GAIN - MIN_GAIN);

  osc.type = facing ? "triangle" : "sine";
  osc.frequency.setValueAtTime(facing ? FACING_HZ : AWAY_HZ, now);

  gain.gain.setValueAtTime(0.001, now);
  gain.gain.exponentialRampToValueAtTime(peak, now + 0.01);
  gain.gain.exponentialRampToValueAtTime(0.001, now + BEEP_SEC);

  osc.connect(gain);
  gain.connect(audioCtx.destination);
  osc.start(now);
  osc.stop(now + BEEP_SEC + 0.01);
}

// Shorter distance -> shorter delay between beeps.
function beepIntervalMs(distance) {
  const t = 1 - closeness(distance);
  return Math.round(MIN_BEEP_MS + t * (MAX_BEEP_MS - MIN_BEEP_MS));
}

function stopBeepLoop() {
  clearTimeout(beepTimer);
  beepTimer = null;
}

function flashRing(facing) {
  const ring = $("sonar-ring");
  if (!ring) return;
  ring.classList.remove("facing", "away", "pulse");
  ring.classList.add(facing ? "facing" : "away", "pulse");
  setTimeout(() => ring.classList.remove("pulse"), 130);
}

function scheduleNextBeep() {
  stopBeepLoop();
  if (latest.distance === null || window.Me.role !== "hunter" || window.Me.id === null) {
    return;
  }

  playBeep(latest.facing, latest.distance);
  flashRing(latest.facing);
  const delay = beepIntervalMs(latest.distance);
  beepTimer = setTimeout(scheduleNextBeep, delay);
}

// ---------- sonar lifecycle ----------

function requestSonar() {
  if (!Net.isOpen() || window.Me.role !== "hunter" || window.Me.id === null) return;
  Net.sendSonar();
}

function resetSonarDisplay(label, rateLabel) {
  setEl("sonar-dist", label, "sonar-dist-hero is-idle");
  setEl("sonar-facing", "Standby", "tag");
  setEl("sonar-rate", rateLabel, "sonar-rate-val");
  const ring = $("sonar-ring");
  if (ring) ring.classList.remove("facing", "away", "pulse");
  setMeter(0, false);
}

function stopSonar() {
  clearInterval(requestTimer);
  requestTimer = null;
  stopBeepLoop();
  latest = { distance: null, facing: false };
  resetSonarDisplay("Waiting...", "-");
  $("sonar-screen").classList.add("hidden");
}

function onJoined() {
  // Server only returns distances while a round is running, so wait for ROUND_START.
  stopSonar();
}

function onRoundStart() {
  if (window.Me.role !== "hunter" || window.Me.id === null) return;
  resetSonarDisplay("Waiting...", "-");
  $("sonar-screen").classList.remove("hidden");
  clearInterval(requestTimer);
  requestSonar();
  requestTimer = setInterval(requestSonar, SONAR_EVERY_MS);
}

function onRoundEnd() {
  if (window.Me.role !== "hunter") return;
  stopSonar();
}

function onSonar(data) {
  if (window.Me.role !== "hunter" || window.Me.id === null) return;

  const veryClose = data.distance !== null && data.distance < VERY_CLOSE_M;
  if (veryClose) data = { distance: data.distance, facing: true };
  latest = data;

  if (data.distance === null) {
    resetSonarDisplay("No hider signal", "paused");
    stopBeepLoop();
    return;
  }

  const interval = beepIntervalMs(data.distance);
  setEl("sonar-dist", Math.round(data.distance) + " m", "sonar-dist-hero" + (data.distance <= 5 ? " good" : ""));
  if (veryClose) {
    setEl("sonar-facing", "Very close!", "tag good");
  } else {
    setEl("sonar-facing", data.facing ? "Facing (±45°)" : "Not facing", "tag " + (data.facing ? "good" : "warn"));
  }
  setEl("sonar-rate", (interval / 1000).toFixed(2) + " s", "sonar-rate-val");

  const pct = Math.round(closeness(data.distance) * 100);
  setMeter(Math.max(1, Math.round(pct / 10)), data.facing);

  const ring = $("sonar-ring");
  if (ring) {
    ring.classList.toggle("facing", data.facing);
    ring.classList.toggle("away", !data.facing);
  }

  if (beepTimer === null) {
    scheduleNextBeep();
  }
}

function toggleMute() {
  unlockAudio();
  muted = !muted;
  const btn = $("sonar-mute");
  btn.textContent = muted ? "Unmute sonar" : "Mute sonar";
  btn.classList.toggle("is-muted", muted);
}

// ---------- wire up ----------

$("join-form").addEventListener("submit", unlockAudio);
$("join").addEventListener("click", unlockAudio);
$("sonar-mute").addEventListener("click", toggleMute);
$("rejoin").addEventListener("click", stopSonar);

Net.on("onJoined", onJoined);
Net.on("onRoundStart", onRoundStart);
Net.on("onRoundEnd", onRoundEnd);
Net.on("onSonar", onSonar);
Net.on("onClose", stopSonar);

})();
