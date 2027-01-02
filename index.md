---
layout: default
title: PandaCore
---

# PandaCore

[![Component Registry](https://components.espressif.com/components/derdeno/pandacore/badge.svg)](https://components.espressif.com/components/derdeno/pandacore)

PandaCore is an experimental ESP-IDF component for connected ESP32 devices.
The minimal example reports target, ESP-IDF version and free memory. Optional
features can be enabled separately in the **PandaCore** menu in `menuconfig`.

## Install from the registry

Use the dependency `derdeno/pandacore`. For available versions and
installation instructions, see
[PandaCore in the ESP Component Registry](https://components.espressif.com/components/derdeno/pandacore).

## Try the local example

From a checkout of the library, run the following commands with PlatformIO.

```sh
cd examples/minimal
pio run -e esp32c6
pio run -e features
```

## What the features example does

| Module | Kconfig switch | Example |
|---|---|---|
| Captive DNS | `PANDACORE_CAPTIVE_DNS` | Answers one IPv4 query in a local buffer. |
| Logging | `PANDACORE_LOGGING` | Writes and reads a diagnostic message in memory. |
| Web assets | `PANDACORE_WEB_ASSETS` | Looks up the compressed `/index.html` asset in the firmware. |

The example leaves Wi-Fi and HTTP disabled. To serve a web asset, use its MIME
type and byte count and send the payload with `Content-Encoding: gzip`.

## Wi-Fi provisioning

The separate [network example](https://github.com/derDeno/PandaCore/tree/dev/examples/network)
uses a protected setup hotspot. Build it from `examples/network` with
`pio run -e esp32c6`. The example also has `esp32`, `esp32c3` and `esp32s3` environments.

1. On first boot, read the hotspot name and password on the local serial console.
2. Connect to the hotspot using DHCP. If the captive window stays closed, open
   [the setup page](http://192.168.4.1/) while connected.
3. Scan or enter an SSID, enter the Wi-Fi password and select **Test connection**.
4. Once the device has an IP address, select **Save connection** within 60 seconds.

The example stores the confirmed credentials together in NVS. A failed trial
leaves the previous record intact. After connecting, the device advertises
`pandacore.local` or a MAC-suffixed name if that name is taken. The setup HTTP
server shuts down after success.

## Device console and integrations

The device example adds diagnostic routes, settings backup, OTA and MQTT.
The demonstration publishes a Home Assistant sensor for free heap when a
broker is configured. Its shared page uses a serial-issued token and includes
controls for backups, GitHub release notes and manual or GitHub firmware updates.

| Module | Kconfig switch | Purpose |
|---|---|---|
| HTTP | `PANDACORE_HTTP` | Exact routes, authorization, body limits and shared assets |
| OTA | `PANDACORE_OTA` | Inactive-slot updates and explicit boot confirmation |
| GitHub releases | `PANDACORE_GITHUB_OTA` | Release notices and device-side downloads from a public repository |
| Settings | `PANDACORE_STORAGE` | Scoped NVS handles for existing schemas and validated records for settings and backups |
| Sessions | `PANDACORE_SESSIONS` | Expiring in-memory access tokens |
| MQTT | `PANDACORE_MQTT` | Publish, subscribe, reconnect and retained availability |
| Home Assistant | `PANDACORE_DISCOVERY` | Discovery payloads with application-defined identifiers |

[Device example](https://github.com/derDeno/PandaCore/tree/dev/examples/device) ·
[Migration guide](https://github.com/derDeno/PandaCore/blob/dev/MIGRATION.md)

[API guide](https://github.com/derDeno/PandaCore/blob/dev/API.md) ·
[Example source](https://github.com/derDeno/PandaCore/tree/dev/examples/minimal) ·
[PandaCore on GitHub](https://github.com/derDeno/PandaCore)
