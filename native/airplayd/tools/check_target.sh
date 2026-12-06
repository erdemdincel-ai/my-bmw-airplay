#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Checks the head-unit binary: the libraries it loads are the unit's own
# (libc and friends, MSDK, libva), its glibc symbols no newer than 2.27
# (Ubuntu 18.04, what waze-on-cluster ships to the same units), and it is
# x86-64 with the system loader.
set -e
bin=$1
fail() { echo "check_target: $*" >&2; exit 1; }
readelf -h "$bin" | grep -q 'X86-64' || fail "not x86-64"
readelf -l "$bin" | grep -q '/lib/ld-linux-x86-64.so.2' || fail "unexpected loader"
needed=$(readelf -d "$bin" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
for lib in $needed; do
    case $lib in
        ld-linux-x86-64.so.2|libc.so.6|libm.so.6|libdl.so.2|libpthread.so.0|libmfxhw64.so|libva.so.1|libva-drm.so.1) ;;
        *) fail "loads $lib, which the head unit may not have" ;;
    esac
done
newest=$(objdump -T "$bin" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -t. -k1,1n -k2,2n -k3,3n -u | tail -1)
minor=$(echo "$newest" | cut -d. -f2)
[ "$(echo "$newest" | cut -d. -f1)" = 2 ] && [ "$minor" -le 27 ] || fail "needs GLIBC_$newest"
if objdump -T "$bin" | grep -q 'GLIBCXX\|CXXABI'; then fail "loads libstdc++"; fi
# every MSDK and libva import exported by the unit's libraries (waze-on-cluster's lists)
syms=$(dirname "$0")/../third_party/woc/abi
for name in $(nm -D --undefined-only "$bin" | awk '{print $2}' | sed 's/@.*//' | grep -E '^(MFX|va)'); do
    cat "$syms"/libmfx.symbols "$syms"/libva.symbols "$syms"/libva-drm.symbols | grep -q "^$name " ||
        fail "imports $name, which the unit's libraries do not export"
done
# (cluster-render's check for pthread_cond_timedwait concerns the unit's own
# libstdc++; libstdc++ is linked in here, and UxPlay's one timed wait, in
# raop_ntp.c, pairs a default (CLOCK_REALTIME) condition with that clock.)
echo "check_target: ok ($(echo $needed | tr '\n' ' '); glibc up to $newest)"
