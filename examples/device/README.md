# Device example

This example combines the setup hotspot, the device console, NVS settings,
OTA and optional communication with a configured MQTT broker. It has a
separate NVS namespace and expects the example's two-slot partition layout.

## Build

From this directory, choose `esp32`, `esp32c3`, `esp32s3` or `esp32c6` in PlatformIO.

```sh
pio run -e esp32c6
```

With a native ESP-IDF environment, use this command for ESP32-C6.

```sh
idf.py -B build-c6 -D IDF_TARGET=esp32c6 -D SDKCONFIG=build-c6/sdkconfig build
```

The example targets test boards with at least 4 MiB of flash. Use a dedicated
development board with this example's partition table.

## Setup and diagnostics

1. Open a local serial monitor at 115200 baud. Join the protected setup AP
   using the serial credentials and confirm a tested network at the setup page.
2. On the station network, open the device IP or resolve `pandacore.local`.
3. Paste the one-hour token printed on the serial console into the device page.
4. Change the MQTT reporting preference, download a settings backup or restore
   one. The example backup is one byte and contains no Wi-Fi credentials.
5. Open **Firmware update** to stage an image or see a configured GitHub release.

The console follows the browser's preferred supported language on the first
visit and falls back to English. Choose **Deutsch** or **English** in the header
to save a preference for this device address in the browser.

The device page uses HTTP. Use a trusted, isolated development network and a
trusted serial console. A production integration needs a protected transport and
an application authentication flow before exposing management functions.

## OTA and MQTT

Upload the example's raw **application** image from a build of the same
project. Restart from the console to apply it. The example bootloader enables
rollback. The example confirms the boot after storage, timers and the Wi-Fi
driver initialize. A product supplies its own self-test and SDK signature policy.

This example uses ESP-IDF's `partitions_two_ota_large.csv` with two 1700 KiB
slots. Flash over USB once when moving from the older example partition table.
Back up any settings you want to restore before switching layouts.

To enable GitHub updates, set `PANDA_EXAMPLE_GITHUB_REPO` in `menuconfig` to
the public repository. Set `PANDA_EXAMPLE_OTA_PREFIX` for
`<prefix>-v<version>-ota.bin` or `PANDA_EXAMPLE_OTA_REGEX` for a full-name
pattern. The example synchronizes its clock via SNTP on the station network.
After login, open **Firmware update** and review the release notes. The action
shows **Update** for a newer release and **Reinstall** for the running version.
Confirm the action to download and stage the OTA firmware on the device.
Select **Restart device** after staging succeeds.

To use MQTT, set `PANDA_EXAMPLE_BROKER` under **PandaCore device example** in
`menuconfig`. With a configured broker and reporting enabled, the device
publishes free heap every five seconds and publishes Home Assistant discovery
again after a reconnect. Device and topic names use the station MAC suffix.
The Home Assistant device shows the running firmware version and a link to the
web interface. Boards with a programmed PCB identity also report their serial
number and hardware revision.

Configure `PANDA_EXAMPLE_GITHUB_REPO` to add the **Firmware Update** entity.
It reports compatible releases and whether a download is in progress. Start
installation and restart the device from the web interface. The default broker
setting is empty.

[API guide](../../API.md)
