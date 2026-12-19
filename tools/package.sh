#!/bin/sh
# Builds the zip that goes on the SD card:
#   tools/package.sh build/mister out/
# Unzip it at the root of the card (/media/fat).
set -e
BUILD=${1:?usage: package.sh BUILD_DIR OUT_DIR}
OUT=${2:?usage: package.sh BUILD_DIR OUT_DIR}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VERSION=$(sed -n 's/^project(spark VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")${SPARK_VERSION_SUFFIX:-}
STAGE="$OUT/stage"

rm -rf "$STAGE"
mkdir -p "$STAGE/spark/licenses" "$STAGE/Scripts"
cp "$BUILD/spark" "$STAGE/spark/spark"
cp "$ROOT/dist/spark/spark_boot.sh" "$STAGE/spark/"
cp "$ROOT/dist/Scripts/"*.sh "$STAGE/Scripts/"
# Mozilla's certificate authorities (from Python's certifi package), so curl can
# check GitHub and the other servers on a card whose Linux has no list.
CACERT=${SPARK_CACERT:-$(python3 -c 'import certifi; print(certifi.where())' 2>/dev/null || true)}
if [ -z "$CACERT" ] || [ ! -s "$CACERT" ]; then
    echo "package.sh: no certificate list: pip install certifi, or set SPARK_CACERT" >&2
    exit 1
fi
cp "$CACERT" "$STAGE/spark/cacert.pem"
cp "$ROOT/LICENSE" "$STAGE/spark/LICENSE.txt"
cp "$ROOT/LICENSES/"* "$STAGE/spark/licenses/"
cp "$BUILD/_deps/sdl2-src/LICENSE.txt" "$STAGE/spark/licenses/SDL2-LICENSE.txt"
cp "$BUILD/_deps/sdl2_ttf-src/LICENSE.txt" "$STAGE/spark/licenses/SDL2_ttf-LICENSE.txt"
cp "$BUILD/_deps/sdl2_ttf-src/external/freetype/docs/FTL.TXT" "$STAGE/spark/licenses/FreeType-FTL.txt"
cat > "$STAGE/spark/README.txt" <<TXT
Spark $VERSION for MiSTer - https://github.com/ilfordhp50/spark-mister

Try it:      F12 > Scripts > spark
At boot:     F12 > Scripts > spark_autostart (run again to turn off)
Skip once:   press B while the Spark logo shows
Safe mode:   put a file named safe_mode in this folder
Log:         spark.log in this folder (spark.log.old = the run before)
TXT
chmod +x "$STAGE/spark/spark" "$STAGE/spark/spark_boot.sh" "$STAGE/Scripts/"*.sh

ZIP="$OUT/spark-$VERSION-mister.zip"
rm -f "$ZIP"
(cd "$STAGE" && zip -qr "$(cd .. && pwd)/$(basename "$ZIP")" spark Scripts)
echo "$ZIP"
