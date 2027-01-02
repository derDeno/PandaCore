# PandaCore API

Include `pandacore/pandacore.hpp` in the application. This header exposes system
information and the enabled modules. Enable options in **PandaCore** under
`menuconfig` or set the corresponding `CONFIG_` entries in `sdkconfig.defaults`
before the first build. All optional modules default to off.

## System

`pandacore::system_info()` returns a snapshot with `target`, `idf_version`,
`uptime_us`, `free_heap`, `minimum_free_heap` and `boot_id`. Heap values are in
bytes. The boot ID is a random diagnostic marker shared by calls during the
same boot. Do not use it as an authentication token.

Include `pandacore/hostname.hpp` to call
`pandacore::fallback_hostname(base, mac, output, capacity)`. The helper appends
a dash and the final three MAC octets in lowercase hex. Pass a six-byte MAC
array and a separate output buffer. The base must be a single DNS label of up
to 56 ASCII letters, digits or internal hyphens. A 64-byte buffer accommodates
the longest result including its terminator. Invalid input returns false.

## PCB identity

Enable `CONFIG_PANDACORE_PCB_IDENTITY=y` and include
`pandacore/pandacore.hpp` or `pandacore/pcb_identity.hpp`.

```cpp
const char* serial = pandacore::pcb_serial();
const char* hardware = pandacore::pcb_hw();
```

The module selects the reader for the build target. ESP32 reads the PandaLED
layout as little-endian words from `BLOCK3`. ESP32-C3, ESP32-S3 and ESP32-C6 read
`BLOCK_USR_DATA` (`EFUSE_BLK3`) as bytes. Both decode the first 17 bytes
as printable ASCII in the form `serial|revision`.

The first call reads and caches both values. The returned strings stay valid
until reboot. A missing or malformed field returns an empty string. A read
failure or a record without the separator yields two empty strings.

## Captive DNS

Enable `CONFIG_PANDACORE_CAPTIVE_DNS=y`. Pass a writable packet, the received
length, the full buffer capacity and four IPv4 address bytes in network order.

```cpp
const uint8_t ip[] = {192, 168, 4, 1};
size_t bytes = pandacore::captive_dns::reply(packet, received, capacity, ip);
```

Send exactly the returned number of bytes to the requester through the setup
interface. A zero result means discard the packet. One uncompressed IN A
question gets an IPv4 response with a zero TTL. Other question types get an
empty answer. Additional records are removed. In standalone mode the caller
owns the socket. When the built-in setup portal runs, it owns DNS on the AP.

## Integrating an existing Wi-Fi setup flow

Enable `PANDACORE_WIFI_STATION` and include `pandacore/wifi_station.hpp` to use
the synchronous station helpers with an application-owned portal. Include
`esp_wifi` in a restricted component list. Supply the application's event
group, IP and disconnect event bits and connected flag in `wifi_station::Events`.
The application owns the radio lifecycle and updates the flag before signaling
the matching event bit. Connection methods wait up to the supplied RTOS tick
budget. Call them from a task that can block.

Use `wifi_station::test_and_restore` during setup with RAM-only Wi-Fi storage
and serialize it with scans and reconnect attempts. It tests the requested
SSID, checks that the station got an IP on that network and restores the
previous driver configuration before reporting success. Make any persistence
or restart decision in the application. This interface works with an existing
setup page that saves credentials after the trial has ended.
A failed restoration also returns false, even if the candidate connected.

## Wi-Fi station and setup portal

Include `pandacore/network.hpp` and use the `pandacore::network` namespace.
The [network example](examples/network/main/main.cpp) shows the startup sequence.
Wi-Fi is disabled by default.

| Kconfig option | Default | Meaning |
|---|---|---|
| `PANDACORE_WIFI` | off | Station, scan, credential tests and automatic reconnection |
| `PANDACORE_WIFI_TIMEOUT_MS` | 20000 | Overall connection attempt window, including retries |
| `PANDACORE_WIFI_RETRY_MS` | 30000 | Delay before retrying saved credentials while offline |
| `PANDACORE_AP_FALLBACK` | off | Start a WPA2 setup AP when there is no usable connection |
| `PANDACORE_CAPTIVE_PORTAL` | off | Requires AP fallback and selects captive DNS. Adds HTTP on port 80. |
| `PANDACORE_MDNS` | off | Advertise a local name once the saved connection is online |

For applications using a restricted component list, include `esp_wifi`,
`esp_netif` and `esp_event`. The built-in portal also needs `esp_http_server`,
`lwip`, SoftAP and DHCP server support. For mDNS add `espressif/mdns` to the
application manifest, as in [the example](examples/network/main/idf_component.yml).
Station-only projects can omit that dependency.

### Ownership and initialization

Initialize NVS, the TCP/IP stack and the default event loop in the application.
Call `start(config)` once per boot before creating other Wi-Fi interfaces.
PandaCore owns the Wi-Fi driver and the default STA and optional AP interfaces
for the lifetime of the application. Do not initialize a second mDNS responder
or use the portal ports while the portal is active. Treat a failed start as
an initialization failure and report it to the application.

Set `Config::hostname` to one DNS label of 1–32 bytes. Set `saved` to the
previously stored credentials or leave it empty for initial setup. SSIDs are
1–32 bytes. Passwords are 8–63 bytes, or empty for an open station network.
The setup AP always needs a nonempty WPA2 password. Credentials are copied
during startup. Wi-Fi driver storage is RAM only.

Provide `Config::save` for provisioning. This callback runs in the polling
task and commits the SSID and password as one record. Return true only after
the commit succeeds. On failure keep the old record available. The built-in
portal requires this callback. Do not log submitted credentials.

### Running the controller

Call `poll()` frequently from the same task as the other network functions.
The example uses a 20 ms delay. HTTP handlers enqueue commands for that task.
Scans and station connections run asynchronously. The initial mDNS collision
query can take 750 ms, and saving settings and closing the HTTP server may
also block. Use a separate task for real-time hardware work.

| Function | Contract |
|---|---|
| `status()` | Snapshot with phase, last error, AP, portal and mDNS flags and current hostname. |
| `open_setup()` | Disconnect the online station and allow three minutes for manual setup before automatic reconnection. |
| `scan()` | Start a scan during setup. Read `results()` when scanning has finished. |
| `results()` | Borrow up to 12 distinct, nonempty SSIDs with RSSI and open-network flag. Copy before the next scan. |
| `test(pair)` | Try a candidate during setup. A true return only means the test started. |
| `confirm()` | In the ready phase, check the current SSID and IP again, then call `save`. |
| `cancel()` | Abort setup work and try the previously saved credentials if present. |

The ready phase lasts 60 seconds. A timeout, lost connection, cancellation
or failed save discards the candidate and retries the previous network.
A successful save closes setup on the next poll. No reboot is required.
Obtaining a local IPv4 address does not establish internet reachability.
For mDNS, a name conflict triggers a MAC-suffixed fallback. A second conflict
withdraws the responder temporarily and retries discovery after 30 seconds.

## Diagnostic log

Enable `CONFIG_PANDACORE_LOGGING=y`. The shared buffer uses
`CONFIG_PANDACORE_LOG_CAPACITY` bytes of static storage plus bookkeeping.
The default is 8192 bytes and the accepted range is 256 to 65536.

```cpp
pandacore::logs::write("ready\n", 6);
char chunk[128];
auto result = pandacore::logs::read(0, chunk, sizeof(chunk));
```

Use a valid buffer for the supplied length. Consume exactly `result.size`
bytes without assuming a terminating NUL. Each reader keeps its own
`result.next` cursor. Reset it to zero on boot ID changes. A true
`result.dropped` means older bytes were overwritten. Small reads can continue
from the returned cursor. Use `parseCursor(text, limit, value)` to validate
decimal cursor strings.

The shared read and write calls are for task context and copy under a lock.
Prefer small chunks. They do not redirect ESP-IDF logs or write to USB.
For caller-owned storage, use `pandacore::logs::Buffer<N>` and synchronize
access in the application.

## Web assets

Enable `CONFIG_PANDACORE_WEB_ASSETS=y`. List one file per line in the
application's `web/assets.txt`. Use paths relative to `web/`, e.g.
`index.html` or `theme/style.css`. Allowed extensions are `.html`, `.css`,
`.js`, `.json` and `.svg`. Use ASCII letters, digits, underscores, dots, hyphens and
directory separators. Blank lines, duplicate paths and traversal are errors.

```cpp
if (const auto* asset = pandacore::web::find("/index.html")) {
    // Serve asset->gzip with asset->size bytes and asset->mime.
    // Send Content-Encoding: gzip.
}
```

Lookups are exact and exclude query strings. Missing paths return `nullptr`.
The application decides how to map `/` and restrict access. Asset pointers
refer to immutable firmware data. The packer preserves the original bytes.

CMake watches the list and its files. PlatformIO can skip CMake on incremental
builds. In that case enable the included post script as shown in the
[features environment](examples/minimal/platformio.ini), adjusting the path
to the component. It refreshes the generated include before compilation.

A line prefixed with `@` resolves to the component's `web/` directory and
keeps the original URL path. The device example selects the shared page,
styles, scripts and language catalogs with its own [manifest](examples/device/web/assets.txt).
Serve `/i18n/en.json` and `/i18n/de.json` alongside the page so language selection works before login.
An application can register custom routes alongside the shared assets.
Use the device console's documented route contract when adding the full page.

For application-specific pages, serve `web/shared/i18n.js` and call
`createPandaCoreI18n(select, loadCatalog)` with a language select and a function
returning a dictionary for each selectable language. Mark text with `data-i18n`
and use `setMessage` for text generated at runtime. The controller applies the
browser language, saves manual selections per browser origin and falls back to
English. A page may use its English text as the key and supply an empty English
dictionary.

### Firmware update card

List `@shared/ota.js`, `@shared/ota.css` and `@shared/release-notes.js` in
`web/assets.txt`. Serve all three at their original paths. The card loads its
stylesheet alongside the script inside a shadow root. The release notes
renderer supports Markdown. Without it, notes appear as plain text.

```html
<div id="firmware-update" hidden></div>
<script defer src="/shared/release-notes.js"></script>
<script defer src="/shared/ota.js"></script>
<script defer src="/settings.js"></script>
```

In the application's settings script, supply the device API and progress
handlers. This example assumes an authenticated `request` helper that rejects
failed HTTP responses and returns a Response on success.

```js
const path = "/api/v1/update/github";
const status = async force => {
    const response = force
        ? await request(path + "/check", {method: "POST", headers: {"Content-Type": "application/json"}})
        : await request(path, {cache: "no-store"});
    return response.json();
};
const card = PandaOta.mount(document.getElementById("firmware-update"), {
    currentVersion: () => device.firmware_version,
    status,
    async install(tag) {
        showProgress();
        return (await request(path, {
            method: "POST", headers: {"Content-Type": "application/octet-stream"}, body: tag
        })).json();
    },
    onResult: result => finishProgress(result?.state === "staged"),
    onError: error => showError(error)
});
```

- Mount once per host. The installed version may be a promise. The initial
  check uses `status(false)`. Only a manual refresh calls `status(true)`.
  Return the `github_ota::HttpUpdates` response, or `null` to hide the card.
- The card polls pending checks for up to 40 seconds. It shows
  `published_tag` even for incompatible releases. Only an offer with a
  `tag` enables review. Confirming calls `install(tag)` once. PandaCore polls
  `installing` for up to 150 seconds and calls `onResult` with the last
  response. Only `staged` indicates success. The application handles restart.
  Installation request errors go to `onError` and trigger a new status check.
- Optional `translate(key, english)` supplies localized text. For an English-keyed
  catalog, use `translate: (_, text) => language.translate(text)`.
  Call `card.render()` after language changes. The card inherits the host font
  and CSS variables such as `--paper`, `--ink`, `--line`, `--primary` and `--green`.
- Use `card.setBusy(true)` during a manual upload and `card.setBusy(false)`
  on failure. `card.refresh()` checks cached status and `card.review()` opens
  the current offer. For a dashboard without a card, use
  `const result = await PandaOta.check(status)` and
  `PandaOta.hasOffer(result) && !result.reinstall` to show an update badge.

## Application HTTP

Enable `PANDACORE_HTTP` and include `esp_http_server` when restricting the
component list. Pass the server a persistent array of `http::Route` entries.
One server supports up to 24 exact routes. Supply distinct data and control
ports if an application runs multiple HTTP servers.

Routes require the application's authorization callback by default.
`Access::public_read` allows a GET without a request body. Each handler
declares a maximum body size in bytes. Zero means no body. A denied or oversized
request is rejected before the route handler runs. Implement state changes as
authorized POST routes.

Handlers and authorization callbacks run on the HTTP task. Keep the route
array and callback contexts alive until the server stops. Start and stop from
the application task. `http::read_body` reads an entire body into a provided
buffer. Stream large requests directly from the SDK with bounded reads.
Use `http::json` with valid, application-generated JSON and `http::asset` for
an embedded file. The default application server uses plaintext HTTP.
Deploy management endpoints behind protected transport and keep project
authorization separate from provisioning.

### Integrating an existing HTTP server

Use `http::start_transport` with the application's ESP-IDF server settings
and native `httpd_uri_t` entries. Entries are registered in array order, so
place wildcard fallbacks after specific routes. Keep callback contexts alive
until the server stops. The application supplies its existing authorization,
request limits and error responses. On a registration error, the helper
attempts to stop the server. If stopping fails, its handle stays available
for cleanup.

Use `http::read_body_bytes` when the caller owns the error response. It reads
exactly the declared length within the buffer and leaves text termination to
the caller. Use `http::json` after setting any status and headers required by
the existing API.

### Shared console routes

| Route | Request or response |
|---|---|
| `GET /api/info` | `target`, `idf_version`, `uptime_us`, `free_heap`, `minimum_free_heap`, `boot_id` |
| `GET /api/logs` | UTF-8 diagnostic text |
| `GET /api/settings` | Application backup bytes |
| `POST /api/settings` | Validates and restores backup bytes |
| `POST /api/ota` | Streams a raw application image and stages it |
| `GET /api/ota/github` | Checks the repository and reports the status, release tag, notes and whether the offer reinstalls the running version |
| `POST /api/ota/github` | Accepts the displayed tag as plain text and starts the download on the device |
| `POST /api/restart` | Requests an application-managed restart |
| `GET /api/release?version=...` | Compares a supplied stable version with the running version |

The bundled device page uses these routes and an `Authorization: Bearer`
header. The example uses one settings byte to opt into heap telemetry. Keep
the same format for that control or adapt the page to the product schema.

## OTA and release notices

Enable `PANDACORE_OTA`. A restricted build needs `app_update`,
`bootloader_support`, `esp_app_format` and `esp_partition`. Configure a
valid OTA layout in the application and supply its signature policy via ESP-IDF.

`ota::install` reads a bounded stream and writes to the inactive app slot.
The installed project's name is the default identity. A trusted
`Policy::application_offset` can skip the prefix of a known merged image.
Only the app bytes are written. The application supplies a reader with a
total time limit, hardware preparation, optional post-write checks and cleanup.
The ESP-IDF image validator runs before switching the boot partition.
An incomplete upload aborts the write.

`ota::install_detailed` also reports the failure phase. Adapters can use it
to preserve existing responses for size, upload, application identity,
writing, validation and boot selection errors. The simpler `install` returns
the same ESP-IDF error code without the phase.

An application that owns its OTA writes can set `Policy::allow_boot_mismatch`
to accept a recovery upload after the bootloader falls back to the running
slot. Core still protects an image selected by its updater during this boot
while a restart is pending.

Schedule a restart after successfully sending the response. On a
rollback-enabled layout, call `pending_verification()` after restart and run the
application self-test. Call `confirm_running()` on success or `reject_running()`
on failure. Check their return values. An upload alone does not confirm a boot.

`releases::newer_stable` compares `major.minor.patch` version triples.
`releases::applicable` also checks the configured project, hardware identifier
and HTTPS link before an update notice is shown. Supply metadata from the
application's trusted provider and check the download origin there. The
version and compatibility checks never download or install an image.

### GitHub Releases

Enable `PANDACORE_GITHUB_OTA` together with `PANDACORE_OTA`, HTTPS in
`esp_http_client` and the ESP-IDF certificate bundle. A restricted build also
includes `esp_http_client` and `mbedtls`. Add `espressif/cjson` to the product
manifest when ESP-IDF has no built-in `json` component. Synchronize the device
clock before checking releases. Run `github_ota::check` and `github_ota::install`
in a worker task to keep device services responsive.

```cpp
const pandacore::github_ota::Config source{"derDeno/PandaDesk", "pandadesk"};
pandacore::github_ota::Release offer;
const auto result = pandacore::github_ota::check(
    source, esp_app_get_description()->version, offer);
```

A source accepts a public `owner/repo` or `https://github.com/owner/repo` link.
PandaCore reads `/repos/<owner>/<repo>/releases/latest`, compares stable
`major.minor.patch` versions, and accepts an optional `v` on the tag. Publish
the raw app as `<prefix>-v<version>-ota.bin`, for example `pandadesk-v2.1.0-ota.bin`.
`Config::asset_regex` can override the default with a full-name POSIX ERE. For
example, `^pandadesk-rev2-v[0-9]+\.[0-9]+\.[0-9]+-[0-9]{8}-ota\.bin$`
matches filenames with a board revision and `YYYYMMDD` date. Choose a prefix or
pattern specific to the hardware and publish exactly one matching, uploaded app
that fits its OTA slot. An ambiguous match suppresses the offer.

An offer is returned for `Check::available` (newer) and `Check::reinstall`
(same stable version). An older release is never offered. The optional
`published_tag` field in the HTTP response and `Release` reports the latest
stable GitHub tag even when it is older or lacks a compatible asset. Use
`tag` from an available offer for installation. Applications using
`PANDACORE_HTTP` can use `github_ota::HttpUpdates` for background checks,
release status and installation. The application supplies the route access
controls and decides when to restart. A manual check route can call
`status(request, true)` to clear the cached offer and start a fresh check before
the current deadline. The check sets the next deadline on completion. If a
check is already running, the response reports its status.

Keep the returned `Release` on the device and display its tag and notes. After
an authorized confirmation of that tag, call `github_ota::install` with the
stored offer and the product's OTA policy. PandaCore streams the verified HTTPS
response into the inactive slot. The image must match the ESP-IDF project and
the release tag. The same `prepare`, `validate` and `finished` callbacks are
available for product-specific checks. Request a restart after staging and
confirm or reject the new boot using the product's self-test. The example uses
a separate **Restart device** action. The manual upload route stays available.

## Storage, backup and sessions

Enable `PANDACORE_STORAGE` and include `nvs_flash` in a restricted build.
Initialize NVS in the application. For an existing schema, open it with
`storage::Namespace(name, NVS_READONLY)` or `NVS_READWRITE`. Check
`status()`, then pass `handle()` to the ESP-IDF NVS functions for the
stored types. Call `commit()` explicitly after successful writes. The
namespace handle closes when the object leaves scope, or earlier with
`close()`.

`storage::Record` describes a bounded
blob with an application-supplied validator. `load` receives the output
capacity by reference and reports the actual length. Treat a failed read as
invalid. `save` validates the complete record before committing one NVS entry.
Use the same validator when restoring snapshots. An existing product owns
its namespace, keys, codec, protections and resets. Store sensitive fields
separately before exposing backup downloads.

Enable `PANDACORE_SESSIONS` for up to four concurrent bearer tokens with
monotonic expiration. Issue tokens after application authentication and with
the ESP-IDF entropy source enabled. The store can validate, revoke and clear
tokens. Tokens live in RAM and expire on reboot. Credential verification and
access policy remain in the application.

## MQTT and Home Assistant

Applications with an established MQTT protocol can pass their ESP-MQTT
settings and event callback to `mqtt::start_transport`. The caller owns
transport security, broker settings and the client lifecycle after startup.
The callback receives the original message metadata, including the retain
flag and fragment offsets. Use `mqtt::complete_message` to require a complete,
nonempty message before processing it. Use `mqtt::publish_now` for direct
publication with explicit QoS and retain settings.

Enable `PANDACORE_MQTT` and provide an ESP-MQTT component. The device example
uses the `espressif/mqtt` dependency. Assign each device a stable client ID
and availability topic. Use `mqtts://` with a trusted CA or the configured ESP-IDF
certificate bundle. Plain `mqtt://` accepts connections without credentials.

Start and stop the client from the application task. Keep configuration
strings and callback context alive until stop. Connection and message handlers
run on the MQTT task. Subscribe again on each connection. The bounded receiver
joins fragments up to 512 payload bytes and 192 topic bytes. Copy message
views if another task needs them. Publishing queues up to 4096 payload bytes
per call in a bounded outbox. Check the returned message ID or failure code.

Enable `PANDACORE_DISCOVERY` for Home Assistant sensor, binary sensor, switch, button, number, lock and firmware update
payloads. Publish the generated JSON as a retained message on its generated
topic after connecting. Keep device and object IDs stable. Choose state and
command topics in the application, supply an existing unique ID or value
template when needed, and validate commands before changing the
device. Availability is retained and uses the broker's Last Will for lost
connections. An orderly shutdown sends a best-effort offline message.

Set `Entity::device` to include the manufacturer, model, serial number,
firmware version, hardware revision and web interface URL in the Home Assistant
device registry. Empty fields are omitted. Use the same `device_id` for every
entity on the board. With `PANDACORE_PCB_IDENTITY` enabled, `pcb_serial()` and
`pcb_hw()` supply the identity fields for a programmed board.

Use `Domain::update` with a dedicated state topic and publish the retained
JSON from `discovery::firmware_state` there. This entity displays the installed
version, compatible available version, optional release link and installation
progress. Supply `in_progress` when only the activity is known, or pass a
percentage from 0 to 100. Use an empty latest version when no newer release
should be advertised. Installation takes place through the application's
update interface.

An application using `github_ota::HttpUpdates` can poll `update_status()` while
MQTT is connected to share the Web UI's compatibility check and download
state. The method schedules checks on the existing worker and immediately
returns the current result. The device example publishes changed states and
republishes on broker reconnect.

`discovery::config_topic` also builds a topic for an application-supplied
entity payload, including buttons, numbers and locks. Use the existing
component, device ID and object ID when migrating an application. Publish an
empty retained payload to the same topic to clear a previously advertised
entity. The application owns the JSON schema and unique IDs for these payloads.

Buttons use a null state topic. Buttons, numbers and locks require a command
topic. Set `Entity::number` to a finite increasing range, a positive step and
the slider flag. Optional `device_class`, sensor `state_class` and
`configuration` set the corresponding Home Assistant metadata.

## Integrated device services

Enable `PANDACORE_DEVICE` for a single device with the following options in
`sdkconfig.defaults`. Include the mDNS, MQTT and cJSON components in the
application manifest and enable the certificate bundle and HTTPS for GitHub OTA.

```ini
CONFIG_PANDACORE_DEVICE=y
CONFIG_PANDACORE_WIFI_STATION=y
CONFIG_PANDACORE_CAPTIVE_DNS=y
CONFIG_PANDACORE_PCB_IDENTITY=y
CONFIG_PANDACORE_LOGGING=y
CONFIG_PANDACORE_WEB_ASSETS=y
CONFIG_PANDACORE_HTTP=y
CONFIG_PANDACORE_OTA=y
CONFIG_PANDACORE_GITHUB_OTA=y
CONFIG_PANDACORE_STORAGE=y
CONFIG_PANDACORE_MQTT=y
CONFIG_PANDACORE_DISCOVERY=y
```

This profile owns the Wi-Fi driver, default event loop, HTTP server and MQTT
task. It uses the station helpers and selects sessions. Leave `PANDACORE_WIFI`
off because that controller owns a separate provisioning flow. Use the
standalone network module when a protected setup AP is required.

1. Call `logs::start_capture()` once to mirror ESP logging into the bounded
   log buffer. Initialize NVS and any hardware needed by your callbacks.
2. Pass a `device::api::Config` from `pandacore/device_http.hpp` to
   `device::api::configure`. Keep all referenced strings and routes alive.
   Supply the repository and asset prefix, translation asset path, wrong-image
   error JSON and up to 13 application routes. Use `add_status` to include
   the network, MQTT, uptime and firmware fields in `GET /api/v1/state`.
3. Start `device::wifi::start(nvs_available, name, hostname)` from
   `pandacore/device_wifi.hpp`. The DHCP and AP name adds a four-digit MAC
   suffix to the name (up to 26 characters). The mDNS label (up to 58
   characters) gets a suffix only on conflict. Lost connections trigger
   retries, an open setup hotspot and recovery. Setup limits HTTP access
   to the portal, Wi-Fi scan and credential submission. A pending OTA image
   is confirmed after successful server and route registration.
4. Call `device::mqtt::start` with the callbacks in `pandacore/device_mqtt.hpp`.
   The device profile retains the existing plain TCP broker settings and uses
   the `wifi` and `mqtt` NVS namespaces. Use on a trusted LAN. Callbacks run
   on MQTT tasks. Copy command views before queuing work. The state callback
   transfers a cJSON object to the publisher. Capability changes, reconnection,
   a Home Assistant birth message, an IP change or `refresh()` trigger discovery.
   The command callback receives only complete, non-retained commands.

The `/api/v1/settings/device` routes use the application settings callbacks.
Export only non-secret fields. Validate partial saves and require a complete
schema for restores. Validation-only calls must have no side effects.
Backup requests require a one-hour bearer token printed to the serial console
on the first successful station connection. POST `/api/v1/backup` saves a
versioned settings snapshot in NVS, GET downloads it, and POST
`/api/v1/restore` validates and applies a file of up to 512 bytes. These
tokens protect only the backup and restore routes. Existing LAN routes keep
their previous access policy. HTTP traffic is unencrypted.

List `@shared/i18n.js`, `@shared/setup.js`, `@shared/device.js` and
`@shared/release-notes.js` in the web asset manifest. The application supplies
the HTML, translations and branding. The setup page calls `bindPandaSetup(language)`.
The device page defines `pandaDevice` with the language controller, repository,
prefix, wrong-project error key and message before loading the classic device
script. Call `bindDeviceServices(onRestore)` once after the controls exist.
The PandaDesk firmware provides the reference markup and application callbacks.
