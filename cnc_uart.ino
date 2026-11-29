#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <FastAccelStepper.h>

// ---------------- PIN DEFINITIONS (ESP32-C3 SuperMini) ----------------
constexpr int PIN_STEP = 5;
constexpr int PIN_EN   = 6;
constexpr int PIN_DIR  = 7;
constexpr int PIN_STOP = 10; // Active-LOW hardware E-Stop button

constexpr int UART_RX_PIN = 3;
constexpr int UART_TX_PIN = 4;
constexpr long UART_BAUD  = 115200;

// ---------------- MOTOR & MICROSTEPPING CONFIG ----------------
// 200 full steps/rev * 8 microsteps = 1600 (change to 3200 if set to 1/16 step)
constexpr uint32_t STEPS_PER_REV = 1600;
constexpr uint32_t ACCEL_ST_S2   = 10000;
constexpr uint32_t STATE_PUSH_MS = 250;

// ---------------- WI-FI CONFIG ----------------
const char* AP_SSID = "RotorFacing_CNC";
const char* AP_PASS = "12345678";

FastAccelStepperEngine engine;
FastAccelStepper* stepper = nullptr;

HardwareSerial linkSerial(1);
WebServer httpServer(80);

// ---------------- STATE MACHINE ----------------
enum Mode {
  MODE_MANUAL,
  MODE_AUTO
};

enum AutoTask {
  TASK_NONE,
  TASK_ALIGN_NEAR,   // Moving to nearest-to-home point before starting cut
  TASK_FEED_TO_FAR   // Feeding smoothly from current/near point to farthest point
};

Mode mode = MODE_MANUAL;
AutoTask autoTask = TASK_NONE;
volatile bool stopLatched = false;

// Speed in RPM
int currentRpm = 120;
constexpr int MIN_RPM = 5;
constexpr int MAX_RPM = 600;
constexpr int RPM_STEP = 10;

// Manual step jog size (for manual positioning)
long manualJogSteps = 400;

// Recorded points & Home-relative ordering
bool hasPt1 = false;
bool hasPt2 = false;
long pt1 = 0;
long pt2 = 0;
long nearHomePt = 0; // Recorded point closer to Home (0)
long farHomePt  = 0; // Recorded point farther from Home (0)

// Resume / Save tracking
bool hasResumePos = false;
long resumePos = 0;
bool wasMidFeedPass = false;

String lastEvent = "BOOT";

void IRAM_ATTR isrStop() {
  stopLatched = true;
}

bool isStopped() {
  return stopLatched || (digitalRead(PIN_STOP) == LOW);
}

long currentPos() {
  return stepper ? stepper->getCurrentPosition() : 0;
}

uint32_t rpmToHz(int rpm) {
  uint32_t hz = (uint32_t)(((uint64_t)rpm * STEPS_PER_REV) / 60ULL);
  return max<uint32_t>(hz, 20);
}

void applyRpm(int newRpm) {
  currentRpm = constrain(newRpm, MIN_RPM, MAX_RPM);
  if (stepper) {
    stepper->setSpeedInHz(rpmToHz(currentRpm));
    stepper->applySpeedAcceleration();
  }
}

void computeNearestAndFarthest() {
  if (!hasPt1 || !hasPt2) return;
  if (labs(pt1) <= labs(pt2)) {
    nearHomePt = pt1;
    farHomePt  = pt2;
  } else {
    nearHomePt = pt2;
    farHomePt  = pt1;
  }
}

bool isBetweenNearAndFar(long pos) {
  long lo = min(nearHomePt, farHomePt);
  long hi = max(nearHomePt, farHomePt);
  return (pos >= lo && pos <= hi);
}

String buildStateLine(const char* tag) {
  long pos = currentPos();
  long target = stepper ? stepper->targetPos() : pos;
  bool moving = stepper ? stepper->isRunning() : false;

  char buf[300];
  snprintf(
    buf, sizeof(buf),
    "%s:TAG=%s,STOP=%d,MODE=%s,TASK=%d,MOV=%d,RPM=%d,POS=%ld,TGT=%ld,PT1=%d:%ld,PT2=%d:%ld,NEAR=%ld,FAR=%ld,SAVED=%d:%ld",
    tag,
    lastEvent.c_str(),
    isStopped() ? 1 : 0,
    (mode == MODE_AUTO) ? "AUTO" : "MANUAL",
    (int)autoTask,
    moving ? 1 : 0,
    currentRpm,
    pos,
    target,
    hasPt1 ? 1 : 0, pt1,
    hasPt2 ? 1 : 0, pt2,
    nearHomePt,
    farHomePt,
    hasResumePos ? 1 : 0, resumePos
  );
  return String(buf);
}

void emitUartState(const char* tag = "STATE") {
  linkSerial.println(buildStateLine(tag));
}

void triggerPriorityStop(const char* reason) {
  stopLatched = true;

  // If stopped mid-auto pass, remember exact stopped coordinate so user knows where it halted
  if (mode == MODE_AUTO && autoTask == TASK_FEED_TO_FAR) {
    resumePos = currentPos();
    hasResumePos = true;
    wasMidFeedPass = true;
  }

  autoTask = TASK_NONE;
  mode = MODE_MANUAL;

  if (stepper) {
    stepper->forceStopAndNewPosition(currentPos());
  }

  lastEvent = String("STOP_") + reason;
  emitUartState("ALERT");
}

void setHome() {
  autoTask = TASK_NONE;
  mode = MODE_MANUAL;
  if (stepper) {
    stepper->forceStopAndNewPosition(0);
  }
  hasPt1 = false;
  hasPt2 = false;
  pt1 = 0;
  pt2 = 0;
  nearHomePt = 0;
  farHomePt = 0;
  hasResumePos = false;
  wasMidFeedPass = false;
  lastEvent = "HOME_0";
  emitUartState("ACK");
}

void recordPoint() {
  long pos = currentPos();
  if (!hasPt1) {
    pt1 = pos;
    hasPt1 = true;
    lastEvent = "REC_PT1";
  } else if (!hasPt2) {
    pt2 = pos;
    hasPt2 = true;
    computeNearestAndFarthest();
    lastEvent = "REC_PT2";
  } else {
    pt1 = pos;
    pt2 = pos;
    hasPt1 = true;
    hasPt2 = false;
    wasMidFeedPass = false;
    hasResumePos = false;
    lastEvent = "REREC_PT1";
  }
  emitUartState("ACK");
}

void enterManualMode() {
  if (mode == MODE_AUTO) {
    long pos = currentPos();
    if (stepper && stepper->isRunning()) {
      stepper->forceStopAndNewPosition(pos);
    }
    if (autoTask == TASK_FEED_TO_FAR) {
      resumePos = pos;
      hasResumePos = true;
      wasMidFeedPass = true;
      lastEvent = "MAN_PAUSED_PASS";
    } else {
      lastEvent = "MODE_MANUAL";
    }
    autoTask = TASK_NONE;
  } else {
    lastEvent = "MODE_MANUAL";
  }
  mode = MODE_MANUAL;
  emitUartState("ACK");
}

void saveManualPosition() {
  long pos = currentPos();
  if (hasPt1 && hasPt2) {
    long lo = min(nearHomePt, farHomePt);
    long hi = max(nearHomePt, farHomePt);
    pos = constrain(pos, lo, hi);
  }
  resumePos = pos;
  hasResumePos = true;
  wasMidFeedPass = true;
  lastEvent = "SAVED_POS";
  emitUartState("ACK");
}

void moveManualJog(long delta) {
  if (!stepper || delta == 0 || isStopped()) return;
  enterManualMode();
  stepper->move(delta);
  lastEvent = (delta > 0) ? "MAN_FWD" : "MAN_BWD";
  emitUartState("ACK");
}

void returnBackwardToNear() {
  if (isStopped() || !stepper) {
    lastEvent = "ERR_STOPPED";
    emitUartState("ERR");
    return;
  }

  enterManualMode();
  wasMidFeedPass = false;
  hasResumePos = false;

  long dest = (hasPt1 && hasPt2) ? nearHomePt : 0;
  stepper->moveTo(dest);
  lastEvent = "RETURN_NEAR";
  emitUartState("ACK");
}

void startAutoOneWayPass() {
  if (isStopped() || !stepper) {
    lastEvent = "ERR_STOPPED";
    emitUartState("ERR");
    return;
  }
  if (!hasPt1 || !hasPt2 || nearHomePt == farHomePt) {
    lastEvent = "ERR_NEED_2_PTS";
    emitUartState("ERR");
    return;
  }

  computeNearestAndFarthest();
  mode = MODE_AUTO;

  // Case 1: Resuming from a stopped/paused mid-pass or a saved Manual position
  if (hasResumePos && isBetweenNearAndFar(resumePos)) {
    long diff = resumePos - currentPos();
    hasResumePos = false;
    wasMidFeedPass = false;

    if (diff != 0) {
      // Move smoothly to saved/resume spot first, then Task Manager feeds to farHomePt
      autoTask = TASK_ALIGN_NEAR;
      stepper->moveTo(resumePos);
      lastEvent = "AUTO_TO_SAVED";
    } else {
      autoTask = TASK_FEED_TO_FAR;
      stepper->moveTo(farHomePt);
      lastEvent = "AUTO_RESUME_FAR";
    }
    emitUartState("ACK");
    return;
  }

  // Case 2: Fresh Auto start -> go to Nearest-to-Home point first, then feed to Farthest
  hasResumePos = false;
  wasMidFeedPass = false;

  if (currentPos() != nearHomePt) {
    autoTask = TASK_ALIGN_NEAR;
    stepper->moveTo(nearHomePt);
    lastEvent = "AUTO_ALIGN_NEAR";
  } else {
    autoTask = TASK_FEED_TO_FAR;
    stepper->moveTo(farHomePt);
    lastEvent = "AUTO_FEED_FAR";
  }
  emitUartState("ACK");
}

String executeCommand(String line, const char* src) {
  line.trim();
  line.toUpperCase();
  if (line.length() == 0) return buildStateLine("STATE");

  // 1. Highest priority: STOP always executes immediately
  if (line == "STOP" || line == "X") {
    triggerPriorityStop(src);
    return buildStateLine("ALERT");
  }

  if (line == "CLRSTOP" || line == "CLEAR_STOP") {
    if (digitalRead(PIN_STOP) == HIGH) {
      stopLatched = false;
      lastEvent = "STOP_CLEARED";
      emitUartState("ACK");
      return buildStateLine("ACK");
    } else {
      lastEvent = "ESTOP_PIN_ACTIVE";
      emitUartState("ERR");
      return buildStateLine("ERR");
    }
  }

  // Allow RPM adjustments anytime
  if (line == "RPM+" || line == "RPM_UP") {
    applyRpm(currentRpm + RPM_STEP);
    lastEvent = "RPM_INC";
    emitUartState("ACK");
    return buildStateLine("ACK");
  } else if (line == "RPM-" || line == "RPM_DN") {
    applyRpm(currentRpm - RPM_STEP);
    lastEvent = "RPM_DEC";
    emitUartState("ACK");
    return buildStateLine("ACK");
  } else if (line.startsWith("RPM:")) {
    int val = line.substring(4).toInt();
    if (val > 0) applyRpm(val);
    lastEvent = "RPM_SET";
    emitUartState("ACK");
    return buildStateLine("ACK");
  }

  if (isStopped()) {
    lastEvent = "SYSTEM_STOPPED";
    emitUartState("ERR");
    return buildStateLine("ERR");
  }

  if (line == "H" || line == "HOME") {
    setHome();
  } else if (line == "R" || line == "REC" || line == "RECORD") {
    recordPoint();
  } else if (line == "M" || line == "MANUAL") {
    enterManualMode();
  } else if (line == "S" || line == "SAVE") {
    saveManualPosition();
  } else if (line == "A" || line == "AUTO" || line == "AUTO_START") {
    startAutoOneWayPass();
  } else if (line == "RET" || line == "BACK" || line == "RETURN_NEAR") {
    returnBackwardToNear();
  } else if (line.startsWith("F") || line.startsWith("FWD")) {
    long inc = manualJogSteps;
    int colon = line.indexOf(':');
    if (colon > 0) inc = labs(line.substring(colon + 1).toInt());
    moveManualJog(inc);
  } else if (line.startsWith("B") || line.startsWith("BWD")) {
    long inc = manualJogSteps;
    int colon = line.indexOf(':');
    if (colon > 0) inc = labs(line.substring(colon + 1).toInt());
    moveManualJog(-inc);
  } else if (line == "STATE" || line == "STATUS" || line == "POS") {
    emitUartState("STATE");
  } else {
    lastEvent = "BAD_CMD";
    emitUartState("ERR");
    return buildStateLine("ERR");
  }

  return buildStateLine("ACK");
}

// ---------------- MOBILE HTML CONTROL PAGE ----------------
const char MOBILE_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no" />
  <title>Rotor Facing Remote</title>
  <style>
    * { box-sizing: border-box; touch-action: manipulation; }
    body {
      margin: 0; padding: 14px;
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      background: #0c0e12; color: #f3f4f6;
    }
    .wrap { max-width: 520px; margin: 0 auto; }
    h1 { font-size: 1.15rem; margin: 0 0 10px; font-weight: 700; }
    .readout {
      display: grid; grid-template-columns: repeat(3, 1fr); gap: 8px;
      margin-bottom: 10px;
    }
    .card {
      background: #161a22; border: 1px solid #272e3d; border-radius: 10px;
      padding: 10px; text-align: center;
    }
    .card .lbl { font-size: 0.72rem; color: #94a3b8; text-transform: uppercase; }
    .card .val { font-size: 1.15rem; font-weight: 800; margin-top: 2px; font-family: monospace; }
    .panel {
      background: #161a22; border: 1px solid #272e3d; border-radius: 10px;
      padding: 10px; margin-top: 10px;
      font-family: monospace; font-size: 0.78rem; line-height: 1.4; word-break: break-word;
    }
    .stop-btn {
      width: 100%; padding: 18px; font-size: 1.15rem; font-weight: 800;
      letter-spacing: 0.04em; color: #fff; background: #dc2626;
      border: none; border-radius: 12px; margin-bottom: 10px; cursor: pointer;
    }
    .stop-btn:active { background: #991b1b; }
    .row { display: flex; align-items: center; gap: 8px; margin-bottom: 10px; }
    .row input {
      width: 100px; padding: 10px; border-radius: 8px;
      border: 1px solid #334155; background: #0f172a; color: #f8fafc; font-size: 1rem;
    }
    .grid { display: grid; grid-template-columns: 1fr 1fr; gap: 10px; }
    button.ctrl {
      padding: 15px 10px; font-size: 0.96rem; font-weight: 700;
      border-radius: 10px; border: 1px solid #303848;
      background: #1f2532; color: #f8fafc; cursor: pointer;
    }
    button.ctrl:active { background: #334155; }
    .primary { background: #15803d !important; border-color: #22c55e !important; }
    .ret { background: #0369a1 !important; border-color: #38bdf8 !important; }
    .warn { background: #b45309 !important; border-color: #f59e0b !important; }
    .info { background: #1d4ed8 !important; border-color: #3b82f6 !important; }
    .span2 { grid-column: span 2; }
  </style>
</head>
<body>
  <div class="wrap">
    <h1>Rotor Facing CNC — Smooth Pass Controller</h1>

    <button class="stop-btn" onclick="sendCmd('STOP')">EMERGENCY STOP</button>

    <div class="readout">
      <div class="card"><div class="lbl">Position</div><div class="val" id="vPos">0</div></div>
      <div class="card"><div class="lbl">Target</div><div class="val" id="vTgt">0</div></div>
      <div class="card"><div class="lbl">Speed RPM</div><div class="val" id="vRpm">120</div></div>
    </div>

    <div class="grid" style="margin-bottom:10px;">
      <button class="ctrl" onclick="sendCmd('RPM-')">RPM -10</button>
      <button class="ctrl" onclick="sendCmd('RPM+')">RPM +10</button>
    </div>

    <div class="row">
      <label for="jogVal" style="font-size:0.88rem;color:#cbd5e1;">Manual Jog Steps:</label>
      <input id="jogVal" type="number" min="1" max="100000" value="400" />
    </div>

    <div class="grid">
      <button class="ctrl warn" onclick="sendCmd('CLRSTOP')">Clear Stop</button>
      <button class="ctrl info" onclick="sendCmd('HOME')">Home (Set 0)</button>

      <button class="ctrl" onclick="sendDir('BWD')">◀ Manual Bwd</button>
      <button class="ctrl" onclick="sendDir('FWD')">Manual Fwd ▶</button>

      <button class="ctrl" onclick="sendCmd('REC')">Record Bound</button>
      <button class="ctrl" onclick="sendCmd('MANUAL')">Manual Mode</button>

      <button class="ctrl warn" onclick="sendCmd('SAVE')">Save Pos</button>
      <button class="ctrl ret" onclick="sendCmd('RETURN_NEAR')">◀ Go Backward (Near)</button>

      <button class="ctrl primary span2" onclick="sendCmd('AUTO_START')">AUTO START (Near → Far)</button>
    </div>

    <div class="panel" id="stateBox">Connecting...</div>
  </div>

  <script>
    const stateBox = document.getElementById('stateBox');

    function parseAndRender(txt) {
      stateBox.textContent = txt;
      const getVal = (k) => {
        const m = txt.match(new RegExp(k + '=([^,]+)'));
        return m ? m[1] : null;
      };
      const pos = getVal('POS');
      const tgt = getVal('TGT');
      const rpm = getVal('RPM');
      if (pos !== null) document.getElementById('vPos').textContent = pos;
      if (tgt !== null) document.getElementById('vTgt').textContent = tgt;
      if (rpm !== null) document.getElementById('vRpm').textContent = rpm;
    }

    async function sendCmd(cmd) {
      try {
        const r = await fetch('/cmd?c=' + encodeURIComponent(cmd), { cache: 'no-store' });
        parseAndRender(await r.text());
      } catch (e) {
        stateBox.textContent = 'ERR: ' + e.message;
      }
    }

    function sendDir(dir) {
      const v = parseInt(document.getElementById('jogVal').value, 10);
      const steps = (!isNaN(v) && v > 0) ? v : 400;
      sendCmd(dir + ':' + steps);
    }

    async function pollState() {
      try {
        const r = await fetch('/state', { cache: 'no-store' });
        if (r.ok) parseAndRender(await r.text());
      } catch (_) {}
    }

    setInterval(pollState, 350);
    pollState();
  </script>
</body>
</html>
)rawliteral";

void setupWebServer() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS,6);

  httpServer.on("/", []() {
    httpServer.send_P(200, "text/html", MOBILE_HTML);
  });

  httpServer.on("/cmd", []() {
    String c = httpServer.arg("c");
    String resp = executeCommand(c, "WIFI_WEB");
    httpServer.send(200, "text/plain", resp);
  });

  httpServer.on("/state", []() {
    httpServer.send(200, "text/plain", buildStateLine("STATE"));
  });

  httpServer.begin();
}

void setup() {
  pinMode(PIN_STOP, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_STOP), isrStop, FALLING);

  linkSerial.begin(UART_BAUD, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);

  engine.init();
  stepper = engine.stepperConnectToPin(PIN_STEP);
  if (stepper) {
    stepper->setDirectionPin(PIN_DIR);
    stepper->setEnablePin(PIN_EN, false); // Active-LOW enable for DRV8825
    stepper->setAutoEnable(false);
    stepper->setAcceleration(ACCEL_ST_S2);
    applyRpm(currentRpm);
    stepper->setCurrentPosition(0);
  }

  setupWebServer();

  lastEvent = "READY";
  emitUartState("BOOT");
}

void loop() {
  // 1. Highest-priority STOP check
  if (isStopped()) {
    triggerPriorityStop("PIN_OR_FLAG");
  }

  // 2. Poll UART commands
  while (linkSerial.available() > 0) {
    String line = linkSerial.readStringUntil('\n');
    executeCommand(line, "UART");
    if (isStopped()) break;
  }

  // 3. Handle mobile HTML web UI & API requests
  httpServer.handleClient();

  // 4. Auto one-way pass state progression (Near -> Far, then stop at Far)
  if (!isStopped() && mode == MODE_AUTO && stepper && !stepper->isRunning()) {
    if (autoTask == TASK_ALIGN_NEAR) {
      // Reached start/saved point -> now feed smoothly all the way to farHomePt
      autoTask = TASK_FEED_TO_FAR;
      stepper->moveTo(farHomePt);
      lastEvent = "AUTO_FEED_FAR";
      emitUartState("STATE");
    } else if (autoTask == TASK_FEED_TO_FAR) {
      // Reached farthest point -> stop here and wait for user
      autoTask = TASK_NONE;
      mode = MODE_MANUAL;
      lastEvent = "AUTO_AT_FAR_DONE";
      emitUartState("ACK");
    }
  }

  // 5. Periodic UART state push
  static uint32_t lastPushMs = 0;
  if (millis() - lastPushMs >= STATE_PUSH_MS) {
    lastPushMs = millis();
    emitUartState("STATE");
  }
}