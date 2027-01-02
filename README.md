# PandaCore

[![Component Registry](https://components.espressif.com/components/derdeno/pandacore/badge.svg)](https://components.espressif.com/components/derdeno/pandacore)

PandaCore is an experimental ESP-IDF component for ESP32 devices. It provides
system information, optional Wi-Fi provisioning, captive DNS, mDNS,
in-memory logging and embedded web assets. The setup portal runs its own
temporary HTTP server while the access point is active.

The API is under development. See the [license](LICENSE) for reuse terms.
The [device example](examples/device/README.md) combines diagnostics, backups,
OTA, a shared console and MQTT discovery. The [migration guide](MIGRATION.md)
describes integrating individual modules into an existing firmware.

## Install the component

To browse published versions, see
[PandaCore in the ESP Component Registry](https://components.espressif.com/components/derdeno/pandacore).

Add the dependency to your application component's `idf_component.yml`.

```yaml
dependencies:
  derdeno/pandacore: "==0.15.0"
```

Enable the modules your application uses in `sdkconfig.defaults` or
`menuconfig`. See the [API guide](API.md) for the module switches and
dependencies.

## Build the local example

With PlatformIO installed, run the following from the component root.

```sh
cd examples/minimal
pio run -e esp32 -e esp32c3 -e esp32s3 -e esp32c6
pio run -e features
python ../../tests/check_image.py .pio/build/esp32/firmware.bin .pio/build/esp32c3/firmware.bin .pio/build/esp32s3/firmware.bin .pio/build/esp32c6/firmware.bin
python ../../tests/check_image.py --features .pio/build/features/firmware.bin
```

The four minimal builds report target, IDF version and free heap. The
`features` build adds PCB identity, DNS, a 1024-byte log and two web assets
on ESP32-C6.
The sample constructs a DNS response in memory and looks up a page without
starting any network services.

With an activated ESP-IDF installation, use separate build and configuration
paths for each profile. Run these commands from `examples/minimal`.

```sh
idf.py -B build-min -D IDF_TARGET=esp32c6 -D SDKCONFIG=build-min/sdkconfig build
idf.py -B build-full -D IDF_TARGET=esp32c6 -D SDKCONFIG=build-full/sdkconfig -D SDKCONFIG_DEFAULTS=features.defaults build
```

## Wi-Fi setup example

The [network example](examples/network/README.md) connects using saved
credentials and opens a protected setup hotspot when needed. It includes a
network scan, a connection test and an explicit save step. The example stores
the confirmed pair in its own NVS namespace.

From the library root, build a standalone image for one target.

```sh
cd examples/network
pio run -e esp32c6
```

## Integrated device services

The [device profile](API.md#integrated-device-services) combines Wi-Fi, an
open setup AP, HTTP, OTA, MQTT and Home Assistant. Applications supply their
routes, settings schema, state and command callbacks. The existing network
and device examples continue to use the individual modules.

## Host tests

From the component root, use a C++17 compiler, CMake and Python 3.

```sh
cmake -S tests -B build-tests
cmake --build build-tests --config Debug
ctest --test-dir build-tests -C Debug --output-on-failure
```

See the [API guide](API.md) for configuration, ownership and buffer limits.
