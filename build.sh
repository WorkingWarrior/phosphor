#!/usr/bin/env bash
# Build (and optionally flash) the Phosphor firmware for the Waveshare ESP32-S3-Touch-LCD-3.49.
#
#   ./build.sh                     compile only; outputs in build/
#   ./build.sh /dev/cu.usbmodemXXX upload over USB (serial port path)
#   ./build.sh phosphor-1a2b.local upload over Wi-Fi (OTA); needs OTA_TOKEN in firmware/secrets.h
#
# The firmware reports the version in /status, the log and the installer: env PHOSPHOR_VERSION (CI sets the tag name),
# else `git describe --tags --always` (v1.0.2, or v1.0.2-3-g1a2b3c4 between releases), else "dev".
#
# Needs ESP-IDF v6.1 in the environment (`. $IDF_PATH/export.sh`, or the activate script of an EIM install), so that
# idf.py runs. firmware/ is the ESP-IDF project; settings are in firmware/sdkconfig.defaults.
# Downloaded on the first build: the components in firmware/main/idf_component.yml from the Espressif registry
# (mdns, littlefs, qrcode, and esp_audio_codec, the radio's MP3/AAC decoders: a prebuilt library under Espressif's
# licence, for Espressif chips only, not part of this repository) into firmware/managed_components/, and U8g2's C
# library into .cache/ (firmware/components/u8g2, checked against its SHA-256).
# Besides the app image, build/phosphor-full.bin is written: bootloader + partitions + OTA data + app merged into one
# file that is flashed at offset 0x0 (for web installers or `esptool write-flash 0x0 build/phosphor-full.bin`).
# The flash layout is firmware/partitions.csv: 4.5 MB app slots and an "assets" partition at 0x910000 for
# build/assets.bin, the asset pack tools/pack_assets.py makes from assets/ (scene pictures, later fonts). A USB upload
# writes both; an OTA upload sends the app, then the pack to POST /assets.
set -euo pipefail
cd "$(cd "$(dirname "$0")" && pwd)"

TARGET="${1:-}"
PROJECT="firmware"
BUILD="build"
ASSETS_OFFSET=0x910000 # the assets partition

VERSION="${PHOSPHOR_VERSION:-$(git describe --tags --always 2>/dev/null || echo dev)}"

# The screen texts against the language tables (Lang*.cpp): a text without a translation, a broken table or a mistyped
# T()/TCTX() stops the build here, with the file and line.
python3 tools/check_i18n.py
# The NVS namespaces, keys and value types (tools/check_nvs_keys.py): a change would lose the owner's settings on update.
python3 tools/check_nvs_keys.py
# Include directions of the layered code (report only until the GUI refactor's stage 4).
python3 tools/check_layers.py

command -v idf.py >/dev/null || { echo "idf.py not found: set up ESP-IDF v6.1 first (. \$IDF_PATH/export.sh)"; exit 1; }

# The app slot size comes from firmware/partitions.csv: idf.py fails the build when the app does not fit.
idf.py -C "$PROJECT" -B "$BUILD" -DPHOSPHOR_VERSION="$VERSION" build
idf.py -C "$PROJECT" -B "$BUILD" merge-bin -o phosphor-full.bin
python3 tools/pack_assets.py assets "$BUILD/assets.bin" "$VERSION"
echo "Version: $VERSION"
echo "Built: $BUILD/phosphor.bin (app), $BUILD/phosphor-full.bin (full flash image, write at 0x0),"
echo "       $BUILD/assets.bin (asset pack, write at $ASSETS_OFFSET)"

[[ -z "$TARGET" ]] && exit 0

if [[ "$TARGET" == /dev/* ]]; then
  idf.py -C "$PROJECT" -B "$BUILD" -p "$TARGET" flash
  python -m esptool --chip esp32s3 --port "$TARGET" write-flash "$ASSETS_OFFSET" "$BUILD/assets.bin"
else
  TOKEN=""
  [[ -f "$PROJECT/secrets.h" ]] && TOKEN="$(sed -n 's/^#define OTA_TOKEN "\(.*\)"/\1/p' "$PROJECT/secrets.h")"
  if [[ -z "$TOKEN" ]]; then
    echo "OTA needs OTA_TOKEN in $PROJECT/secrets.h (copy secrets.h.example); it must also be flashed on the device."
    exit 1
  fi
  echo "OTA upload to $TARGET ..."
  curl -4 -fsS --max-time 120 -H "X-Token: $TOKEN" -F "firmware=@$BUILD/phosphor.bin" "http://$TARGET/update"
  echo
  # then the asset pack, once the new firmware is up (a device still on the old partition table has no room for it)
  for _ in $(seq 1 30); do sleep 2; curl -4 -fsS --max-time 3 "http://$TARGET/status" >/dev/null 2>&1 && break; done
  curl -4 -fsS --max-time 120 -H "X-Token: $TOKEN" -F "assets=@$BUILD/assets.bin" "http://$TARGET/assets" ||
    echo "Asset pack not sent (old partition table? flash once over USB); scenes fall back to the plain drawing."
  echo
fi
echo "Uploaded to $TARGET"
