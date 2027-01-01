# HomeKit and Muse Home Link — design

Status: approved in conversation, 2027-01-01.

## Intent
See SniffMaster's live air readings in Apple Home, and let Muse read the same
readings through a Muse Home Link dongle.

## Goals
- Apple Home: air quality, temperature, humidity, CO₂ (named as an estimate).
- Muse: one read-only JSON page on the device, plus a `SKILL.md` to paste into Muse.
- Screen, buzzer, dashboard and Air Sample keep working as they do today.

## Non-goals and anti-goals
- No smoke or gas alarm in HomeKit: this is not a certified detector.
- No control of the device from HomeKit or the JSON page.
- HomeKit must never block the sensor loop or take over Wi-Fi.
- The JSON page carries no location, Wi-Fi name, pairing code or keys.

## Constraints
- XIAO ESP32-C3, Arduino core 2.0.17, `huge_app` partition, so HomeSpan 1.9.1
  (2.x needs core 3.x).
- Free heap before this change: about 190 KB idle, 146 KB during TLS.

## Approaches
1. **HomeKit on the device (chosen).** Nothing else to keep running. Costs flash and heap.
2. Homebridge on an always-on computer reading the JSON page. Fallback if heap is too tight.
3. Muse through HomeKit. Ruled out: no HomeKit support found in Home Link; it calls local HTTP APIs.

## Behaviour
- Air quality is Unknown until the sensor calibrates, then follows the screen's
  IAQ bands: ≤50, ≤100, ≤150, ≤200, above.
- CO₂ "detected" uses the buzzer's 2500 on / 2200 off, only when calibrated.
- A reading older than 60 s is stale: sensors go inactive, JSON says `stale`.
- Small changes are not pushed to Apple Home (0.2 °C, 1 % RH, 50 ppm).
- Each device makes its own random pairing code. It is on a new "Apple Home"
  card after the Network card, with a QR code, until the device is paired.
- JSON is at `/air` on port 80. HomeKit uses port 1201.
- `-DSM_HOMEKIT=0` builds without any of this.
