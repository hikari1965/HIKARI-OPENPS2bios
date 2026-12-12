#!/bin/sh
# SPDX-License-Identifier: MIT
# Rebuild the ps2sdk IOP drivers bundled in the ROM from a pinned ps2sdk
# commit. Needs the ps2dev toolchain (PS2DEV set, iop/bin on PATH).
#
#   third_party/ps2sdk/build-drivers.sh [work-dir]
#
# The results replace third_party/ps2sdk/irx/*.irx; compare them with
# SHA256SUMS to confirm a reproducible build.
set -eu

PS2SDK_REPO=https://github.com/ps2dev/ps2sdk.git
PS2SDK_COMMIT=f59ffda

here=$(cd "$(dirname "$0")" && pwd)
work=${1:-"$here/.build"}

: "${PS2DEV:?set PS2DEV to the ps2dev toolchain directory}"
export PS2SDK="${PS2SDK:-$PS2DEV/ps2sdk}"
export PATH="$PS2DEV/bin:$PS2DEV/iop/bin:$PS2DEV/ee/bin:$PATH"

if [ ! -d "$work/.git" ]; then
    git clone --quiet "$PS2SDK_REPO" "$work"
fi
git -C "$work" fetch --quiet origin
git -C "$work" checkout --quiet "$PS2SDK_COMMIT"
export PS2SDKSRC="$work"

(cd "$work/tools" && make >/dev/null)

# ps2sdk directory -> output file
for pair in \
    sio/sio2man:sio2man \
    input/padman:padman \
    input/padman-1300:padman-1300 \
    memorycard/mcman:mcman \
    memorycard/mcman-1300:mcman-1300 \
    memorycard/mcserv:mcserv \
    memorycard/mcserv-1300:mcserv-1300 \
    sio/mtapman-1400:mtapman-1400 \
    sound/libsd:libsd
do
    dir=${pair%%:*}
    name=${pair##*:}
    make -C "$work/iop/$dir" clean >/dev/null
    make -C "$work/iop/$dir" >/dev/null
    cp "$work/iop/$dir/irx/$name.irx" "$here/irx/$name.irx"
    echo "built $name.irx"
done

cd "$here/irx" && sha256sum -c ../SHA256SUMS
