# HomeKit and Muse Home Link Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans. Steps use checkbox syntax.

**Goal:** Show SniffMaster in Apple Home and let Muse read it over the local network.
**Architecture:** `home_link.h` holds pure mapping and JSON code, tested on the host. `home_link.cpp` owns one FreeRTOS task that runs HomeSpan, and an `esp_http_server` for the JSON. `main.cpp` only supplies a snapshot and draws the card.
**Tech Stack:** Arduino-ESP32 2.0.17, HomeSpan 1.9.1, esp_http_server, ricmoo/QRCode.
**Spec:** docs/superpowers/specs/2027-01-01-homekit-muse-design.md

## Global Constraints
- HomeSpan pinned to 1.9.1. HomeKit port 1201, JSON port 80, path `/air`.
- Only poll HomeSpan while Wi-Fi is connected; otherwise it starts its own connection attempts.
- HomeSpan serial input off: its single-letter commands can erase storage.

## Review Focus
- NaN or missing reading → JSON `null`, HomeKit Unknown, never a fake number.
- Sensor stops → `stale` after 60 s.
- `millis()` wraps → age stays correct.
- CO₂ hovering at 2500 → no flapping.
- Idle client on port 80 → HomeKit keeps answering.

### Task 1: Mapping and JSON
Files: `firmware/include/home_link.h`, `firmware/test/home_link_test.cpp`
- [ ] Failing host test covering each Review Focus line that is pure logic, then implement.

### Task 2: HomeKit task, JSON server, Apple Home card
Files: `firmware/src/home_link.cpp`, `firmware/src/main.cpp`, `firmware/platformio.ini`
- [ ] `void homeLinkStart(bool (*snapshot)(HomeLinkReading&))`, `void homeLinkGetStatus(HomeLinkStatus&)`.
- [ ] Builds with `SM_HOMEKIT` 1 and 0. Setup QR decodes to the setup payload.

### Task 3: Muse skill and docs
Files: `muse/gadget-sniffmaster/SKILL.md`, `firmware/README.md`

### Task 4: Deploy
- [ ] Read back full 4 MB flash as a backup, then flash the app.
- [ ] No reboot, heap stays above 40 KB, dashboard posts continue, `_hap._tcp` is advertised, `/air` answers while an idle client is connected.
