# Wi-Fi setup example

This standalone application demonstrates the station, setup hotspot, captive
portal and mDNS. It owns the default Wi-Fi interfaces and uses no other HTTP
server. The setup page runs only while provisioning. It uses the browser's
language preference to serve German or English, with English as the fallback.
The language links at the top right override it for the current setup flow.
The portal works without JavaScript. The example uses
`espressif/mdns` 1.11.3 via the IDF Component Manager.

## Build locally

From this directory, choose a PlatformIO environment.

```sh
pio run -e esp32c6
pio run -e esp32c3
pio run -e esp32s3
pio run -e esp32
```

With a native ESP-IDF environment, choose the target in a clean checkout.

```sh
idf.py -B build-c6 -D IDF_TARGET=esp32c6 -D SDKCONFIG=build-c6/sdkconfig build
```

The example resolves the library from this checkout. No registry release of
PandaCore is required.

## Try it on a development board

Use the serial console at 115200 baud. On first boot the console prints a
`Setup-xxxxxx` SSID and a randomly generated setup password. The password
changes after reboot. Use this serial output only on a development board
with a trusted console. For products, provide a per-device password through
a controlled onboarding channel.

1. Connect the phone or computer to the setup hotspot using DHCP.
2. Open the captive window or browse to `http://192.168.4.1/`.
3. Select **Scan networks** or type an SSID. Select **Test connection**.
4. Confirm with **Save connection** within 60 seconds of getting an IPv4
   address. The hotspot closes. No server listens for product traffic.
5. On the local network resolve `pandacore.local`. When the name is taken,
   try the same name with a dash and the final six MAC digits before `.local`.

The application stores one credential pair under `pc_example/network` in
ordinary NVS. A new pair replaces it only after a successful test and explicit
confirmation. This demonstration does not configure NVS encryption. The setup
page uses HTTP on the password-protected hotspot. Use a test network.
Network names and passphrases are limited by byte count, even for UTF-8 input.

## Hardware checks

| Scenario | Expected behavior |
|---|---|
| First boot without saved credentials | Protected AP appears. DNS resolves setup probes to the AP. |
| Android, iOS and Windows | Setup opens or the manual URL works. Verify scan and confirmation on each client. |
| Wrong password or router offline | Test ends after the configured connection timeout. The old NVS record survives. |
| Power cycle during trial | Device starts with the last confirmed settings. |
| No confirmation for 60 seconds | New credentials are discarded. The previous network is retried. |
| Router disappears during operation | Reconnect begins. If it times out, the AP appears and saved settings are retried periodically. |
| Router returns | The station obtains an IP and the AP, DNS and setup server shut down. |
| AP and STA both active | Setup requests via the station address are rejected. Only DHCP clients of the hotspot can submit settings. |
| Duplicate hostname | A MAC-suffixed name is selected. Test simultaneous boot as well. |

The setup AP shares a radio with the station. A channel change during a
connection trial can interrupt the client. Rejoin the hotspot and reload the
setup page if needed.

See the [API guide](../../API.md) for integrating the controller with another
application's storage and task model.
