// Apple Home (HomeSpan) and the read-only JSON page that Muse reads.
// HomeSpan runs in its own low-priority task and never touches the sensor.
#include "home_link.h"

#include <WiFiClient.h>
#include <errno.h>

// Core 2.0.17's WiFiClient::connected() reads errno even when recv() did not
// set it, which happens when data is waiting. An error left by a client that
// just closed then makes the next live client look closed, and HomeSpan drops
// it. Clear errno first. platformio.ini routes direct calls here with --wrap.
extern "C" uint8_t __real__ZN10WiFiClient9connectedEv(WiFiClient* self);
extern "C" uint8_t __wrap__ZN10WiFiClient9connectedEv(WiFiClient* self) {
  errno = 0;
  return __real__ZN10WiFiClient9connectedEv(self);
}

#if SM_HOMEKIT
#include <ESPmDNS.h>
#include <HomeSpan.h>
#include <Preferences.h>
#include <esp_http_server.h>

// HomeSpan log level. -1 is silent; build with -DSM_HOMEKIT_LOG=1 to debug.
#ifndef SM_HOMEKIT_LOG
#define SM_HOMEKIT_LOG -1
#endif

static const uint16_t HAP_PORT = 1201;
static const char     SETUP_ID[] = "SNFM";
static const unsigned long UPDATE_MS = 5000UL;

static void (*gSnapshot)(HomeLinkReading&) = nullptr;
static HomeLinkStatus gStatus = {};
static portMUX_TYPE   gStatusMux = portMUX_INITIALIZER_UNLOCKED;

HomeLinkStatus homeLinkStatus() {
  portENTER_CRITICAL(&gStatusMux);
  const HomeLinkStatus s = gStatus;
  portEXIT_CRITICAL(&gStatusMux);
  return s;
}

// ── Local JSON page ──────────────────────────────────────────
// esp_http_server selects across its sockets, so an idle client cannot hold
// up HomeKit or other readers. GET only; no CORS header is sent on purpose.
static esp_err_t serveAir(httpd_req_t* req) {
  HomeLinkReading r = {};
  gSnapshot(r);
  char body[HOME_LINK_JSON_MAX];
  const size_t n = homeLinkJson(r, body, sizeof(body));
  if (!n) return httpd_resp_send_500(req);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, body, n);
}

static void startWeb() {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.task_priority = 1;
  cfg.stack_size = 5120;
  cfg.max_open_sockets = 3;
  cfg.max_uri_handlers = 2;
  cfg.lru_purge_enable = true;
  httpd_handle_t server = nullptr;
  const esp_err_t err = httpd_start(&server, &cfg);
  if (err != ESP_OK) {
    Serial.printf("[HOME] JSON page failed to start: %s\n", esp_err_to_name(err));
    return;
  }
  const httpd_uri_t air = { "/air", HTTP_GET, serveAir, nullptr };
  httpd_register_uri_handler(server, &air);
}

// ── HomeKit services ─────────────────────────────────────────
static SpanCharacteristic *cAir, *cAirActive, *cCo2High, *cCo2, *cCo2Active,
                          *cTemp, *cTempActive, *cHum, *cHumActive;

static void buildAccessory() {
  new SpanAccessory();
  new Service::AccessoryInformation();
  new Characteristic::Identify();
  new Characteristic::Name("SniffMaster");
  new Characteristic::Manufacturer("SniffMaster");
  new Characteristic::Model("SniffMaster Pro");
  new Characteristic::SerialNumber(WiFi.macAddress().c_str());
  new Characteristic::FirmwareRevision("5.1.0");

  (new Service::AirQualitySensor())->setPrimary();
  new Characteristic::ConfiguredName("Air Quality");
  cAir = new Characteristic::AirQuality(0);
  cAirActive = new Characteristic::StatusActive(false);

  new Service::CarbonDioxideSensor();
  new Characteristic::ConfiguredName("CO2 (estimate)");
  cCo2High = new Characteristic::CarbonDioxideDetected(0);
  cCo2 = new Characteristic::CarbonDioxideLevel(0);
  cCo2Active = new Characteristic::StatusActive(false);

  new Service::TemperatureSensor();
  new Characteristic::ConfiguredName("Temperature");
  cTemp = new Characteristic::CurrentTemperature(0);
  cTemp->setRange(-40, 85);
  cTempActive = new Characteristic::StatusActive(false);

  new Service::HumiditySensor();
  new Characteristic::ConfiguredName("Humidity");
  cHum = new Characteristic::CurrentRelativeHumidity(0);
  cHumActive = new Characteristic::StatusActive(false);
}

static void setInt(SpanCharacteristic* c, int v) {
  if (c->getVal() != v) c->setVal(v);
}

static void setFloat(SpanCharacteristic* c, float& sent, float v, float step, float lo, float hi) {
  if (!homeLinkMoved(sent, v, step)) return;
  sent = constrain(v, lo, hi);
  c->setVal((double)sent);
}

static void updateValues() {
  static float sentTemp = NAN, sentHum = NAN, sentCo2 = NAN;
  HomeLinkReading r = {};
  gSnapshot(r);
  const bool fresh = homeLinkFresh(r);
  const bool ready = fresh && r.calibrated;
  setInt(cAir, homeLinkAirQuality(r));
  setInt(cAirActive, ready);
  setInt(cCo2High, homeLinkCo2High(r, cCo2High->getVal() != 0));
  setInt(cCo2Active, ready);
  setInt(cTempActive, fresh);
  setInt(cHumActive, fresh);
  if (!fresh) return;
  setFloat(cCo2, sentCo2, r.co2, 50.0f, 0.0f, 100000.0f);
  setFloat(cTemp, sentTemp, r.tempC, 0.2f, -40.0f, 85.0f);
  setFloat(cHum, sentHum, r.hum, 1.0f, 0.0f, 100.0f);
}

// ── Pairing code ─────────────────────────────────────────────
// HomeSpan ships one public default code. Each device makes its own instead,
// once, and keeps it; deriving the verifier takes a few seconds.
static void loadSetupCode(char code[9]) {
  Preferences p;
  p.begin("homelink", false);
  if (p.getString("code", code, 9) != 9 || !homeLinkCodeAllowed(code)) {
    homeLinkSetupCode(esp_random(), code);
    homeSpan.setPairingCode(code, false);
    p.putString("code", code);
  }
  p.end();
}

static void task(void*) {
  while (WiFi.status() != WL_CONNECTED) vTaskDelay(pdMS_TO_TICKS(500));

  // HomeSpan's serial commands include erase and Wi-Fi reset. Keep them off.
  homeSpan.setLogLevel(SM_HOMEKIT_LOG).setSerialInputDisable(true);
  homeSpan.setPortNum(HAP_PORT).setQRID(SETUP_ID).setHostNameSuffix("");
  homeSpan.setWifiCallback([]() { MDNS.addService("http", "tcp", 80); });
  char code[9] = "";
  loadSetupCode(code);
  homeSpan.setWifiCredentials(WiFi.SSID().c_str(), WiFi.psk().c_str());
  homeSpan.begin(Category::Sensors, "SniffMaster", "sniffmaster", "SniffMaster Pro");
  buildAccessory();
  startWeb();

  HapQR qr;
  portENTER_CRITICAL(&gStatusMux);
  strlcpy(gStatus.code, code, sizeof(gStatus.code));
  strlcpy(gStatus.payload, qr.get(atoi(code), SETUP_ID, (uint8_t)Category::Sensors), sizeof(gStatus.payload));
  gStatus.ready = true;
  portEXIT_CRITICAL(&gStatusMux);

  bool wasUp = true, first = true, wasPaired = false;
  unsigned long lastUpdateMs = 0;
  for (;;) {
    // net::maintainWiFi() owns the connection. HomeSpan would start its own
    // attempts if polled while the link is down, so it is not polled then.
    const bool up = WiFi.status() == WL_CONNECTED;
    if (up) {
      if (!wasUp) homeSpan.setWifiCredentials(WiFi.SSID().c_str(), WiFi.psk().c_str());
      homeSpan.poll();
      const unsigned long now = millis();
      if (first || now - lastUpdateMs >= UPDATE_MS) {
        lastUpdateMs = now;
        updateValues();
      }
      const bool paired = homeSpan.controllerListBegin() != homeSpan.controllerListEnd();
      portENTER_CRITICAL(&gStatusMux);
      gStatus.paired = paired;
      portEXIT_CRITICAL(&gStatusMux);
      if (first || paired != wasPaired)
        Serial.printf("[HOME] HomeKit on port %u, %s. JSON at http://%s/air heap=%u stack=%u\n",
                      HAP_PORT, paired ? "paired" : "not paired", WiFi.localIP().toString().c_str(),
                      (unsigned)ESP.getFreeHeap(), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
      wasPaired = paired;
      first = false;
    }
    wasUp = up;
    vTaskDelay(pdMS_TO_TICKS(up ? 10 : 250));
  }
}

void homeLinkStart(void (*snapshot)(HomeLinkReading&)) {
  gSnapshot = snapshot;
  if (xTaskCreate(task, "home", 10240, nullptr, 1, nullptr) != pdPASS)
    Serial.println(F("[HOME] task failed to start"));
}
#endif
