/*
 * Tiny Tamagotchi + NTP clock for the ESP32-C3 "supermini" board
 * with an onboard 0.42" SSD1306 OLED (72x40, I2C).
 *
 * Board pinout used here (verified against a known-working example):
 *   OLED SDA = GPIO5, OLED SCL = GPIO6 (no reset pin)
 *   Button   = GPIO9 (active LOW, BOOT button)
 *   LED      = GPIO8 (active LOW)
 *
 * First boot: board opens a WiFiManager access point named "PetC3".
 * Connect to it and enter your Wi-Fi credentials and timezone.
 * Holding the button for 3 seconds at power-on reopens that portal.
 */

#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <WiFiManager.h>
#include <time.h>
#include <esp_system.h>   // esp_random()
#include <ArduinoOTA.h>

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------
#define OLED_SDA        5
#define OLED_SCL        6
#define BUTTON_PIN      9
#define BUTTON_ACTIVE   LOW     // BOOT button on this board pulls to GND
#define LED_PIN         8

#define LED_ON          LOW     // blue LED on this board is active-low
#define LED_OFF         HIGH

#define AP_NAME         "PetC3"
#define OTA_HOSTNAME    "petc3"
#define OTA_PASSWORD    "petc3"
#define TZ_DEFAULT      "CET-1CEST,M3.5.0,M10.5.0/3"  // Europe/Warsaw, auto DST

#define OLED_WIDTH      72
#define OLED_HEIGHT     40
#define CLICK_WINDOW_MS 700    // max gap between clicks in a rapid sequence
#define HEART_MS        15000  // how long <3 stays on screen
#define DATE_MS         2000   // how long the 2-click date stays on screen
#define MESSAGE_MS      2000   // how long each click message stays
#define WIFI_OFFLINE_MS 120000 // no Wi-Fi this long -> OFFLINE label
#define CONTRAST_DAY    30
#define CONTRAST_NIGHT  10
#define BLINK_DAY_MS    5000
#define BLINK_NIGHT_MS  8000
#define BLINK_LEN_MS    200
#define FACE_SLOT_MIN   5      // wall-clock minutes per automatic face change

// 6 faces for each part of the day. Edit these to change the pet's moods.
// Index: 0=morning (05-09), 1=afternoon (10-14),
//        2=evening  (15-19), 3=night    (20-04)
static const char *const FACES[4][6] = {
  {"-_-", "o_o", "O_o", "^_^", "*_*", ">o<"},  // morning: waking up
  {"O_O", "o_O", "o.o", ">_<", "-_-", "^_^"},  // afternoon: busy
  {"^_^", "o_o", "O_o", "u_u", "<3", "-_-"},   // evening: winding down
  {"-.-", "-_-", "z_z", "Z_Z", "o_-", "Z_z"}   // night: asleep
};

static const char *const PERIOD_NAMES[4] = {
  "MORNING", "AFTERNOON", "EVENING", "NIGHT"
};

// If the display appears upside down, change U8G2_R0 to U8G2_R2.
U8G2_SSD1306_72X40_ER_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, OLED_SCL, OLED_SDA);

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
char   tz_posix[64]  = TZ_DEFAULT;
char   timeStr[6]    = "--:--";
char   dateStr[8]    = "-- --";
uint8_t currentHour  = 12;
uint8_t currentMinute = 0;
uint8_t  currentSet      = 1;      // cached faceSetForHour(currentHour)
uint8_t  faceIndex       = 0;      // face currently shown in the active set
uint16_t currentSlot     = 0xFFFF; // last wall-clock slot processed
uint8_t  faceBag[6]      = {0, 1, 2, 3, 4, 5};
uint8_t  bagPos          = 6;      // >=6 -> reshuffle on next draw
uint8_t  bagSet          = 0xFF;   // period this deck belongs to
uint8_t  lastFace        = 0xFF;   // avoid a repeat across reshuffles
uint8_t  oledContrast    = 0;      // last contrast written to the OLED
bool   timeReady     = false;
bool   lastPressed   = false;

unsigned long lastDrawMs     = 0;
unsigned long lastTimeMs     = 0;
unsigned long pressStartMs   = 0;
bool          holdHandled    = false;
bool          ledLatched     = false;
unsigned long ledOffAtMs     = 0;
unsigned long heartUntilMs   = 0;
unsigned long dateUntilMs    = 0;
unsigned long blinkUntilMs   = 0;
unsigned long blinkNextMs    = 2000;
uint8_t       blinkBurst     = 0;   // blinks left in the current burst
unsigned long messageUntilMs = 0;
const char  *messageText     = nullptr;
unsigned long wifiLostAtMs   = 0;
bool          wifiOffline    = false;
unsigned long lastClickMs    = 0;
uint8_t       rapidClicks    = 0;
uint8_t       indexBeforeClicks  = 0;  // face to restore after click surprises
uint8_t       bagBefore[6];            // deck snapshot while a click burst runs
uint8_t       bagPosBefore   = 6;
uint8_t       bagSetBefore   = 0xFF;

// millis() rolls over about every 49 days. Signed subtraction keeps deadline
// comparisons correct across that rollover.
inline bool reached(uint32_t now, uint32_t deadline) {
  return (int32_t)(now - deadline) >= 0;
}
inline bool pending(uint32_t now, uint32_t deadline) {
  return (int32_t)(now - deadline) < 0;
}

// Surprises restore the face from before a click burst, so also rewind the
// deck - otherwise those cards are consumed but never displayed.
void saveBag() {
  memcpy(bagBefore, faceBag, sizeof(faceBag));
  bagPosBefore = bagPos;
  bagSetBefore = bagSet;
}
void restoreBag() {
  memcpy(faceBag, bagBefore, sizeof(faceBag));
  bagPos = bagPosBefore;
  bagSet = bagSetBefore;
}

// ---------------------------------------------------------------------------
// WiFiManager helpers
// ---------------------------------------------------------------------------
bool buttonHeldAtBoot(uint32_t holdMs) {
  uint32_t start = millis();
  while (digitalRead(BUTTON_PIN) == BUTTON_ACTIVE && (millis() - start) < holdMs) {
    delay(10);
  }
  return (millis() - start) >= holdMs;
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
uint8_t faceSetForHour(uint8_t hour) {
  if (hour >= 5  && hour < 10) return 0;  // morning
  if (hour >= 10 && hour < 15) return 1;  // afternoon
  if (hour >= 15 && hour < 20) return 2;  // evening
  return 3;                               // night
}

bool isNightMode() {
  return currentHour >= 21 || currentHour < 5;   // 21:00–04:59
}

// Shuffled deck: all 6 faces appear before the deck is reshuffled.
void shuffleBag(uint8_t set) {
  for (uint8_t i = 0; i < 6; i++) faceBag[i] = i;
  for (uint8_t i = 5; i > 0; i--) {
    uint8_t j = (uint8_t)(esp_random() % (i + 1));
    uint8_t tmp = faceBag[i];
    faceBag[i] = faceBag[j];
    faceBag[j] = tmp;
  }
  // Avoid an immediate repeat when a fresh deck starts.
  if (faceBag[0] == lastFace) {
    uint8_t j = (uint8_t)(1 + (esp_random() % 5));
    uint8_t tmp = faceBag[0];
    faceBag[0] = faceBag[j];
    faceBag[j] = tmp;
  }
  bagPos = 0;
  bagSet = set;
}

uint8_t drawFromBag(uint8_t set) {
  if (bagPos >= 6 || bagSet != set) shuffleBag(set);
  uint8_t idx = faceBag[bagPos++];
  lastFace = idx;
  return idx;
}

// Irregular blink: 1 or 2 blinks (20% chance of a double), then a wait of
// roughly 5-7 s by day or 8-10 s at night, so it doesn't tick like a clock.
void updateBlink(uint32_t ms) {
  if (blinkBurst == 0 && reached(ms, blinkNextMs)) {
    blinkBurst = (esp_random() % 5 == 0) ? 2 : 1;
  }
  if (blinkBurst > 0 && reached(ms, blinkNextMs) && reached(ms, blinkUntilMs)) {
    blinkUntilMs = ms + BLINK_LEN_MS;
    blinkBurst--;
    if (blinkBurst > 0) {
      blinkNextMs = ms + BLINK_LEN_MS + 180;   // short gap before 2nd blink
    } else {
      uint32_t base = isNightMode() ? BLINK_NIGHT_MS : BLINK_DAY_MS;
      blinkNextMs = ms + base + BLINK_LEN_MS + (esp_random() % 2000);
    }
  }
}

void drawFace(uint32_t ms) {
  updateBlink(ms);

  if (messageText != nullptr && pending(ms, messageUntilMs)) {
    u8g2.setFont(u8g2_font_5x8_mr);       // fits longer messages on 72 px
    int w = (int)u8g2.getStrWidth(messageText);
    int y = OLED_HEIGHT / 2 + (u8g2.getAscent() + u8g2.getDescent()) / 2;
    u8g2.drawStr((OLED_WIDTH - w) / 2, y, messageText);
    return;
  }

  if (pending(ms, dateUntilMs)) {
    u8g2.setFont(u8g2_font_5x8_mr);
    int w = (int)u8g2.getStrWidth(dateStr);
    int y = OLED_HEIGHT / 2 + (u8g2.getAscent() + u8g2.getDescent()) / 2;
    u8g2.drawStr((OLED_WIDTH - w) / 2, y, dateStr);
    return;
  }

  uint8_t set = currentSet;

  // Draw the next face from the shuffled deck at each wall-clock slot.
  uint16_t slot = ((uint16_t)currentHour * 60 + currentMinute) / FACE_SLOT_MIN;
  if (slot != currentSlot) {
    currentSlot = slot;
    faceIndex = drawFromBag(set);
  }
  const char *face = FACES[set][faceIndex];

  if (pending(ms, blinkUntilMs)) {
    face = "-_-";                     // irregular blink, slower at night
  }
  if (pending(ms, heartUntilMs)) {
    face = "<3";                      // triple-click surprise (beats the blink)
  }

  u8g2.setFont(u8g2_font_inb16_mr);
  int w = (int)u8g2.getStrWidth(face);
  int y = OLED_HEIGHT / 2 + (u8g2.getAscent() + u8g2.getDescent()) / 2;
  u8g2.drawStr((OLED_WIDTH - w) / 2, y, face);
}

void drawScreen(uint32_t ms) {
  uint8_t wantContrast = isNightMode() ? CONTRAST_NIGHT : CONTRAST_DAY;
  if (wantContrast != oledContrast) {
    u8g2.setContrast(wantContrast);
    oledContrast = wantContrast;
  }

  u8g2.clearBuffer();
  drawFace(ms);

  // Small labels in the corners; the face sits clear in the middle.
  u8g2.setFont(u8g2_font_5x8_mr);
  u8g2.drawStr(0, 6, wifiOffline ? "OFFLINE"
                                : PERIOD_NAMES[currentSet]);
  u8g2.drawStr(0, OLED_HEIGHT - 2, timeReady ? timeStr : "--:--");

  u8g2.sendBuffer();
}

// ---------------------------------------------------------------------------
// Setup / loop
// ---------------------------------------------------------------------------
void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LED_OFF);

  u8g2.begin();
  u8g2.setContrast(CONTRAST_DAY);
  oledContrast = CONTRAST_DAY;

  // Hold the button for 3 s while powering on to reopen the setup portal.
  bool forcePortal = buttonHeldAtBoot(3000);

  WiFiManager wm;
  wm.setConfigPortalTimeout(180);
  wm.setConnectTimeout(15);   // fall back to portal if saved Wi-Fi is gone

  WiFiManagerParameter tzParam("tz", "Timezone (POSIX TZ)", tz_posix,
                               (int)sizeof(tz_posix));
  wm.addParameter(&tzParam);

  bool connected = forcePortal ? wm.startConfigPortal(AP_NAME)
                               : wm.autoConnect(AP_NAME);
  if (!connected) {
    delay(2000);
    ESP.restart();
  }

  strncpy(tz_posix, tzParam.getValue(), sizeof(tz_posix) - 1);
  tz_posix[sizeof(tz_posix) - 1] = '\0';
  if (tz_posix[0] == '\0') {
    strncpy(tz_posix, TZ_DEFAULT, sizeof(tz_posix) - 1);  // empty saved field
    tz_posix[sizeof(tz_posix) - 1] = '\0';
  }

  // configTzTime() starts SNTP and applies the POSIX TZ in the right order.
  // Plain configTime(0, 0, ...) would overwrite TZ with "UTC0DST" afterwards.
  configTzTime(tz_posix, "pool.ntp.org", "time.google.com");

  // OTA updates: pick the "petc3" network port in Arduino IDE, or set up an
  // espota upload target in PlatformIO with password OTA_PASSWORD.
  ArduinoOTA.setHostname(OTA_HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.begin();
}

void loop() {
  uint32_t ms = millis();

  ArduinoOTA.handle();

  // Refresh the local time once per second while connected; after 2 minutes
  // offline the top-left corner says OFFLINE instead of the period name.
  uint8_t wifiStatus = WiFi.status();
  if (wifiStatus == WL_CONNECTED) {
    wifiLostAtMs = 0;
    wifiOffline = false;
    if (ms - lastTimeMs >= 1000) {
      lastTimeMs = ms;
      struct tm ti;
      if (getLocalTime(&ti, 0) && ti.tm_year >= 120) {
        strftime(timeStr, sizeof(timeStr), "%H:%M", &ti);
        strftime(dateStr, sizeof(dateStr), "%a %d", &ti);
        currentHour = (uint8_t)ti.tm_hour;
        currentMinute = (uint8_t)ti.tm_min;
        currentSet = faceSetForHour(currentHour);
        timeReady = true;
      }
    }
  } else {
    if (wifiLostAtMs == 0) wifiLostAtMs = ms;
    if (ms - wifiLostAtMs >= WIFI_OFFLINE_MS) wifiOffline = true;
    timeReady = false;
  }

  // Short press draws the next face; 2 quick presses show the date for 2 s;
  // 3 show <3 for 15 s; 5/10/15/20 show escalating messages for 2 s each;
  // 5 s hold latches the LED.
  bool pressed = (digitalRead(BUTTON_PIN) == BUTTON_ACTIVE);

  if (pressed && !lastPressed) {
    pressStartMs = ms;
    holdHandled = false;
  }

  if (pressed && !holdHandled && (ms - pressStartMs >= 5000)) {
    holdHandled = true;
    rapidClicks = 0;
    ledLatched = !ledLatched;
    ledOffAtMs = 0;
    digitalWrite(LED_PIN, ledLatched ? LED_ON : LED_OFF);
  }

  if (!pressed && lastPressed && !holdHandled) {
    // Start a fresh sequence after a gap or after a hold.
    if (rapidClicks == 0 || (ms - lastClickMs) > CLICK_WINDOW_MS) {
      rapidClicks = 0;
      indexBeforeClicks = faceIndex;
      dateUntilMs = 0;
      saveBag();
    }
    lastClickMs = ms;
    rapidClicks++;
    faceIndex = drawFromBag(currentSet);  // next from the deck

    bool date = (rapidClicks == 2);
    bool heart = (rapidClicks == 3);
    const char *msg = nullptr;
    if (rapidClicks == 5)  msg = "stop, please";
    if (rapidClicks == 10) msg = "PLEASE!";
    if (rapidClicks == 15) msg = "stop....";
    if (rapidClicks == 20) msg = "Mnghhh!";

    if (date || heart || (msg != nullptr)) {
      restoreBag();                     // cards drawn during the burst never showed
    }
    if (date) {
      faceIndex = indexBeforeClicks;    // undo the two advances
      lastFace = faceIndex;
      dateUntilMs = ms + DATE_MS;
    }
    if (heart) {
      faceIndex = indexBeforeClicks;    // restore the face from before the clicks
      lastFace = faceIndex;
      dateUntilMs = 0;                  // heart replaces the date
      heartUntilMs = ms + HEART_MS;
    }
    if (msg != nullptr) {
      faceIndex = indexBeforeClicks;    // restore the face from before the clicks
      lastFace = faceIndex;
      dateUntilMs = 0;                  // message replaces the date
      heartUntilMs = 0;                 // message replaces the heart
      messageText = msg;
      messageUntilMs = ms + MESSAGE_MS;
      // Keep counting so 10/15/20 reach their own message. Only restart the
      // escalation after the last one.
      if (rapidClicks == 20) rapidClicks = 0;
    }
    if (!ledLatched) {
      digitalWrite(LED_PIN, LED_ON);    // feedback only when unlatched
      ledOffAtMs = ms + ((date || heart || (msg != nullptr)) ? 400 : 100);
    }
  }
  lastPressed = pressed;

  if (!ledLatched && ledOffAtMs != 0 && reached(ms, ledOffAtMs)) {
    digitalWrite(LED_PIN, LED_OFF);
    ledOffAtMs = 0;
  }

  if (ms - lastDrawMs >= 100) {
    lastDrawMs = ms;
    drawScreen(ms);
  }
}
