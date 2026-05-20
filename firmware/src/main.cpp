#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <DFRobot_DHT20.h>
#include <Adafruit_NeoPixel.h>
#include <ArduinoJson.h>

#include "config.h"
#include "pins.h"

enum LedMode {
  MODE_RED = 0,
  MODE_GREEN,
  MODE_BLUE,
  MODE_WHITE,
  MODE_RAINBOW,
  MODE_BREATHING,
  MODE_COUNT
};

static const char* const MODE_NAMES[MODE_COUNT] = {
  "red", "green", "blue", "white", "rainbow", "breathing"
};

WiFiClient        wifiClient;
PubSubClient      mqtt(wifiClient);
DFRobot_DHT20     dht20;
Adafruit_NeoPixel strip(NUM_PIXELS, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

LedMode ledMode = MODE_RED;
bool textIsNUS = false;

// Per-chip device ID, e.g. "UTC2738-A1B2C3". Set once in setup() from the
// eFuse MAC; used as the MQTT client ID and the iot/<id>/... topic prefix.
String deviceId;

uint32_t lastSensorPubMs = 0;
const uint32_t SENSOR_INTERVAL_MS = 5000;

uint32_t lastLedTickMs = 0;
uint32_t ledFrame = 0;
const uint32_t LED_TICK_MS = 30;

int      btnLastStable = HIGH;
int      btnLastRead   = HIGH;
uint32_t btnLastChange = 0;

bool     buzzerOn = false;
uint32_t buzzerOffAtMs = 0;

void initDeviceId() {
  // ESP.getEfuseMac() returns the 48-bit factory MAC packed into a uint64_t,
  // little-endian: bits 0..7 = MAC[0] ... bits 40..47 = MAC[5]. The first
  // three bytes are Espressif's OUI (same on every chip), so we use the last
  // three bytes as the unique suffix.
  uint64_t mac = ESP.getEfuseMac();
  char buf[24];
  snprintf(buf, sizeof(buf), "UTC2738-%02X%02X%02X",
           (uint8_t)(mac >> 24),
           (uint8_t)(mac >> 32),
           (uint8_t)(mac >> 40));
  deviceId = String(buf);
}

String topic(const char* suffix) {
  String s = "iot/";
  s += deviceId;
  s += "/";
  s += suffix;
  return s;
}

void publishTextState() {
  const char* v = textIsNUS ? "Hello NUS" : "Hello World";
  mqtt.publish(topic("text/state").c_str(), v, true);
}

void publishLedState() {
  StaticJsonDocument<64> doc;
  doc["mode"] = MODE_NAMES[ledMode];
  char buf[64];
  size_t n = serializeJson(doc, buf, sizeof(buf));
  mqtt.publish(topic("led/state").c_str(), (const uint8_t*)buf, n, true);
}

void buzz(uint32_t freq, uint32_t ms) {
  freq = constrain(freq, 200u, 5000u);
  ms   = constrain(ms,   10u, 1000u);
  tone(PIN_BUZZER, freq);
  buzzerOn = true;
  buzzerOffAtMs = millis() + ms;
}

void handlePress() {
  textIsNUS = !textIsNUS;
  ledMode   = (LedMode)((ledMode + 1) % MODE_COUNT);
  buzz(2000, 60);
  publishTextState();
  publishLedState();
  Serial.printf("[press] text=%s led=%s\n",
    textIsNUS ? "Hello NUS" : "Hello World",
    MODE_NAMES[ledMode]);
}

void onMqttMessage(char* topicC, byte* payload, unsigned int length) {
  String t(topicC);
  Serial.printf("[mqtt rx] %s (%u bytes)\n", topicC, length);

  if (t == topic("button/press")) {
    handlePress();
    return;
  }
  if (t == topic("led/set")) {
    StaticJsonDocument<128> doc;
    if (deserializeJson(doc, payload, length)) {
      Serial.println("[led/set] bad JSON");
      return;
    }
    const char* mode = doc["mode"] | "";
    for (int i = 0; i < MODE_COUNT; i++) {
      if (strcmp(mode, MODE_NAMES[i]) == 0) {
        ledMode = (LedMode)i;
        publishLedState();
        Serial.printf("[led/set] %s\n", mode);
        return;
      }
    }
    Serial.printf("[led/set] unknown mode '%s'\n", mode);
    return;
  }
  if (t == topic("buzzer/set")) {
    StaticJsonDocument<128> doc;
    if (deserializeJson(doc, payload, length)) {
      Serial.println("[buzzer/set] bad JSON");
      return;
    }
    uint32_t f  = doc["freq"] | 2000;
    uint32_t ms = doc["ms"]   | 100;
    buzz(f, ms);
    return;
  }
}

void connectWiFi() {
  Serial.printf("[wifi] connecting to %s\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.printf("[wifi] OK ip=%s\n", WiFi.localIP().toString().c_str());
}

void connectMQTT() {
  while (!mqtt.connected()) {
    Serial.printf("[mqtt] connecting %s:%d\n", MQTT_HOST, MQTT_PORT);
    String willTopic = topic("status");
    bool ok = mqtt.connect(
      deviceId.c_str(),
      willTopic.c_str(), 1, true, "offline"
    );
    if (ok) {
      Serial.println("[mqtt] OK");
      mqtt.publish(willTopic.c_str(), "online", true);
      mqtt.subscribe(topic("button/press").c_str());
      mqtt.subscribe(topic("led/set").c_str());
      mqtt.subscribe(topic("buzzer/set").c_str());
      publishTextState();
      publishLedState();
    } else {
      Serial.printf("[mqtt] fail rc=%d retry 2s\n", mqtt.state());
      delay(2000);
    }
  }
}

uint32_t wheel(uint8_t pos) {
  pos = 255 - pos;
  if (pos < 85)  return strip.Color(255 - pos * 3, 0, pos * 3);
  if (pos < 170) { pos -= 85;  return strip.Color(0, pos * 3, 255 - pos * 3); }
  pos -= 170;
  return strip.Color(pos * 3, 255 - pos * 3, 0);
}

void applyLed() {
  switch (ledMode) {
    case MODE_RED:
      strip.setBrightness(LED_DEFAULT_BRIGHTNESS);
      strip.fill(strip.Color(255, 0, 0));
      break;
    case MODE_GREEN:
      strip.setBrightness(LED_DEFAULT_BRIGHTNESS);
      strip.fill(strip.Color(0, 255, 0));
      break;
    case MODE_BLUE:
      strip.setBrightness(LED_DEFAULT_BRIGHTNESS);
      strip.fill(strip.Color(0, 0, 255));
      break;
    case MODE_WHITE:
      strip.setBrightness(LED_DEFAULT_BRIGHTNESS);
      strip.fill(strip.Color(255, 255, 255));
      break;
    case MODE_RAINBOW:
      strip.setBrightness(LED_DEFAULT_BRIGHTNESS);
      for (int i = 0; i < NUM_PIXELS; i++) {
        strip.setPixelColor(i, wheel(((i * 256 / NUM_PIXELS) + ledFrame) & 0xFF));
      }
      break;
    case MODE_BREATHING: {
      float phase = (ledFrame % 200) / 200.0f * 2.0f * PI;
      float v = (sinf(phase) + 1.0f) * 0.5f;
      uint8_t br = 5 + (uint8_t)(v * (LED_DEFAULT_BRIGHTNESS - 5));
      strip.setBrightness(br);
      strip.fill(strip.Color(255, 255, 255));
      break;
    }
    default:
      break;
  }
  strip.show();
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("[boot] IoT ESP32-S3 starting");

  initDeviceId();
  Serial.printf("[id] %s\n", deviceId.c_str());

  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_BUZZER, OUTPUT);
  noTone(PIN_BUZZER);

  pinMode(PIN_I2C_SDA, INPUT_PULLUP);
  pinMode(PIN_I2C_SCL, INPUT_PULLUP);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
  Serial.printf("[i2c] SDA=%d SCL=%d @100k\n", PIN_I2C_SDA, PIN_I2C_SCL);

  while (dht20.begin()) {
    Serial.println("[dht20] init failed, retrying...");
    delay(1000);
  }
  Serial.println("[dht20] OK");

  strip.begin();
  strip.setBrightness(LED_DEFAULT_BRIGHTNESS);
  strip.clear();
  strip.show();

  connectWiFi();

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMqttMessage);
  mqtt.setBufferSize(512);
  connectMQTT();
}

void loop() {
  if (!mqtt.connected()) connectMQTT();
  mqtt.loop();

  uint32_t now = millis();

  int r = digitalRead(PIN_BUTTON);
  if (r != btnLastRead) {
    btnLastChange = now;
    btnLastRead   = r;
  }
  if ((now - btnLastChange) >= BUTTON_DEBOUNCE_MS && r != btnLastStable) {
    btnLastStable = r;
    if (r == LOW) {
      Serial.println("[btn] physical press");
      handlePress();
    }
  }

  if (now - lastSensorPubMs >= SENSOR_INTERVAL_MS) {
    lastSensorPubMs = now;
    float t = dht20.getTemperature();
    float h = dht20.getHumidity() * 100.0f;
    char buf[16];
    snprintf(buf, sizeof(buf), "%.1f", t);
    mqtt.publish(topic("sensor/temperature").c_str(), buf, true);
    snprintf(buf, sizeof(buf), "%.1f", h);
    mqtt.publish(topic("sensor/humidity").c_str(), buf, true);
  }

  if (now - lastLedTickMs >= LED_TICK_MS) {
    lastLedTickMs = now;
    ledFrame++;
    applyLed();
  }

  if (buzzerOn && (int32_t)(now - buzzerOffAtMs) >= 0) {
    noTone(PIN_BUZZER);
    buzzerOn = false;
  }
}
