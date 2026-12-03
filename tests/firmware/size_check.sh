#!/usr/bin/env bash
# ADR-012 checks: flash layout and firmware size budget.
# Usage: bash tests/firmware/size_check.sh     (PASS/FAIL per check; exit 0 only if all pass)
set -uo pipefail
cd "$(dirname "$0")/../.."

FAILS=0
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; FAILS=$((FAILS+1)); fi; }
P=partitions.csv; D=sdkconfig.defaults
row() { grep -E "^$1," $P | tr -d ' '; }

check "layout file exists"                       '[ -f $P ]'
# Saved settings survive layout changes only if nvs never moves or shrinks.
check "nvs unchanged (0x9000, 0x6000)"           '[ "$(row nvs)" = "nvs,data,nvs,0x9000,0x6000" ]'
check "two app slots of 3.4 MB"                  '[ "$(row ota_0)" = "ota_0,app,ota_0,0x20000,0x370000" ] && [ "$(row ota_1)" = "ota_1,app,ota_1,0x390000,0x370000" ]'
check "layout fits 8 MB"                         '[ $((0x700000 + 0x100000)) -le $((8 * 1024 * 1024)) ] && grep -q "^storage, *data, *spiffs, *0x700000, *0x100000" $P'
check "build uses the layout"                    'grep -q "^board_build.partitions = partitions.csv" platformio.ini && grep -q "^CONFIG_PARTITION_TABLE_CUSTOM=y" $D'
check "size settings kept"                       'grep -q "^CONFIG_COMPILER_OPTIMIZATION_SIZE=y" $D && grep -q "^CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_CMN=y" $D'

BUILD="$(pio run -e esp32s3 2>&1)"; RC=$?
USED=$(printf "%s\n" "$BUILD" | grep -oE "used [0-9]+ bytes from [0-9]+" | tail -1)
echo "     firmware: $USED"
check "firmware builds"                          '[ "$RC" = 0 ]'
# Budget: half an app slot, so an update over Wi-Fi always has room. Raise deliberately (ADR-012), not silently.
check "firmware under 1.8 MB"                    '[ -n "$USED" ] && [ "$(echo $USED | awk "{print \$2}")" -lt 1887437 ]'

echo "$FAILS failure(s)"
[ "$FAILS" = 0 ]
