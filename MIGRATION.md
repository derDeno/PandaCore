# Adopting PandaCore in an existing ESP-IDF application

Start with one module and keep the application's entry points visible to its
existing clients. Capture reference builds, partition tables, flash and heap
usage, API responses and saved settings before selecting any PandaCore module.

## Add the component

For a local checkout, put the component root in `EXTRA_COMPONENT_DIRS`
before including the ESP-IDF project file and list its component name as an
application dependency. A restricted `COMPONENTS` list also needs the ESP-IDF
dependencies listed in the [API guide](API.md).

A registry consumer can declare `derdeno/pandacore` and an exact released
version in its `idf_component.yml`. Retain the resolved lock file for the
release build.

## Keep the interfaces

| Area | Work for the application |
|---|---|
| WLAN | Load and save the existing credential record. Retain the previous record until a candidate has a lease and the user confirms it. |
| HTTP | Register existing paths and methods and preserve status codes, JSON fields and access checks. Keep management access separate from the setup AP. |
| OTA | Keep the existing upload format and partition table. Supply the trusted application offset if the product takes a merged image. Apply existing SDK signing and rollback settings and supply a product self-test. |
| Storage | Use the existing namespaces, keys and codecs. Adapt older records during load. Validate backups first and stage imports without erasing old values. |
| Web | Add shared assets where their route contract fits. Keep device controls and existing client integrations during the migration. |
| MQTT | Preserve base topics, discovery unique IDs, compatible payloads and enabled commands. Republish discovery and subscribe after reconnect. |

## Verify on each target

- Compare behavior against the reference firmware before removing the old code.
- Upgrade a board with real saved settings and verify the previous firmware can
  still boot after a failed upgrade attempt.
- Verify API authorization, rejected image formats, interrupted transfers,
  partition slot limits and boot validation on a dedicated test device.
- Check browser behavior, mobile setup, MQTT reconnect and the identity of
  existing Home Assistant entities.
- Record the library version, build options and resource measurements alongside
  the product release. Each application ships its own firmware image.
