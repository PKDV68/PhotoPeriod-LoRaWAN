// Photoperiod (day/night) detector -> LoRaWAN (TTN)
// Board: XIAO ESP32S3 + Wio-SX1262 | RadioLib 7.x | Region EU868
// Merged from test1.ino (day/night logic, TCS34725, RGB LED) and radiotest.ino (TTN join).

#include <Wire.h>
#include <RadioLib.h>
#include <Preferences.h>   // ESP32 flash storage for the LoRaWAN DevNonce
#include "Adafruit_TCS34725.h"

// ================= SETTINGS =================
// Set to false for the real deployment (slow, polite to the network).
const bool TEST_MODE = true;

const float NIGHT_LUX = 10.0;          // below this = night (tune later)
const float DAY_LUX   = 50.0;          // above this = day   (tune later)
const int   CONFIRM_READINGS = 3;      // readings in a row before switching

const unsigned long READ_INTERVAL_MS      = TEST_MODE ? 2000UL   : 300000UL;   // 2 s test, 5 min real
const unsigned long HEARTBEAT_UPLINK_MS   = TEST_MODE ? 120000UL : 900000UL;   // 2 min test, 15 min real
const unsigned long MIN_UPLINK_GAP_MS     = TEST_MODE ? 60000UL  : 600000UL;   // never faster than this

// ================= PINS (XIAO ESP32S3 GPIO numbers) =================
// Radio uses GPIO 7, 8, 9 (SPI) and 38-42 via the B2B connector, so avoid those.
// GPIO 3 is a strapping pin and GPIO 0 is the boot button, so avoid those too.
// If a pin is hard to reach with the Wio attached, change it here only.
const int PIN_SDA     = 5;   // D4
const int PIN_SCL     = 6;   // D5
const int LED_RED     = 1;   // D0
const int LED_GREEN   = 2;   // D1
const int LED_BLUE    = 4;   // D3

const int LED_ON  = LOW;     // common leg to 3.3V -> LOW = on. Common leg to GND: change to HIGH
const int LED_OFF = (LED_ON == LOW) ? HIGH : LOW;

// ================= LORA / TTN =================
SX1262 radio = new Module(41, 39, 42, 40); // NSS, DIO1, RST, BUSY
#define RF_SW 38

// TTN keys live in secrets.h (not in git). Copy secrets.example.h to secrets.h and fill it in.
#include "secrets.h"
uint8_t nwkKey[16];

const LoRaWANBand_t Region = EU868;
LoRaWANNode node(&radio, &Region);
Preferences store;   // keeps DevNonce across resets so TTN does not reject joins

// ================= STATE =================
Adafruit_TCS34725 tcs(TCS34725_INTEGRATIONTIME_154MS, TCS34725_GAIN_4X);

bool isDay = true;
int  confirmCount = 0;

bool pendingSunrise = false;
bool pendingSunset  = false;
float lastLux = 0;

unsigned long lastUplinkMs = 0;
bool everSent = false;

// ================= LED HELPERS =================
void setColor(bool r, bool g, bool b) {
  digitalWrite(LED_RED,   r ? LED_ON : LED_OFF);
  digitalWrite(LED_GREEN, g ? LED_ON : LED_OFF);
  digitalWrite(LED_BLUE,  b ? LED_ON : LED_OFF);
}

void blink(bool r, bool g, bool b, int times) {
  for (int i = 0; i < times; i++) {
    setColor(r, g, b); delay(200);
    setColor(0, 0, 0); delay(200);
  }
}

// Blink patterns:
//  startup: red, green, blue      sensor ok: 2 green     sensor error: 3 red (forever)
//  radio error: 4 red (forever)   joining: 3 blue        joined: 3 green
//  uplink sent: 1 white           uplink failed: 2 red
//  sunrise: 5 yellow              sunset: 5 purple       heartbeat: green = day, blue = night

// ================= LORAWAN =================
// Payload (3 bytes):
//   byte 0 flags: bit0 = day (1) / night (0), bit1 = sunrise event, bit2 = sunset event
//   byte 1-2 lux, big-endian, whole lux, capped at 65535
bool sendUplink(bool sunriseEvent, bool sunsetEvent) {
  uint32_t luxInt = (lastLux < 0) ? 0 : (uint32_t)lastLux;
  if (luxInt > 65535) luxInt = 65535;

  uint8_t payload[3];
  payload[0] = (isDay ? 0x01 : 0x00) | (sunriseEvent ? 0x02 : 0x00) | (sunsetEvent ? 0x04 : 0x00);
  payload[1] = (uint8_t)(luxInt >> 8);
  payload[2] = (uint8_t)(luxInt & 0xFF);

  int state = node.sendReceive(payload, sizeof(payload));
  Serial.print("Uplink flags=0x"); Serial.print(payload[0], HEX);
  Serial.print(" lux="); Serial.print(luxInt);
  Serial.print(" -> "); Serial.println(state);

  lastUplinkMs = millis();
  everSent = true;

  if (state >= RADIOLIB_ERR_NONE) { blink(1, 1, 1, 1); return true; }
  blink(1, 0, 0, 2);
  return false;
}

void joinTTN() {
  radio.setRfSwitchPins(RF_SW, RADIOLIB_NC);
  int state = radio.begin(868.0, 125.0, 9, 5, 0x34, 10, 8, 1.8);
  Serial.print("Radio init: "); Serial.println(state);
  if (state != RADIOLIB_ERR_NONE) {
    while (true) { blink(1, 0, 0, 4); delay(1000); }   // 4 red blinks = radio error
  }
  radio.setDio2AsRfSwitch(true);

  memcpy(nwkKey, appKey, 16); // LoRaWAN 1.0.x: same key
  state = node.beginOTAA(joinEUI, devEUI, nwkKey, appKey);
  Serial.print("beginOTAA: "); Serial.println(state);

  // Restore the saved nonces (DevNonce) so we never reuse an old one after a reset
  store.begin("radiolib");
  if (store.isKey("nonces")) {
    uint8_t buf[RADIOLIB_LORAWAN_NONCES_BUF_SIZE];
    store.getBytes("nonces", buf, RADIOLIB_LORAWAN_NONCES_BUF_SIZE);
    state = node.setBufferNonces(buf);
    Serial.print("Restored nonces: "); Serial.println(state);
  } else {
    Serial.println("No saved nonces (first boot)");
  }

  while (true) {
    Serial.println("Joining TTN...");
    blink(0, 0, 1, 3);                                  // 3 blue blinks = joining
    state = node.activateOTAA();
    Serial.print("activateOTAA: "); Serial.println(state);

    // Every attempt uses up a DevNonce, so save after each one (success or not)
    store.putBytes("nonces", node.getBufferNonces(), RADIOLIB_LORAWAN_NONCES_BUF_SIZE);
    if (state == RADIOLIB_LORAWAN_NEW_SESSION) break;
    delay(30000); // retry
  }
  Serial.println("JOINED!");
  blink(0, 1, 0, 3);                                    // 3 green blinks = joined
}

// ================= SETUP =================
void setup() {
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);
  setColor(0, 0, 0);

  Serial.begin(115200);
  while (!Serial && millis() < 5000);   // wait max 5 s for Serial Monitor

  blink(1, 0, 0, 1); blink(0, 1, 0, 1); blink(0, 0, 1, 1);   // start-up pattern
  Serial.println("Starting...");

  Wire.begin(PIN_SDA, PIN_SCL);
  if (!tcs.begin()) {
    Serial.println("ERROR: light sensor not found. Check wiring!");
    while (true) { blink(1, 0, 0, 3); delay(1000); }          // 3 red blinks = sensor error
  }
  Serial.println("Light sensor OK");
  blink(0, 1, 0, 2);                                          // 2 green blinks = sensor OK

  // First reading decides the starting state (so we don't send a fake sunrise at boot)
  uint16_t r, g, b, c;
  tcs.getRawData(&r, &g, &b, &c);
  lastLux = tcs.calculateLux(r, g, b);
  isDay = (lastLux >= (NIGHT_LUX + DAY_LUX) / 2.0);
  Serial.print("Start lux="); Serial.print(lastLux);
  Serial.println(isDay ? " -> day" : " -> night");

  joinTTN();

  sendUplink(false, false);  // first uplink right after joining
}

// ================= LOOP =================
void loop() {
  uint16_t r, g, b, c;
  tcs.getRawData(&r, &g, &b, &c);
  lastLux = tcs.calculateLux(r, g, b);

  Serial.print("lux: "); Serial.print(lastLux);
  Serial.println(isDay ? "   (day)" : "   (night)");

  // Count readings that point to a change
  if ((isDay && lastLux < NIGHT_LUX) || (!isDay && lastLux > DAY_LUX)) {
    confirmCount++;
  } else {
    confirmCount = 0;
  }

  // Enough readings in a row -> switch state
  if (confirmCount >= CONFIRM_READINGS) {
    isDay = !isDay;
    confirmCount = 0;
    if (isDay) { pendingSunrise = true; Serial.println(">>> SUNRISE"); blink(1, 1, 0, 5); }
    else       { pendingSunset  = true; Serial.println(">>> SUNSET");  blink(1, 0, 1, 5); }
  }

  // Send when an event is waiting (respecting the minimum gap) or the heartbeat is due
  unsigned long now = millis();
  bool gapOk = (!everSent) || (now - lastUplinkMs >= MIN_UPLINK_GAP_MS);
  bool heartbeatDue = everSent && (now - lastUplinkMs >= HEARTBEAT_UPLINK_MS);

  if ((pendingSunrise || pendingSunset) && gapOk) {
    if (sendUplink(pendingSunrise, pendingSunset)) {
      pendingSunrise = false;
      pendingSunset = false;
    }
  } else if (heartbeatDue && gapOk) {
    sendUplink(false, false);
  }

  // Short heartbeat blink: green = day, blue = night
  if (isDay) blink(0, 1, 0, 1); else blink(0, 0, 1, 1);

  delay(READ_INTERVAL_MS);
}
