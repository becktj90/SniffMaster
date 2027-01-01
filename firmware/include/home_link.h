#pragma once
/*  home_link.h — the readings shared with Apple Home and Muse.

    Pure mapping and JSON code, so it can be tested on the host
    (firmware/test/home_link_test.cpp). The task that runs HomeKit and the
    local web page is in src/home_link.cpp.                                 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef SM_HOMEKIT
#define SM_HOMEKIT 1
#endif

#define HOME_LINK_STALE_MS 60000UL
#define HOME_LINK_CO2_ON   2500.0f   // same levels as the hazard buzzer
#define HOME_LINK_CO2_OFF  2200.0f
#define HOME_LINK_JSON_MAX 768

struct HomeLinkReading {
  bool        valid;        // at least one sample since boot
  bool        calibrated;   // BSEC is ready; air quality is meaningful
  uint32_t    ageMs;
  float       iaq, co2, voc, tempC, hum, pressHpa;
  int         airScore;     // 0 = pristine, 100 = hazardous
  const char* quality;      // string literal
  const char* smell;        // string literal, "" when nothing stands out
  uint8_t     smellConf;
  char        vent[8];      // open | brief | shut
};

// Unsigned subtraction stays right when millis() wraps.
static inline uint32_t homeLinkAge(uint32_t now, uint32_t then) { return now - then; }

static inline bool homeLinkFresh(const HomeLinkReading& r) {
  return r.valid && r.ageMs <= HOME_LINK_STALE_MS;
}

// HomeKit AirQuality: 0 unknown, 1 excellent .. 5 poor
static inline int homeLinkAirQuality(const HomeLinkReading& r) {
  if (!homeLinkFresh(r) || !r.calibrated || !isfinite(r.iaq)) return 0;
  return r.iaq <= 50 ? 1 : r.iaq <= 100 ? 2 : r.iaq <= 150 ? 3 : r.iaq <= 200 ? 4 : 5;
}

static inline bool homeLinkCo2High(const HomeLinkReading& r, bool wasHigh) {
  if (!homeLinkFresh(r) || !r.calibrated || !isfinite(r.co2)) return false;
  return r.co2 >= (wasHigh ? HOME_LINK_CO2_OFF : HOME_LINK_CO2_ON);
}

// True when `next` is far enough from the last value sent to be worth a push.
static inline bool homeLinkMoved(float sent, float next, float step) {
  if (!isfinite(next)) return false;
  return !isfinite(sent) || fabsf(next - sent) >= step * 0.999f;
}

static inline bool homeLinkCodeAllowed(const char* c) {
  if (strlen(c) != 8 || !strcmp(c, "12345678") || !strcmp(c, "87654321")) return false;
  for (int i = 1; i < 8; i++) if (c[i] != c[0]) return true;
  return false;   // eight identical digits
}

static inline void homeLinkSetupCode(uint32_t random, char out[9]) {
  uint32_t n = random % 100000000UL;
  do {
    snprintf(out, 9, "%08lu", (unsigned long)n);
    n = (n + 1) % 100000000UL;
  } while (!homeLinkCodeAllowed(out));
}

static inline void homeLinkNum(char* out, size_t len, float v, int decimals) {
  if (isfinite(v)) snprintf(out, len, "%.*f", decimals, (double)v);
  else snprintf(out, len, "null");
}

static inline void homeLinkStr(char* out, size_t len, const char* s) {
  if (s && *s) snprintf(out, len, "\"%s\"", s);
  else snprintf(out, len, "null");
}

// Returns the length, or 0 when the buffer is too small.
static inline size_t homeLinkJson(const HomeLinkReading& r, char* out, size_t len) {
  const bool v = r.valid;
  char iaq[16], score[16], co2[16], voc[16], tf[16], tc[16], hum[16], hpa[16];
  char quality[24], smell[24], vent[12];
  homeLinkNum(iaq, sizeof(iaq), v ? r.iaq : NAN, 0);
  homeLinkNum(score, sizeof(score), v ? (float)r.airScore : NAN, 0);
  homeLinkNum(co2, sizeof(co2), v ? r.co2 : NAN, 0);
  homeLinkNum(voc, sizeof(voc), v ? r.voc : NAN, 2);
  homeLinkNum(tf, sizeof(tf), v ? r.tempC * 9.0f / 5.0f + 32.0f : NAN, 1);
  homeLinkNum(tc, sizeof(tc), v ? r.tempC : NAN, 1);
  homeLinkNum(hum, sizeof(hum), v ? r.hum : NAN, 0);
  homeLinkNum(hpa, sizeof(hpa), v ? r.pressHpa : NAN, 1);
  homeLinkStr(quality, sizeof(quality), v ? r.quality : "");
  homeLinkStr(smell, sizeof(smell), v ? r.smell : "");
  homeLinkStr(vent, sizeof(vent), v ? r.vent : "");
  const char* status = !v ? "no_data" : !homeLinkFresh(r) ? "stale" : !r.calibrated ? "warming_up" : "ok";
  const int n = snprintf(out, len,
      "{\"device\":\"SniffMaster\",\"status\":\"%s\",\"age_seconds\":%lu,"
      "\"air_quality\":%s,\"iaq\":%s,\"air_score\":%s,"
      "\"co2_estimate_ppm\":%s,\"voc_estimate_ppm\":%s,"
      "\"temperature_f\":%s,\"temperature_c\":%s,\"humidity_pct\":%s,\"pressure_hpa\":%s,"
      "\"top_smell\":%s,\"top_smell_confidence_pct\":%u,\"ventilation\":%s}\n",
      status, (unsigned long)(r.ageMs / 1000UL), quality, iaq, score, co2, voc,
      tf, tc, hum, hpa, smell, (unsigned)r.smellConf, vent);
  return n > 0 && (size_t)n < len ? (size_t)n : 0;
}

#if SM_HOMEKIT
struct HomeLinkStatus {
  bool ready;         // HomeKit is running; code and payload are set
  bool paired;
  char code[9];       // eight digits
  char payload[21];   // X-HM://… for the QR code
};

// `snapshot` is called from the HomeKit and web tasks, so it must lock.
void homeLinkStart(void (*snapshot)(HomeLinkReading&));
HomeLinkStatus homeLinkStatus();
#endif
