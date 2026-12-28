#!/usr/bin/env bash
# Cloudflare Pages build command: bash scripts/build_pages.sh
# Output directory: web
# Build and validate the ESP32-S3 firmware before deploying the complete website.
set -Eeuo pipefail
cd "$(dirname "$0")/.."

step='initializing build'
on_failure() {
  result=$?
  printf '\nERROR: Cloudflare Pages build failed during: %s (exit %s).\n' "$step" "$result" >&2
  printf 'The website and firmware were not validated; this deployment must not be published.\n' >&2
  exit "$result"
}
trap on_failure ERR

export PLATFORMIO_SETTING_ENABLE_TELEMETRY=no
export PLATFORMIO_CORE_DIR="$PWD/.platformio"

printf 'Building Local Desk AI version %s with Python %s\n' "$(cat VERSION)" "$(python3 --version 2>&1)"

step='checking for private files'
for private_file in include/secrets.h include/arduino_secrets.h arduino_secrets.h; do
  if [[ -e "$private_file" || -L "$private_file" ]]; then
    echo "Refusing public build: remove $private_file first." >&2
    exit 1
  fi
done

step='generating firmware version header'
python3 scripts/generate_version.py

step='preparing a clean public firmware output'
rm -rf web/firmware .pio/build/crowpanel_v12_local_ai

step='creating isolated PlatformIO build environment'
python3 -m venv .build-venv
# shellcheck source=/dev/null
source .build-venv/bin/activate

step='installing PlatformIO and esptool'
python -m pip install --disable-pip-version-check --no-input -r tools/requirements-build.txt

step='checking website JavaScript'
if command -v node >/dev/null 2>&1; then
  node --check web/assets/site.js
fi

step='compiling CrowPanel ESP32-S3 firmware'
python -m platformio run -e crowpanel_v12_local_ai

step='exporting factory and update binaries for browser installer'
python tools/export_web.py

step='verifying manifests, offsets, partition layout and SHA-256 checksums'
python tools/verify_release.py

trap - ERR
printf '\nSUCCESS: Site and browser-installable firmware are verified. Cloudflare Pages must publish web/.\n'
