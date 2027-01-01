// Host-side checks for the HomeKit mapping and the local JSON page.
// Build: g++ -std=c++17 -I firmware/include firmware/test/home_link_test.cpp -o /tmp/home_link_test && /tmp/home_link_test
#include "home_link.h"

#include <cstdio>
#include <cstring>

static int fails = 0;
static void expect(bool ok, const char* msg) {
  if (ok) return;
  std::printf("FAIL %s\n", msg);
  fails++;
}

static HomeLinkReading good() {
  HomeLinkReading r = {};
  r.valid = true; r.calibrated = true; r.ageMs = 3000;
  r.iaq = 42; r.co2 = 612.4f; r.voc = 0.63f; r.tempC = 23.5f; r.hum = 48.2f; r.pressHpa = 1016.3f;
  r.airScore = 7; r.quality = "Good"; r.smell = ""; r.smellConf = 3;
  std::strcpy(r.vent, "open");
  return r;
}

int main() {
  // Air quality follows the screen's bands
  const struct { float iaq; int level; } bands[] = {
    {0, 1}, {50, 1}, {51, 2}, {100, 2}, {101, 3}, {150, 3}, {151, 4}, {200, 4}, {201, 5}, {500, 5}};
  for (auto& b : bands) {
    HomeLinkReading r = good(); r.iaq = b.iaq;
    expect(homeLinkAirQuality(r) == b.level, "IAQ band");
  }
  { HomeLinkReading r = good(); r.calibrated = false; expect(homeLinkAirQuality(r) == 0, "uncalibrated is Unknown"); }
  { HomeLinkReading r = good(); r.iaq = NAN; expect(homeLinkAirQuality(r) == 0, "NaN IAQ is Unknown"); }
  { HomeLinkReading r = good(); r.ageMs = 60001; expect(homeLinkAirQuality(r) == 0, "stale is Unknown"); }
  { HomeLinkReading r = {}; expect(homeLinkAirQuality(r) == 0 && !homeLinkFresh(r), "no data is Unknown"); }
  { HomeLinkReading r = good(); r.ageMs = 60000; expect(homeLinkFresh(r), "60 s is still fresh"); }

  expect(homeLinkAge(100, 0xFFFFFF9CUL) == 200, "age survives millis() wrapping");

  // CO2 alert: 2500 on, 2200 off
  { HomeLinkReading r = good();
    r.co2 = 2499; expect(!homeLinkCo2High(r, false), "2499 stays off");
    r.co2 = 2500; expect(homeLinkCo2High(r, false), "2500 turns on");
    r.co2 = 2300; expect(homeLinkCo2High(r, true), "2300 holds while on");
    r.co2 = 2300; expect(!homeLinkCo2High(r, false), "2300 does not turn on");
    r.co2 = 2199; expect(!homeLinkCo2High(r, true), "2199 turns off");
    r.co2 = 5000; r.calibrated = false; expect(!homeLinkCo2High(r, false), "no alert before calibration");
    r.calibrated = true; r.ageMs = 90000; expect(!homeLinkCo2High(r, true), "no alert from a stale reading"); }

  expect(homeLinkMoved(20.0f, 20.2f, 0.2f) && !homeLinkMoved(20.0f, 20.1f, 0.2f), "deadband");
  expect(homeLinkMoved(NAN, 20.0f, 0.2f), "first value is always sent");
  expect(!homeLinkMoved(20.0f, NAN, 0.2f), "NaN is never sent");

  // Pairing code: 8 digits, never one HomeKit forbids
  char code[9];
  homeLinkSetupCode(5u, code);          expect(!std::strcmp(code, "00000005"), "code keeps leading zeros");
  homeLinkSetupCode(0u, code);          expect(homeLinkCodeAllowed(code), "00000000 is replaced");
  homeLinkSetupCode(12345678u, code);   expect(homeLinkCodeAllowed(code), "12345678 is replaced");
  homeLinkSetupCode(4294967295u, code); expect(std::strlen(code) == 8 && homeLinkCodeAllowed(code), "large random value");
  expect(!homeLinkCodeAllowed("99999999") && !homeLinkCodeAllowed("87654321") && !homeLinkCodeAllowed("1234"), "forbidden codes");

  char js[HOME_LINK_JSON_MAX];
  expect(homeLinkJson(good(), js, sizeof(js)) > 0, "JSON fits");
  expect(std::strstr(js, "\"status\":\"ok\"") && std::strstr(js, "\"co2_estimate_ppm\":612"), "JSON ok fields");
  expect(std::strstr(js, "\"temperature_f\":74.3") && std::strstr(js, "\"top_smell\":null"), "JSON temp and smell");
  { HomeLinkReading r = good(); r.calibrated = false; homeLinkJson(r, js, sizeof(js));
    expect(std::strstr(js, "\"status\":\"warming_up\""), "JSON warming up"); }
  { HomeLinkReading r = good(); r.ageMs = 90000; homeLinkJson(r, js, sizeof(js));
    expect(std::strstr(js, "\"status\":\"stale\"") && std::strstr(js, "\"age_seconds\":90"), "JSON stale"); }
  { HomeLinkReading r = good(); r.hum = NAN; homeLinkJson(r, js, sizeof(js));
    expect(std::strstr(js, "\"humidity_pct\":null") && !std::strstr(js, "nan"), "JSON NaN is null"); }
  { HomeLinkReading r = {}; homeLinkJson(r, js, sizeof(js));
    expect(std::strstr(js, "\"status\":\"no_data\"") && std::strstr(js, "\"iaq\":null") &&
           std::strstr(js, "\"air_quality\":null"), "JSON no data"); }
  expect(homeLinkJson(good(), js, 40) == 0, "a short buffer reports failure");

  if (!fails) std::puts("home_link: all passed");
  return fails ? 1 : 0;
}
