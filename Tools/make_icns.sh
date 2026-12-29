#!/bin/bash
# Regenerates Resources/AppIcon.png and Resources/AppIcon.icns from Source/UI/AppIcon.h.
# Each size is rendered natively (no downscaling) and packed with Apple's iconutil.
#   cmake -S . -B build -DNAM_BUILD_TOOLS=ON && cmake --build build --target NAMHelperIconRenderer
#   Tools/make_icns.sh
set -euo pipefail
cd "$(dirname "$0")/.."
RENDER="build/NAMHelperIconRenderer_artefacts/Release/NAMHelperIconRenderer"
SET="$(mktemp -d)/AppIcon.iconset"
mkdir -p "$SET"
for s in 16 32 128 256 512; do
  "$RENDER" "$SET/icon_${s}x${s}.png" "$s" > /dev/null
  "$RENDER" "$SET/icon_${s}x${s}@2x.png" "$((s * 2))" > /dev/null
done
"$RENDER" Resources/AppIcon.png 1024 > /dev/null
iconutil -c icns "$SET" -o Resources/AppIcon.icns
rm -rf "$(dirname "$SET")"
echo "wrote Resources/AppIcon.png and Resources/AppIcon.icns"
