---
name: gadget-sniffmaster
description: >-
  Read a SniffMaster Pro home air monitor through Muse Home Link: air quality, estimated CO2
  and VOC, temperature, humidity, pressure and the strongest detected smell. Use when the user
  asks how the air, temperature, humidity or smell is at home. Read-only.
---

# SniffMaster Pro

A home-built air monitor with an unauthenticated, read-only local HTTP page.

## Prerequisites

Read and follow the Home Link networking and safety rules in `~/docs/devices/home_link.md`.

## Find the device

- Look for the `_http._tcp` service named `SniffMaster`, hostname `sniffmaster.local`, port 80.
- Use the currently discovered IPv4 address. Do not reuse a remembered one.
- Confirm it: the reply below has `"device":"SniffMaster"`.

## Read the air

```
GET http://<device-ip>/air
```

| Field | Meaning |
|---|---|
| `status` | `ok`, `warming_up`, `stale` or `no_data`. Check this first. |
| `age_seconds` | Age of the reading. New ones normally arrive every few seconds. |
| `air_quality`, `iaq` | Rating in words, and the index behind it. 0–50 is good; lower is better. |
| `air_score` | Overall room score, 0 (pristine) to 100 (hazardous). Lower is better. |
| `co2_estimate_ppm`, `voc_estimate_ppm` | Estimates from a gas sensor, not direct measurements. |
| `temperature_f`, `temperature_c`, `humidity_pct`, `pressure_hpa` | Measured values. |
| `top_smell`, `top_smell_confidence_pct` | Best guess at the strongest smell. `null` when nothing stands out. |
| `ventilation` | `open`, `brief` or `shut`: whether opening windows would help. |

`null` means the value is unavailable. Do not fill it in.

## Answer the user

- `ok`: lead with the rating in plain words, then only the numbers they asked about.
- `warming_up`: temperature, humidity and pressure are usable. Say that air quality, CO2, VOC
  and smells are still calibrating.
- `stale` or `no_data`: say the monitor has no current reading. Do not present old values as current.
- Call CO2 and VOC estimates, and call a smell a guess.

## Limits

- Read-only. There is nothing to switch or configure through this page.
- This is not a smoke, gas or carbon monoxide detector. Never use it to tell someone they are safe.
  If they report smoke, a gas smell or symptoms, tell them to leave and call emergency services.
