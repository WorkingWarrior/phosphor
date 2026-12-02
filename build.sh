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
# Needs arduino-cli with the esp32:esp32 core installed (arduino-cli core install esp32:esp32).
# U8g2 is installed from the Library Manager. The radio decodes MP3 and AAC with Espressif's esp_audio_codec, a prebuilt
# library (Espressif licence, for Espressif chips only, not part of this repository): the first build downloads it from
# the Espressif component registry into .cache/ and checks its SHA-256.
# Besides the app image, build/phosphor-full.bin is written: bootloader + partitions + boot_app0 + app merged into one
# file that is flashed at offset 0x0 (for web installers or `esptool write_flash 0x0 build/phosphor-full.bin`).
# The flash layout is firmware/partitions.csv (it overrides the scheme in FQBN): 4.5 MB app slots and an "assets"
# partition at 0x910000 for build/assets.bin, the asset pack tools/pack_assets.py makes from assets/ (scene pictures,
# later fonts). A USB upload writes both; an OTA upload sends the app, then the pack to POST /assets.
set -euo pipefail
cd "$(cd "$(dirname "$0")" && pwd)"

TARGET="${1:-}"
SKETCH="firmware"
BUILD="build"
FQBN="esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc"
APP_MAX=4718592        # app0/app1 in firmware/partitions.csv (0x480000)
ASSETS_OFFSET=0x910000 # the assets partition
# USE_ESP_IDF_LOG: ESP_LOGx stay ESP-IDF's own log; without it Arduino.h turns them into its log_x, cut by CORE_DEBUG_LEVEL.
# LOG_LOCAL_LEVEL=3: our ESP_LOGI lines are compiled in (the core's sdkconfig keeps only errors); setup() lets them out.
DEFINES="-DBOARD_TOUCH349 -DUSE_ESP_IDF_LOG -DLOG_LOCAL_LEVEL=3"
U8G2_VERSION="2.36.18"
EAC_VERSION="2.6.2"
EAC_SHA256="6f9f06958b195bc3631cc092120ac00e21fa54594ef47c60950503f237bd809e"
EAC_DIR=".cache/esp_audio_codec-${EAC_VERSION}"

VERSION="${PHOSPHOR_VERSION:-$(git describe --tags --always 2>/dev/null || echo dev)}"

# The screen texts against the language tables (Lang*.cpp): a text without a translation, a broken table or a mistyped
# T()/TCTX() stops the build here, with the file and line.
python3 tools/check_i18n.py

command -v arduino-cli >/dev/null || { echo "arduino-cli not found: https://arduino.github.io/arduino-cli/"; exit 1; }

arduino-cli lib install "U8g2@${U8G2_VERSION}"

if [[ ! -f "$EAC_DIR/lib/esp32s3/libesp_audio_codec.a" ]]; then
  ZIP=".cache/esp_audio_codec-${EAC_VERSION}.zip"
  mkdir -p .cache
  echo "Downloading esp_audio_codec ${EAC_VERSION} ..."
  curl -fsSL --max-time 300 -o "$ZIP.part" \
    "https://components-file.espressif.com/components/espressif/esp_audio_codec/${EAC_VERSION}/espressif__esp_audio_codec-v${EAC_VERSION}.zip"
  SUM="$( (command -v sha256sum >/dev/null && sha256sum "$ZIP.part" || shasum -a 256 "$ZIP.part") | cut -d' ' -f1)"
  if [[ "$SUM" != "$EAC_SHA256" ]]; then
    rm -f "$ZIP.part"
    echo "esp_audio_codec download: SHA-256 mismatch ($SUM)"
    exit 1
  fi
  mv "$ZIP.part" "$ZIP"
  rm -rf "$EAC_DIR.tmp"
  unzip -q "$ZIP" -d "$EAC_DIR.tmp"
  mv "$EAC_DIR.tmp" "$EAC_DIR"
fi
EAC="$PWD/$EAC_DIR"
EAC_INCLUDES="-I$EAC/include -I$EAC/include/decoder -I$EAC/include/decoder/impl"

arduino-cli compile --fqbn "$FQBN" \
  --libraries libraries \
  --build-property "compiler.c.extra_flags=${DEFINES} ${EAC_INCLUDES}" \
  --build-property "compiler.cpp.extra_flags=${DEFINES} ${EAC_INCLUDES} -DFW_VERSION=\"${VERSION}\"" \
  --build-property "compiler.libraries.ldflags=-L$EAC/lib/esp32s3 -lesp_audio_codec" \
  --build-property "upload.maximum_size=${APP_MAX}" \
  --build-path "$BUILD" "$SKETCH"

# The esp32 core already writes the merged image next to the app binary.
if [[ -f "$BUILD/$SKETCH.ino.merged.bin" ]]; then
  cp "$BUILD/$SKETCH.ino.merged.bin" "$BUILD/phosphor-full.bin"
else
  # Fallback: merge by hand. ESP32-S3 offsets: bootloader 0x0, partition table 0x8000, boot_app0 0xe000, app 0x10000.
  PLATFORM="$(arduino-cli compile --fqbn "$FQBN" --show-properties "$SKETCH" | sed -n 's/^runtime.platform.path=//p')"
  esptool --chip esp32s3 merge_bin -o "$BUILD/phosphor-full.bin" --flash_mode dio --flash_freq 80m --flash_size 16MB \
    0x0 "$BUILD/$SKETCH.ino.bootloader.bin" \
    0x8000 "$BUILD/$SKETCH.ino.partitions.bin" \
    0xe000 "$PLATFORM/tools/partitions/boot_app0.bin" \
    0x10000 "$BUILD/$SKETCH.ino.bin"
fi
python3 tools/pack_assets.py assets "$BUILD/assets.bin" "$VERSION"
echo "Version: $VERSION"
echo "Built: $BUILD/$SKETCH.ino.bin (app), $BUILD/phosphor-full.bin (full flash image, write at 0x0),"
echo "       $BUILD/assets.bin (asset pack, write at $ASSETS_OFFSET)"

[[ -z "$TARGET" ]] && exit 0

if [[ "$TARGET" == /dev/* ]]; then
  arduino-cli upload --fqbn "$FQBN" --port "$TARGET" --input-dir "$BUILD" "$SKETCH"
  ESPTOOL="$(command -v esptool || command -v esptool.py || true)"
  [[ -z "$ESPTOOL" ]] && { echo "esptool not found: the asset pack was not written (pip install esptool)"; exit 1; }
  "$ESPTOOL" --chip esp32s3 --port "$TARGET" write_flash "$ASSETS_OFFSET" "$BUILD/assets.bin"
else
  TOKEN=""
  [[ -f "$SKETCH/secrets.h" ]] && TOKEN="$(sed -n 's/^#define OTA_TOKEN "\(.*\)"/\1/p' "$SKETCH/secrets.h")"
  if [[ -z "$TOKEN" ]]; then
    echo "OTA needs OTA_TOKEN in $SKETCH/secrets.h (copy secrets.h.example); it must also be flashed on the device."
    exit 1
  fi
  echo "OTA upload to $TARGET ..."
  curl -4 -fsS --max-time 120 -H "X-Token: $TOKEN" -F "firmware=@$BUILD/$SKETCH.ino.bin" "http://$TARGET/update"
  echo
  # then the asset pack, once the new firmware is up (a device still on the old partition table has no room for it)
  for _ in $(seq 1 30); do sleep 2; curl -4 -fsS --max-time 3 "http://$TARGET/status" >/dev/null 2>&1 && break; done
  curl -4 -fsS --max-time 120 -H "X-Token: $TOKEN" -F "assets=@$BUILD/assets.bin" "http://$TARGET/assets" ||
    echo "Asset pack not sent (old partition table? flash once over USB); scenes fall back to the plain drawing."
  echo
fi
echo "Uploaded to $TARGET"
