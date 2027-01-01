#!/bin/bash
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
SDK="$HOME/coding/IntelBluetoothFirmware/MacKernelSDK"
LILU="$HOME/coding/IntelBluetoothFirmware/Lilu.kext/Contents/Resources"
OUT="$DIR/build/AX210BTFix.kext"
rm -rf "$DIR/build"
mkdir -p "$OUT/Contents/MacOS"

CFLAGS=(
  -arch x86_64
  -mmacosx-version-min=11.0
  -mkernel
  -fno-builtin
  -fno-common
  -fno-exceptions
  -fno-rtti
  -fno-stack-protector
  -fapple-kext
  -Os
  -Wall -Wextra
  -DKERNEL -DKERNEL_PRIVATE -DDRIVER_PRIVATE -DAPPLE -DNeXT
  -DPRODUCT_NAME=AX210BTFix
  -DMODULE_VERSION=1.1.0
  -DLILU_KEXTPATCH_SUPPORT=1
  -isysroot "$SDK"
  -I"$SDK/Headers"
  -I"$LILU"
)

cat << 'KMOD' > "$DIR/build/kmod_info.c"
#include <mach/mach_types.h>
extern kern_return_t _start(kmod_info_t *ki, void *data);
extern kern_return_t _stop(kmod_info_t *ki, void *data);
extern kern_return_t AX210BTFix_kern_start(kmod_info_t *ki, void *data);
extern kern_return_t AX210BTFix_kern_stop(kmod_info_t *ki, void *data);
__attribute__((visibility("default")))
kmod_start_func_t *_realmain = AX210BTFix_kern_start;
__attribute__((visibility("default")))
kmod_stop_func_t *_antimain = AX210BTFix_kern_stop;
__attribute__((visibility("default")))
int _kext_apple_cc = __APPLE_CC__;
__attribute__((visibility("default")))
kmod_info_t kmod_info = {
    0, KMOD_INFO_VERSION, 0xffffffffU,
    "local.AX210BTFix", "1.1.0",
    -1, 0, 0, 0, 0,
    _start, _stop
};
KMOD

xcrun clang++ "${CFLAGS[@]}" -std=c++17 -c "$DIR/AX210BTFix.cpp" -o "$DIR/build/AX210BTFix.o"
xcrun clang++ "${CFLAGS[@]}" -std=c++17 -c "$LILU/Library/plugin_start.cpp" -o "$DIR/build/plugin_start.o"
xcrun clang -arch x86_64 -mmacosx-version-min=11.0 -mkernel -fno-builtin -fno-common -fno-stack-protector -Os \
  -DKERNEL -isysroot "$SDK" -I"$SDK/Headers" -c "$DIR/build/kmod_info.c" -o "$DIR/build/kmod_info.o"

xcrun clang++ -arch x86_64 -mmacosx-version-min=11.0 -mkernel -nostdlib -Xlinker -kext \
  -L"$SDK/Library/x86_64" \
  "$DIR/build/AX210BTFix.o" "$DIR/build/plugin_start.o" "$DIR/build/kmod_info.o" \
  -lkmodc++ -lkmod -lcc_kext \
  -Wl,-undefined,dynamic_lookup \
  -o "$OUT/Contents/MacOS/AX210BTFix"

cp "$DIR/Info.plist" "$OUT/Contents/Info.plist"
plutil -lint "$OUT/Contents/Info.plist"
echo "Built: $OUT"
shasum -a 256 "$OUT/Contents/MacOS/AX210BTFix"
