// Caught button and round screens (SIG-12).
// Needs net.js and join.js loaded first.
//
// Shows round status screens inside #game-screen for:
//   - waiting for round to start
//   - round started (with timer + two-tap "I'm caught" button for hiders)
//   - out-of-area warning banner
//   - disqualified screen
//   - round over with win / lose outcome

(() => {

const $ = (id) => document.getElementById(id);

const REASON_TEXT = {
  all_hiders_caught: "All hiders were caught.",
  all_hiders_eliminated: "No active hiders remain.",
  no_active_hiders: "No active hiders remain.",
  timeout: "Time ran out.",
  time_up: "Time ran out.",
  seeker_disqualified: "The hunter was disqualified.",
  seeker_disconnected: "The hunter disconnected."
};

let roundTimer = null;
let roundEndsAt = null;
let roundTotalSec = null;
let confirmTimer = null;
let confirmingCaught = false;
let isCaught = false;
let isDisqualified = false;

function setText(id, text, cls) {
  $(id).textContent = text;
  $(id).className = cls || "";
}

function showOnly(activeId) {
  const screens = ["screen-waiting", "screen-round", "screen-dq", "screen-round-over"];
  for (const id of screens) {
    $(id).classList.toggle("hidden", id !== activeId);
  }
}

function formatTime(sec) {
  const s = Math.max(0, Math.ceil(sec));
  const m = Math.floor(s / 60);
  const rem = s % 60;
  return String(m).padStart(2, "0") + ":" + String(rem).padStart(2, "0");
}

function stopTimer() {
  clearInterval(roundTimer);
  roundTimer = null;
  roundEndsAt = null;
  roundTotalSec = null;
}

function clearCaughtConfirm() {
  clearTimeout(confirmTimer);
  confirmTimer = null;
  confirmingCaught = false;
  $("caught-btn").classList.remove("confirming");
  if (!isCaught && !isDisqualified) {
    $("caught-btn").textContent = "I'm caught";
  }
}

function updateTimer() {
  if (roundEndsAt === null) return;
  const left = Math.max(0, (roundEndsAt - Date.now()) / 1000);
  const cls = left <= 30 ? "timer-hero bad" : left <= 60 ? "timer-hero warn" : "timer-hero";
  setText("round-timer", formatTime(left), cls);

  const bar = $("round-bar");
  if (roundTotalSec > 0) {
    const pct = Math.max(0, Math.min(100, (left / roundTotalSec) * 100));
    bar.style.width = pct + "%";
    bar.className = "bar-fill" + (left <= 30 ? " bad" : left <= 60 ? " warn" : "");
  }
  if (left <= 0) stopTimer();
}

function hideAreaWarning() {
  $("area-warning").classList.add("hidden");
}

// ---------- server events ----------

function onJoined() {
  stopTimer();
  isCaught = false;
  isDisqualified = false;
  hideAreaWarning();
  if (window.SignalscopeRoster) window.SignalscopeRoster.clearStates();

  $("game-screen").classList.remove("hidden");
  showOnly("screen-waiting");
}

function onRoundStart(data) {
  if (window.Me.id === null) return;

  stopTimer();
  isCaught = false;
  isDisqualified = false;
  hideAreaWarning();
  if (window.SignalscopeRoster) window.SignalscopeRoster.clearStates();

  const isHider = window.Me.role === "hider";
  $("caught-btn").classList.toggle("hidden", !isHider);
  $("caught-btn").disabled = false;
  $("caught-btn").textContent = "I'm caught";
  setText("round-status", isHider ? "Hide! Stay inside bounds." : "Hunt! Follow the sonar.", "round-directive");

  if (data && data.duration !== null) {
    roundTotalSec = data.duration;
    roundEndsAt = Date.now() + data.duration * 1000;
    updateTimer();
    roundTimer = setInterval(updateTimer, 1000);
  } else {
    setText("round-timer", "-", "timer-hero");
    $("round-bar").style.width = "100%";
    $("round-bar").className = "bar-fill";
  }

  clearCaughtConfirm();
  showOnly("screen-round");
}

function onCaught(playerId) {
  if (window.SignalscopeRoster) window.SignalscopeRoster.setPlayerState(playerId, "CAUGHT");
  if (playerId !== window.Me.id) return;

  isCaught = true;
  $("caught-btn").disabled = true;
  $("caught-btn").textContent = "Caught";
  setText("round-status", "Caught — waiting for round end.", "round-directive bad");
}

function onAreaWarn(secondsLeft) {
  if (window.Me.id === null || isDisqualified) return;

  const msg = secondsLeft !== null
    ? "Return inside the play area within " + Math.ceil(secondsLeft) + " s or you'll be disqualified."
    : "Return inside the play area immediately or you'll be disqualified.";
  setText("area-warning-text", msg, "warn-text");
  $("area-warning").classList.remove("hidden");
}

function onAreaClear() {
  hideAreaWarning();
}

function onDisqualified(playerId) {
  if (window.SignalscopeRoster) window.SignalscopeRoster.setPlayerState(playerId, "DQ");
  if (playerId !== window.Me.id) return;

  isDisqualified = true;
  hideAreaWarning();
  $("caught-btn").disabled = true;
  showOnly("screen-dq");
}

function onRoundEnd(data) {
  if (window.Me.id === null) return;

  stopTimer();
  hideAreaWarning();

  const winner = data ? data.winner : "";
  const reason = data ? data.reason : "";
  const won =
    (window.Me.role === "hunter" && winner === "hunter") ||
    (window.Me.role === "hider" && (winner === "hiders" || winner === "hider"));

  const card = $("screen-round-over");
  card.classList.remove("panel-win", "panel-danger");
  if (winner) {
    card.classList.add(won ? "panel-win" : "panel-danger");
    setText("round-outcome", won ? "You Win" : "You Lose", won ? "outcome good" : "outcome bad");
  } else {
    setText("round-outcome", "Round Over", "outcome");
  }

  setText("round-reason", REASON_TEXT[reason] || reason || "The round has ended.", "outcome-reason");
  showOnly("screen-round-over");
}

function resetGame() {
  stopTimer();
  isCaught = false;
  isDisqualified = false;
  hideAreaWarning();
  $("game-screen").classList.add("hidden");
}

// ---------- actions ----------

function onCaughtClick() {
  if (!Net.isOpen() || window.Me.role !== "hider" || isCaught || isDisqualified) return;

  // Two-tap guard so a running hider doesn't accidentally tag themselves out.
  if (!confirmingCaught) {
    confirmingCaught = true;
    $("caught-btn").classList.add("confirming");
    $("caught-btn").textContent = "Tap again to confirm caught";
    confirmTimer = setTimeout(clearCaughtConfirm, 3000);
    return;
  }

  clearCaughtConfirm();
  $("caught-btn").disabled = true;
  $("caught-btn").textContent = "Sending...";
  Net.sendCaught();
}

// ---------- wire up ----------

$("caught-btn").addEventListener("click", onCaughtClick);
$("rejoin").addEventListener("click", resetGame);

Net.on("onJoined", onJoined);
Net.on("onRoundStart", onRoundStart);
Net.on("onCaught", onCaught);
Net.on("onAreaWarn", onAreaWarn);
Net.on("onAreaClear", onAreaClear);
Net.on("onDisqualified", onDisqualified);
Net.on("onRoundEnd", onRoundEnd);
Net.on("onClose", resetGame);

})();
