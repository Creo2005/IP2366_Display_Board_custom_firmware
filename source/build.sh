#!/bin/bash
# Build and test without PlatformIO: bash build.sh [test]   (compiler: arm-none-eabi-gcc with newlib in ~/arm-toolchain/usr or /usr, or set T)
set -e
cd "$(dirname "$0")"
OUT=${OUT:-/tmp/ip2366-build}; mkdir -p "$OUT"
if [ "$1" = test ]; then
  F="-std=gnu11 -g -O1 -Wall -fno-pie -no-pie -fsanitize=address,undefined -Itest/stub -Itest -Iinclude -Isrc/common -Isrc/app"
  C="src/common/ip2366_cfg.c src/common/app_settings.c src/common/sw6236.c src/common/thermistor.c"
  ( gcc $F test/test_restore.c test/sim.c $C -o "$OUT/restore" && "$OUT/restore" ) & a=$!
  ( gcc $F -DSIM -Dmain=app_main -c src/app/main.c -o "$OUT/main_sim.o" &&
    gcc $F -DSIM test/test_app.c test/sim.c test/sim_board.c "$OUT/main_sim.o" src/app/screens.c src/app/store.c src/app/journal.c src/app/ui.c src/app/link.c src/common/st7735.c $C -o "$OUT/app" &&
    mkdir -p "$OUT/shots" && SHOTS="$OUT/shots" NOROUT="$OUT/nor.bin" "$OUT/app" && BOOTWAKE=1 SHOTS="$OUT/shots" "$OUT/app" && NOR="$OUT/nor.bin" "$OUT/app" ) & b=$!
  r=0; wait $a || r=1; wait $b || r=1
  exit $r
  exit
fi
[ -n "$T" ] || { T=$HOME/arm-toolchain/usr; [ -d "$T" ] || T=/usr; }; P=$T/bin/arm-none-eabi-; L=$T/lib/arm-none-eabi/newlib
V=vendor/py32f0-template/Libraries
G=$(ls -d "$T"/lib/gcc/arm-none-eabi/*/thumb/v6-m/nofp | tail -1)
A="-mcpu=cortex-m0plus -mthumb"
F="$A -Os -std=gnu11 -Wall -DPY32F030x8 -DUSE_HAL_DRIVER -DFORBID_VECT_TAB_MIGRATION -DHSI_VALUE=24000000U -DAPPLICATION -DUSER_VECT_TAB_OFFSET=0x0000
 -ffunction-sections -fdata-sections -isystem $T/include/newlib/nano -isystem $T/include/newlib -Iinclude -Isrc/common -Isrc/app -I$V/CMSIS/Core/Include -I$V/CMSIS/Device/PY32F0xx/Include -I$V/PY32F0xx_HAL_Driver/Inc"
O=
for f in src/common/*.c src/app/*.c src/py32_vendor/*.c src/py32_vendor/*.s; do
  case $f in *rcc_ex.c) continue;; esac
  o=$OUT/$(basename "$f").o; "${P}gcc" $F -x "$([[ $f = *.s ]] && echo assembler-with-cpp || echo c)" -c "$f" -o "$o" & O="$O $o"
  while [ "$(jobs -rp | wc -l)" -ge 4 ]; do wait -n; done
done
while [ -n "$(jobs -p)" ]; do wait -n; done
"${P}gcc" $A -nostartfiles -Wl,--gc-sections -Wl,--no-warn-rwx-segments -Wl,-Map="$OUT/firmware.map" -T linker/app_direct.ld -L"$L/thumb/v6-m/nofp" $G/crti.o $O $G/crtn.o -nodefaultlibs -Wl,--start-group -lc_nano -lgcc -Wl,--end-group -o "$OUT/firmware.elf"
"${P}objcopy" -O ihex "$OUT/firmware.elf" "$OUT/firmware.hex"; "${P}objcopy" -O binary "$OUT/firmware.elf" "$OUT/firmware.bin"
"${P}size" "$OUT/firmware.elf"