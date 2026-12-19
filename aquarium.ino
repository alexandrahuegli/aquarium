#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <ArduinoOTA.h>
#include <time.h>
#include "secrets.h"

// Hardware: drive the LED strip through a suitable MOSFET or LED-strip driver.
// Do not connect an LED strip directly to an ESP32 GPIO.
constexpr bool ENABLE_LIGHT = true;
constexpr bool ENABLE_FEEDER = true;
static_assert(ENABLE_LIGHT || ENABLE_FEEDER, "Enable the light, feeder, or both.");

constexpr uint8_t LED_PIN = 3;
constexpr uint8_t MOTOR_PINS[] = {10, 7, 6, 5}; // ULN2003 IN1, IN2, IN3, IN4
constexpr uint32_t MOTOR_STEP_INTERVAL_MS = 10; // about 3 RPM at 2048 steps/rev
constexpr uint32_t MOTOR_PAUSE_MS = 500;
constexpr uint32_t MOTOR_RELEASE_MS = 3000;
constexpr uint16_t DEFAULT_FEED_STEPS = 64;
constexpr bool TEST_MODE = false; // Set true only for an empty-hopper test.
constexpr bool ENABLE_SHAKE = false; // Try true after the new carousel turns freely.
constexpr uint32_t TEST_FEED_INTERVAL_MS = 30000;

WebServer server(80);
Preferences feederPreferences;
uint16_t feedSteps = DEFAULT_FEED_STEPS;
bool autoFeedEnabled = true;
uint32_t lastFeedMs = 0;
uint32_t lastTestFeedMs = 0;
uint32_t lastScheduledFeedKey = 0;
bool skipNextFeed = false;
bool feederStorageReady = false;
bool otaReady = false;
bool hasFed = false;
uint32_t lastMotorStepMs = 0;
uint32_t motorReleaseMs = 0;
uint32_t pauseUntilMs = 0;
int16_t stepsRemaining = 0;
int8_t motorDirection = 1;
uint8_t motorPhase = 0;
uint8_t feedStage = 0;
bool motorBusy = false;
bool feedInProgress = false;
bool motorPowered = false;

const char FEEDER_PAGE[] PROGMEM = R"HTML(
<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Aquarium feeder</title>
<style>
body{font:1rem system-ui,sans-serif;max-width:32rem;margin:auto;padding:1rem;line-height:1.5}
button,input{font:inherit;padding:.55rem;margin:.3rem}button{min-height:2.75rem}
input{width:5rem}fieldset{margin:1rem 0}#message{min-height:1.5rem}
</style>
<h1>Aquarium feeder</h1>
<p id="status" aria-live="polite">Loading status…</p>
<p id="message" role="status"></p>
<button onclick="action('/feed')">Feed now</button>
<button onclick="action('/skip')">Skip next automatic feed</button>
<button onclick="action('/unskip')">Cancel skip</button>
<button onclick="action('/start')">Start automatic feeding</button>
<button onclick="action('/stop')">Stop automatic feeding</button>
<fieldset><legend>Manual steps</legend>
<label for="manualSteps">Steps</label><input id="manualSteps" type="number" min="1" max="200" value="1">
<button onclick="step('rev')">Backward</button><button onclick="step('fwd')">Forward</button>
</fieldset>
<fieldset><legend>Portion</legend>
<label for="steps">Feed steps</label><input id="steps" type="number" min="1" max="200">
<button onclick="save()">Save portion</button>
</fieldset>
<button onclick="action('/reset')">Reset settings</button>
<script>
const statusEl=document.getElementById('status');
const messageEl=document.getElementById('message');
let settingsLoaded=false;
function duration(seconds){const h=Math.floor(seconds/3600),m=Math.floor(seconds%3600/60),s=seconds%60;return `${h}h ${m}m ${s}s`}
async function refresh(){
 try{const r=await fetch('/status.json');if(!r.ok)throw Error(await r.text());
 const d=await r.json();statusEl.textContent=`${d.feeding?'Feeding now':d.active?'Automatic feeding on':'Automatic feeding off'}. ${d.testMode?'Test: feeding every 30 seconds.':'Next slot: '+d.nextSlot+'.'} Clock: ${d.clockReady?'synced':'waiting for Wi-Fi/NTP'}. ${d.skipNext?'Next automatic feed will be skipped.':''} Last feed: ${d.hasFed?duration(d.sinceSeconds)+' ago':'none since startup'}. ${d.testMode&&d.active?'Next test feed: '+duration(d.nextSeconds)+'.':''}`;
 if(!settingsLoaded){document.getElementById('steps').value=d.steps;settingsLoaded=true}
 }catch(e){statusEl.textContent=`Status unavailable: ${e.message}`}
}
async function action(path){try{const r=await fetch(path,{method:'POST'});if(!r.ok)throw Error(await r.text());messageEl.textContent=await r.text();if(path==='/reset')settingsLoaded=false;await refresh()}catch(e){messageEl.textContent=e.message}}
function step(dir){const count=document.getElementById('manualSteps').value;action(`/step?dir=${dir}&count=${encodeURIComponent(count)}`)}
function save(){const s=document.getElementById('steps').value;action(`/set?steps=${encodeURIComponent(s)}`)}
refresh();setInterval(refresh,8000);
</script></html>
)HTML";

// Start conservatively. This is the maximum PWM level during the 09:00-18:00
// period, not the percentage of the daytime period.
constexpr uint8_t MAX_BRIGHTNESS_PERCENT = 20;

constexpr uint32_t PWM_FREQUENCY_HZ = 1000;
constexpr uint8_t PWM_RESOLUTION_BITS = 12;
constexpr uint32_t PWM_MAX_DUTY = (1UL << PWM_RESOLUTION_BITS) - 1;
constexpr uint32_t MAX_DUTY =
    (PWM_MAX_DUTY * MAX_BRIGHTNESS_PERCENT) / 100;


// Europe/Oslo, including daylight-saving time changes.
const char *TIME_ZONE = "CET-1CEST,M3.5.0,M10.5.0/3";
const char *NTP_SERVER_1 = "pool.ntp.org";
const char *NTP_SERVER_2 = "time.nist.gov";

constexpr uint32_t MORNING_START_SECONDS = 9UL * 60UL * 60UL;
constexpr uint32_t MORNING_END_SECONDS = 10UL * 60UL * 60UL;
constexpr uint32_t EVENING_START_SECONDS = 18UL * 60UL * 60UL;
constexpr uint32_t EVENING_END_SECONDS = 19UL * 60UL * 60UL;
constexpr uint32_t RAMP_DURATION_SECONDS = 60UL * 60UL;

constexpr uint32_t SCHEDULE_UPDATE_INTERVAL_MS = 1000;
constexpr uint32_t WIFI_STATUS_LOG_INTERVAL_MS = 10000;

// Any time before this is treated as "not synchronized yet".
constexpr time_t MIN_VALID_EPOCH = 1700000000;

uint32_t lastScheduleUpdateMs = 0;
uint32_t lastWifiStatusLogMs = 0;
uint32_t lastAppliedDuty = UINT32_MAX;
int lastReportedWifiStatus = -1;
bool pwmReady = false;

bool wifiCredentialsAreConfigured() {
  return strlen(WIFI_SSID) > 0 &&
         strlen(WIFI_PASSWORD) > 0 &&
         strcmp(WIFI_SSID, "YOUR_WIFI_SSID") != 0 &&
         strcmp(WIFI_PASSWORD, "YOUR_WIFI_PASSWORD") != 0;
}

void releaseMotor() {
  for (uint8_t pin : MOTOR_PINS) {
    digitalWrite(pin, LOW);
  }
  motorPowered = false;
}

void writeMotorPhase() {
  // Two coils at a time. Physical order: IN1, IN2, IN3, IN4.
  constexpr uint8_t PHASES[] = {0b0011, 0b0110, 0b1100, 0b1001};
  const uint8_t pattern = PHASES[motorPhase];
  for (uint8_t index = 0; index < 4; ++index) {
    digitalWrite(MOTOR_PINS[index], (pattern >> index) & 1);
  }
  motorPowered = true;
}

void beginMove(int16_t count) {
  stepsRemaining = abs(count);
  motorDirection = count > 0 ? 1 : -1;
  motorBusy = true;
  lastMotorStepMs = millis() - MOTOR_STEP_INTERVAL_MS;
}

void beginFeed() {
  feedInProgress = true;
  feedStage = 0;
  lastTestFeedMs = millis();
  beginMove(feedSteps);
}

void finishFeed(uint32_t now) {
  feedInProgress = false;
  lastFeedMs = now;
  hasFed = true;
}

void serviceMotor(uint32_t now) {
  if (motorBusy && stepsRemaining > 0 &&
      now - lastMotorStepMs >= MOTOR_STEP_INTERVAL_MS) {
    lastMotorStepMs = now;
    motorPhase = (motorPhase + (motorDirection > 0 ? 1 : 3)) % 4;
    writeMotorPhase();
    --stepsRemaining;
    motorReleaseMs = now;
    if (stepsRemaining == 0) {
      motorBusy = false;
      if (feedInProgress) {
        if (ENABLE_SHAKE) {
          ++feedStage;
          pauseUntilMs = now + MOTOR_PAUSE_MS;
        } else {
          finishFeed(now);
        }
      }
    }
  }

  if (ENABLE_SHAKE && feedInProgress && !motorBusy &&
      static_cast<int32_t>(now - pauseUntilMs) >= 0) {
    if (feedStage == 10) {
      finishFeed(now);
    } else {
      const int16_t shakeSteps[] = {20, -40, 20};
      beginMove(shakeSteps[(feedStage - 1) % 3]);
    }
  }

  if (motorPowered && !motorBusy && !feedInProgress &&
      now - motorReleaseMs >= MOTOR_RELEASE_MS) {
    releaseMotor();
  }
}

bool parseNumber(const String &value, uint32_t maximum, uint32_t *number) {
  if (value.isEmpty()) {
    return false;
  }
  uint32_t parsed = 0;
  for (char digit : value) {
    if (digit < '0' || digit > '9') {
      return false;
    }
    parsed = parsed * 10 + (digit - '0');
    if (parsed > maximum) {
      return false;
    }
  }
  *number = parsed;
  return true;
}

bool setSkipNextFeed(bool skip) {
  if (!feederStorageReady || feederPreferences.putBool("skipNext", skip) != 1) {
    return false;
  }
  skipNextFeed = skip;
  return true;
}

String nextScheduledSlot(time_t wallTime) {
  if (wallTime < MIN_VALID_EPOCH) {
    return "waiting for clock";
  }
  struct tm localTime;
  localtime_r(&wallTime, &localTime);
  const int minuteOfDay = localTime.tm_hour * 60 + localTime.tm_min;
  if (minuteOfDay < 9 * 60 + 30) {
    return "today 09:30";
  }
  if (minuteOfDay < 18 * 60 + 30) {
    return "today 18:30";
  }
  return "tomorrow 09:30";
}

void sendStatus() {
  const uint32_t now = millis();
  time_t wallTime;
  time(&wallTime);
  const uint32_t elapsedMs = now - lastTestFeedMs;
  const uint32_t nextSeconds =
      elapsedMs >= TEST_FEED_INTERVAL_MS ? 0 :
      (TEST_FEED_INTERVAL_MS - elapsedMs) / 1000;
  String json = "{\"active\":";
  json += autoFeedEnabled ? "true" : "false";
  json += ",\"feeding\":";
  json += feedInProgress ? "true" : "false";
  json += ",\"hasFed\":";
  json += hasFed ? "true" : "false";
  json += ",\"sinceSeconds\":" + String(hasFed ? (now - lastFeedMs) / 1000 : 0);
  json += ",\"testMode\":";
  json += TEST_MODE ? "true" : "false";
  json += ",\"clockReady\":";
  json += wallTime >= MIN_VALID_EPOCH ? "true" : "false";
  json += ",\"skipNext\":";
  json += skipNextFeed ? "true" : "false";
  json += ",\"nextSlot\":\"" + nextScheduledSlot(wallTime) + "\"";
  json += ",\"nextSeconds\":" + String(nextSeconds);
  json += ",\"steps\":" + String(feedSteps) + "}";
  server.send(200, "application/json", json);
}

void setupFeederServer() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html; charset=utf-8", FEEDER_PAGE);
  });
  server.on("/status.json", HTTP_GET, sendStatus);
  server.on("/feed", HTTP_POST, []() {
    if (motorBusy || feedInProgress) {
      server.send(409, "text/plain", "Motor is busy");
      return;
    }
    if (!setSkipNextFeed(true)) {
      server.send(503, "text/plain", "Could not save skip; feed not started");
      return;
    }
    beginFeed();
    server.send(200, "text/plain", "Feeding started; next automatic feed skipped");
  });
  server.on("/skip", HTTP_POST, []() {
    if (!setSkipNextFeed(true)) {
      server.send(503, "text/plain", "Could not save skip");
      return;
    }
    server.send(200, "text/plain", "Next automatic feed will be skipped");
  });
  server.on("/unskip", HTTP_POST, []() {
    if (!setSkipNextFeed(false)) {
      server.send(503, "text/plain", "Could not cancel skip");
      return;
    }
    server.send(200, "text/plain", "Skip cancelled");
  });
  server.on("/start", HTTP_POST, []() {
    autoFeedEnabled = true;
    lastTestFeedMs = millis();
    server.send(200, "text/plain", "Automatic feeding started");
  });
  server.on("/stop", HTTP_POST, []() {
    autoFeedEnabled = false;
    server.send(200, "text/plain", "Automatic feeding stopped");
  });
  server.on("/step", HTTP_POST, []() {
    uint32_t count;
    if (motorBusy || feedInProgress) {
      server.send(409, "text/plain", "Motor is busy");
    } else if (!parseNumber(server.arg("count"), 200, &count) || count == 0 ||
               (server.arg("dir") != "fwd" && server.arg("dir") != "rev")) {
      server.send(400, "text/plain", "Use dir=fwd or rev and count=1..200");
    } else {
      beginMove(server.arg("dir") == "fwd" ? count : -static_cast<int16_t>(count));
      server.send(200, "text/plain", "Manual movement started");
    }
  });
  server.on("/set", HTTP_POST, []() {
    uint32_t steps;
    if (!parseNumber(server.arg("steps"), 200, &steps) || steps == 0) {
      server.send(400, "text/plain", "Use 1..200 steps");
      return;
    }
    feedSteps = steps;
    server.send(200, "text/plain", "Portion saved until restart");
  });
  server.on("/reset", HTTP_POST, []() {
    if (!setSkipNextFeed(false)) {
      server.send(503, "text/plain", "Could not reset skip");
      return;
    }
    feedSteps = DEFAULT_FEED_STEPS;
    autoFeedEnabled = true;
    lastTestFeedMs = millis();
    server.send(200, "text/plain", "Default portion restored");
  });
  server.begin();
}

uint32_t interpolateDuty(uint32_t from, uint32_t to, uint32_t elapsed,
                         uint32_t duration) {
  const int64_t change = static_cast<int64_t>(to) - from;
  const int64_t duty = static_cast<int64_t>(from) +
                       (change * elapsed) / duration;
  return static_cast<uint32_t>(duty);
}

uint32_t dutyForSecondsSinceMidnight(uint32_t secondsSinceMidnight) {
  if (secondsSinceMidnight < MORNING_START_SECONDS ||
      secondsSinceMidnight >= EVENING_END_SECONDS) {
    return 0;
  }

  if (secondsSinceMidnight < MORNING_END_SECONDS) {
    return interpolateDuty(0, MAX_DUTY,
                           secondsSinceMidnight - MORNING_START_SECONDS,
                           RAMP_DURATION_SECONDS);
  }

  if (secondsSinceMidnight < EVENING_START_SECONDS) {
    return MAX_DUTY;
  }

  return interpolateDuty(MAX_DUTY, 0,
                          secondsSinceMidnight - EVENING_START_SECONDS,
                          RAMP_DURATION_SECONDS);
}

bool readLocalTime(struct tm *localTime) {
  time_t now;
  time(&now);

  if (now < MIN_VALID_EPOCH) {
    return false;
  }

  localtime_r(&now, localTime);
  return true;
}

void updateFeederSchedule(uint32_t now) {
  if (!autoFeedEnabled || motorBusy || feedInProgress) {
    return;
  }

  if (TEST_MODE) {
    if (now - lastTestFeedMs >= TEST_FEED_INTERVAL_MS) {
      if (skipNextFeed) {
        if (setSkipNextFeed(false)) {
          lastTestFeedMs = now;
        } else {
          Serial.println("Could not consume skip; test feed remains paused.");
        }
      } else {
        beginFeed();
      }
    }
    return;
  }

  struct tm localTime;
  if (!readLocalTime(&localTime)) {
    return;
  }

  const bool morning = localTime.tm_hour == 9 && localTime.tm_min == 30;
  const bool evening = localTime.tm_hour == 18 && localTime.tm_min == 30;
  if (!morning && !evening) {
    return;
  }

  const uint32_t feedKey =
      static_cast<uint32_t>(localTime.tm_year) * 1000UL +
      static_cast<uint32_t>(localTime.tm_yday) * 2UL + (evening ? 2 : 1);
  if (feedKey == lastScheduledFeedKey) {
    return;
  }

  // Record the slot before moving so a reboot during this minute cannot
  // repeat the scheduled portion.
  if (feederPreferences.putUInt("lastSlot", feedKey) != sizeof(feedKey)) {
    Serial.println("Could not save feed slot; reboot may repeat this portion.");
  }
  lastScheduledFeedKey = feedKey;
  if (skipNextFeed) {
    if (!setSkipNextFeed(false)) {
      Serial.println("Could not clear skipped feed; check storage.");
    }
  } else {
    beginFeed();
  }
}

void applyDuty(uint32_t duty) {
  if (!pwmReady || duty == lastAppliedDuty) {
    return;
  }

  // The BC337/MOSFET stage is inverted: GPIO HIGH turns the LEDs off.
  const uint32_t gpioDuty = PWM_MAX_DUTY - duty;
  if (ledcWrite(LED_PIN, gpioDuty)) {
    lastAppliedDuty = duty;
  } else {
    Serial.println("PWM write failed; keeping the previous output level.");
  }
}

void reportWiFiDisconnect(arduino_event_id_t event,
                         arduino_event_info_t info) {
  if (event != ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    return;
  }

  const uint8_t reason = info.wifi_sta_disconnected.reason;
  Serial.print("Wi-Fi disconnect reason ");
  Serial.print(reason);
  Serial.print(" (\"");
  Serial.print(WiFi.disconnectReasonName(
      static_cast<wifi_err_reason_t>(reason)));
  Serial.println("\")");
}

void reportVisibleWiFiNetworks() {
  Serial.println("Scanning for visible Wi-Fi networks.");
  const int16_t networkCount = WiFi.scanNetworks();

  if (networkCount == WIFI_SCAN_FAILED) {
    Serial.println("Wi-Fi scan failed.");
    return;
  }

  Serial.printf("Wi-Fi scan found %d network(s).\n", networkCount);
  for (int16_t index = 0; index < networkCount; ++index) {
    Serial.printf("  %s | RSSI %d dBm | channel %d | auth %d\n",
                  WiFi.SSID(index).c_str(), WiFi.RSSI(index),
                  WiFi.channel(index),
                  static_cast<int>(WiFi.encryptionType(index)));
  }
  WiFi.scanDelete();
}

void beginWiFiConnection() {
  Serial.println("Starting Wi-Fi connection.");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void startOTA() {
  if (otaReady || WiFi.status() != WL_CONNECTED) {
    return;
  }
  if (strlen(OTA_PASSWORD) < 12 ||
      strcmp(OTA_PASSWORD, "YOUR_UNIQUE_OTA_PASSWORD") == 0) {
    Serial.println("Set a unique OTA_PASSWORD in secrets.h to enable OTA.");
    return;
  }
  ArduinoOTA.setHostname("aquarium-esp32c3");
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() {
    if (ENABLE_FEEDER) {
      releaseMotor();
      motorBusy = false;
      feedInProgress = false;
    }
    Serial.println("OTA update started.");
  });
  ArduinoOTA.onEnd([]() { Serial.println("OTA update finished."); });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("OTA update error: %u\n", error);
  });
  ArduinoOTA.begin();
  otaReady = true;
  Serial.println("OTA ready on the local network.");
}

void maintainWiFi() {
  if (!wifiCredentialsAreConfigured()) {
    return;
  }

  const uint8_t status = WiFi.status();
  const bool statusChanged =
      static_cast<int>(status) != lastReportedWifiStatus;
  const bool statusLogDue =
      millis() - lastWifiStatusLogMs >= WIFI_STATUS_LOG_INTERVAL_MS;

  if (!statusChanged && !statusLogDue) {
    return;
  }

  lastReportedWifiStatus = status;
  lastWifiStatusLogMs = millis();

  if (status == WL_CONNECTED) {
    Serial.print("Wi-Fi connected. IP address: ");
    Serial.println(WiFi.localIP());
    return;
  }

  Serial.printf("Wi-Fi not connected; status %u. Auto-reconnect is enabled.\n",
                status);
}

void updateSchedule() {
  if (TEST_MODE) {
    applyDuty(MAX_DUTY);
    return;
  }

  struct tm localTime;
  if (!readLocalTime(&localTime)) {
    // Fail dark until the clock is known. This prevents an unsynchronized
    // reboot from turning the aquarium light on at the wrong time.
    applyDuty(0);
    return;
  }

  const uint32_t secondsSinceMidnight =
      static_cast<uint32_t>(localTime.tm_hour) * 60UL * 60UL +
      static_cast<uint32_t>(localTime.tm_min) * 60UL +
      static_cast<uint32_t>(localTime.tm_sec);

  applyDuty(dutyForSecondsSinceMidnight(secondsSinceMidnight));
}

void setup() {
  Serial.begin(115200);

  if (ENABLE_FEEDER) {
    for (uint8_t pin : MOTOR_PINS) {
      pinMode(pin, OUTPUT);
    }
    releaseMotor();
    lastTestFeedMs = millis();
    feederStorageReady = feederPreferences.begin("feeder", false);
    if (feederStorageReady) {
      lastScheduledFeedKey = feederPreferences.getUInt("lastSlot", 0);
      skipNextFeed = feederPreferences.getBool("skipNext", false);
    } else {
      Serial.println("Could not open feeder storage; scheduled feeds may repeat after reboot.");
    }
  }

  if (ENABLE_LIGHT) {
    pwmReady = ledcAttach(LED_PIN, PWM_FREQUENCY_HZ, PWM_RESOLUTION_BITS);
    if (pwmReady) {
      applyDuty(TEST_MODE ? MAX_DUTY : 0);
    } else {
      Serial.println("Could not attach PWM to GPIO 3.");
    }
  }

  if (!wifiCredentialsAreConfigured()) {
    Serial.println("Set WIFI_SSID and WIFI_PASSWORD before uploading.");
    Serial.println("Wi-Fi is required for scheduled feeding and normal light timing.");
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.onEvent(reportWiFiDisconnect,
               ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

  // Configure NTP before starting the Wi-Fi connection.
  configTzTime(TIME_ZONE, NTP_SERVER_1, NTP_SERVER_2);
  reportVisibleWiFiNetworks();
  beginWiFiConnection();
  if (ENABLE_FEEDER) {
    setupFeederServer();
  }
  Serial.println("Waiting for Wi-Fi/NTP time synchronization.");
}

void loop() {
  if (ENABLE_FEEDER) {
    server.handleClient();
  }
  maintainWiFi();
  startOTA();
  if (otaReady && WiFi.status() == WL_CONNECTED) {
    ArduinoOTA.handle();
  }

  const uint32_t now = millis();
  if (ENABLE_FEEDER) {
    serviceMotor(now);
    updateFeederSchedule(now);
  }

  if (ENABLE_LIGHT && now - lastScheduleUpdateMs >= SCHEDULE_UPDATE_INTERVAL_MS) {
    lastScheduleUpdateMs = now;
    updateSchedule();
  }

  delay(1);
}
