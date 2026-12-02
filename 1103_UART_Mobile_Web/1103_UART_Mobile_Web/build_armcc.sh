#!/bin/bash
# 用 Keil AC5 命令行工具编译整个工程（等价于 UV4 里 Build Target 的编译参数），
# 用于在没有图形界面的环境下做编译验证。
set -u
ROOT="$(cd "$(dirname "$0")" && pwd)"
PROJ="$ROOT/UartDhtLab"
OBJ="$PROJ/Objects"
BIN="/c/Keil_v5/ARM/ARMCC/bin"
CC="$BIN/armcc.exe"
AS="$BIN/armasm.exe"
LD="$BIN/armlink.exe"
FROMELF="$BIN/fromelf.exe"
SCAT="$(cygpath -w "$ROOT/UartWeb.sct" 2>/dev/null || echo "$ROOT/UartWeb.sct")"

mkdir -p "$OBJ"
FAIL=0
COMMON="--c99 -c --cpu Cortex-M4.fp -DUSE_HAL_DRIVER -DSTM32F407xx -D__MICROLIB \
-I $PROJ/Core/Inc \
-I $PROJ/Drivers/CMSIS/Device/ST/STM32F4xx/Include \
-I $PROJ/Drivers/CMSIS/Include \
-I $PROJ/Drivers/STM32F4xx_HAL_Driver/Inc \
-O1 --apcs=interwork --split_sections -g"

SRC_CORE="main app_uart protocol softclock dht11 seg7 lcd lcdfont stm32f4xx_it stm32f4xx_hal_msp"
SRC_HAL="stm32f4xx_hal stm32f4xx_hal_cortex stm32f4xx_hal_rcc stm32f4xx_hal_rcc_ex \
stm32f4xx_hal_gpio stm32f4xx_hal_uart stm32f4xx_hal_tim stm32f4xx_hal_tim_ex \
stm32f4xx_hal_dma stm32f4xx_hal_dma_ex stm32f4xx_hal_pwr stm32f4xx_hal_pwr_ex \
stm32f4xx_hal_flash stm32f4xx_hal_flash_ex"

for f in $SRC_CORE; do
  echo "CC  $f.c"
  $CC $COMMON -o "$OBJ/$f.o" "$PROJ/Core/Src/$f.c" || FAIL=1
done

for f in $SRC_HAL; do
  echo "CC  $f.c"
  $CC $COMMON -o "$OBJ/$f.o" "$PROJ/Drivers/STM32F4xx_HAL_Driver/Src/$f.c" || FAIL=1
done

echo "CC  system_stm32f4xx.c"
$CC $COMMON -o "$OBJ/system_stm32f4xx.o" \
  "$PROJ/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c" || FAIL=1

echo "AS  startup_stm32f407xx.s"
$AS --cpu Cortex-M4.fp --apcs=interwork --pd "__MICROLIB SETA 1" -g \
  -o "$OBJ/startup_stm32f407xx.o" \
  "$PROJ/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/arm/startup_stm32f407xx.s" || FAIL=1

if [ $FAIL -ne 0 ]; then
  echo "=== 编译失败 ==="
  exit 1
fi

echo "LD  UartDhtLab.axf"
$LD --cpu Cortex-M4.fp \
  --entry Reset_Handler --library_type=microlib \
  --scatter="$SCAT" \
  --diag_suppress=L6329 \
  -o "$ROOT/UartDhtLab.axf" "$OBJ"/*.o || FAIL=1

echo "BIN UartDhtLab.hex / .bin"
$FROMELF --i32combined -o "$ROOT/UartDhtLab.hex" "$ROOT/UartDhtLab.axf" || FAIL=1
$FROMELF --bin -o "$ROOT/UartDhtLab.bin" "$ROOT/UartDhtLab.axf" || FAIL=1

if [ $FAIL -ne 0 ]; then
  echo "=== 链接失败 ==="
  exit 1
fi
echo "=== 编译链接通过 ==="
$FROMELF --text -z "$ROOT/UartDhtLab.axf" | tail -20
