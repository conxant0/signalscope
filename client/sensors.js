// GPS and compass for the phone. Used by the game page and sensors.html.
//
// Usage:
//   Sensors.start({ onGps, onGpsError, onHeading, onCompassStatus })
// It must be called from a button tap, because iPhones only show the
// motion permission prompt after the user taps something.
//
// The latest values are also kept in Sensors.gps and Sensors.heading
// so other code can just read them.

const Sensors = {
  gps: null,      // { lat, lon, accuracy, time } or null until the first fix
  heading: null,  // degrees, 0 = north, clockwise. null until we get one
  headingSource: null
};

Sensors.start = function (cb) {
  cb = cb || {};
  Sensors._startGps(cb);
  return Sensors._startCompass(cb);
};

// ---------- GPS ----------

Sensors._startGps = function (cb) {
  if (!("geolocation" in navigator)) {
    if (cb.onGpsError) cb.onGpsError({ code: 0, message: "not supported" });
    return;
  }

  // watchPosition keeps giving us new fixes as the phone moves
  navigator.geolocation.watchPosition(
    (pos) => {
      const c = pos.coords;
      Sensors.gps = {
        lat: c.latitude,
        lon: c.longitude,
        accuracy: c.accuracy,
        time: Date.now()
      };
      if (cb.onGps) cb.onGps(Sensors.gps);
    },
    (err) => {
      if (cb.onGpsError) cb.onGpsError(err);
    },
    {
      enableHighAccuracy: true, // use real GPS, not just wifi/cell guess
      maximumAge: 0,            // don't reuse an old cached fix
      timeout: 15000
    }
  );
};

// turns a geolocation error into something readable
Sensors.gpsErrorText = function (err) {
  // 1 = denied, 2 = no signal, 3 = took too long
  const msgs = {
    0: "GPS not supported on this browser",
    1: "location permission denied (check browser/site settings)",
    2: "position unavailable (try outside)",
    3: "GPS timed out, still trying..."
  };
  return msgs[err.code] || err.message;
};

// ---------- Compass ----------

Sensors._startCompass = async function (cb) {
  const status = (text, ok) => { if (cb.onCompassStatus) cb.onCompassStatus(text, ok); };

  // iPhones need a permission prompt, and it only works after a button tap
  if (typeof DeviceOrientationEvent !== "undefined" &&
      typeof DeviceOrientationEvent.requestPermission === "function") {
    try {
      const answer = await DeviceOrientationEvent.requestPermission();
      if (answer !== "granted") {
        status("motion permission denied", false);
        return;
      }
    } catch (e) {
      status("motion permission error: " + e.message, false);
      return;
    }
  }

  status("waiting for compass...", null);

  const got = (deg, source) => {
    // the browser assumes the phone is held upright, so add the screen rotation
    const screenAngle = (screen.orientation && screen.orientation.angle) || 0;
    Sensors.heading = (deg + screenAngle + 360) % 360;
    Sensors.headingSource = source;
    if (cb.onHeading) cb.onHeading(Sensors.heading, source);
  };

  // android: this event gives heading relative to real north
  window.addEventListener("deviceorientationabsolute", (e) => {
    if (e.alpha !== null) got(360 - e.alpha, "absolute (android)");
  });

  window.addEventListener("deviceorientation", (e) => {
    if (e.webkitCompassHeading !== undefined) {
      // iphone gives a proper compass heading directly
      got(e.webkitCompassHeading, "webkitCompassHeading (iOS)");
    } else if (e.absolute && e.alpha !== null) {
      got(360 - e.alpha, "absolute alpha");
    } else if (Sensors.heading === null && e.alpha !== null) {
      // not tied to north, only useful as a fallback
      status("only relative heading (not north-based)", false);
    }
  });

  // if nothing shows up after a few seconds the phone probably has no compass
  setTimeout(() => {
    if (Sensors.heading === null) status("no compass data (no sensor or blocked)", false);
  }, 4000);
};

Sensors.directionName = function (deg) {
  const names = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"];
  return names[Math.round(deg / 45) % 8];
};
