#!/bin/sh
# Butuh: zig (pip install ziglang) dan header + library SDL2 / SDL2_mixer versi aarch64.
set -e
cd "$(dirname "$0")"
SDLINC=${SDLINC:-"-I/usr/include/SDL2 -idirafter /usr/include/aarch64-linux-gnu"}
LIBDIR=${LIBDIR:-/usr/lib/aarch64-linux-gnu}
CC="python3 -m ziglang cc -target aarch64-linux-gnu.2.27 -O2 -s"
mkdir -p out/lib
$CC -std=gnu11 -rdynamic $SDLINC -o out/tfhost src/tfhost.c src/fakejni.c -Wl,--no-as-needed \
  "$LIBDIR/libSDL2-2.0.so.0" "$LIBDIR/libSDL2_mixer-2.0.so.0" -Wl,--allow-shlib-undefined -ldl -lpthread -lm
$CC -std=gnu11 -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -shared -fPIC -Wl,-soname,libc.so -o out/lib/libc.so src/tfbionic.c src/jmp.S -lpthread
$CC -std=gnu11 -shared -fPIC -Wl,-soname,liblog.so -o out/lib/liblog.so src/liblog.c
$CC -shared -fPIC -Wl,-soname,libandroid.so -o out/lib/libandroid.so src/tfandroid.c
for l in libm libdl libEGL libGLESv2 libstdc++ libz; do
  $CC -shared -fPIC -Wl,-soname,$l.so -o out/lib/$l.so src/empty.c
done
