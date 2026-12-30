#!/bin/sh
# Host test against a stand-in UI library. Usage: test/run.sh <tinkerglass checkout>
set -eu
sdk="${1:?path of a tinkerglass checkout}/device/sdk"; here=$(cd "$(dirname "$0")" && pwd); out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
cc=${CC:-cc}; f="-g -std=gnu11 -Wall -Wno-unused -fPIC -I$sdk"
mkdir "$out/nocol" "$out/nostr"
$cc $f -shared -Wl,-soname,libfake.so -o "$out/libfake.so" "$here/fake.c"
$cc $f -DNOCOL -shared -Wl,-soname,libfake.so -o "$out/nocol/libfake.so" "$here/fake.c"
$cc $f -DNOSTR -shared -Wl,-soname,libfake.so -o "$out/nostr/libfake.so" "$here/fake.c"
$cc $f -O2 -Wextra -Wno-unused-parameter -Werror -fvisibility=hidden -shared -o "$out/libmod.so" "$here/../osd_colors.c" -ldl
$cc $f -o "$out/t" "$here/main.c" -Wl,--no-as-needed "$out/libmod.so" "$out/libfake.so" -Wl,-rpath,"$out"
"$out/t"
echo "--- a UI without the string setter: static colours still work, dynamic alerts stay off"
LD_PRELOAD="$out/libmod.so $out/nostr/libfake.so" "$out/t"
echo "--- a UI without the colour setter: the mod must stay off"
OFF=1 LD_PRELOAD="$out/libmod.so $out/nocol/libfake.so" "$out/t"
