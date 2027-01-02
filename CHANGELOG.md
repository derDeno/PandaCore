# Changelog

## 0.15.0

- Support ESP32-C3, including PCB identity from eFuse BLOCK3, and add C3 builds to all example test matrices.

## 0.14.0

- Share a themeable firmware update card with version checks and a release notes confirmation dialog.
- Report the latest published GitHub tag in `published_tag` separately from installable OTA offers.

## 0.13.0

- Add an opt-in device profile for single-server Wi-Fi provisioning, AP recovery, mDNS conflict handling, log capture, REST diagnostics, settings, and local and GitHub OTA.
- Add session-protected settings backups, a validated NVS snapshot and shared browser controls for device services and setup.
- Share MQTT lifecycle, command filtering, retained discovery, availability and firmware state. Add button, number and lock entities and sensor metadata.

## 0.12.0

- Include device serial number, firmware version, hardware revision, and web interface URL in Home Assistant MQTT discovery.
- Advertise firmware update availability and progress in Home Assistant, and share the GitHub OTA check with the web interface in the device example.

## 0.11.0

- Add optional eFuse readers for the PCB serial number and hardware revision on ESP32, ESP32-S3 and ESP32-C6.

## 0.10.1

- Let applications refresh the cached GitHub OTA offer and restart the check interval.

## 0.10.0

- Add optional GitHub Releases OTA, including release previews, reinstalling the current release and following redirects to firmware assets.
- Package the shared release notes renderer and internationalization helpers for application web UIs.

## 0.9.0

- Configurable station and portal provisioning with explicit credential confirmation.
- Project HTTP routes, authorization callbacks, system information and static assets.
- OTA streaming to the inactive slot, application identity checks and boot confirmation.
- Scoped NVS handles, validated records, bounded bearer sessions and a device management example.
- Stable release comparison, MQTT availability and Home Assistant discovery.
- Host tests, example builds and local package verification.

Product migration and hardware validation are tracked separately in PandaBoards.
