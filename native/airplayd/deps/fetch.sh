#!/bin/sh
# Downloads the static libraries' sources the build image compiles (docker/Dockerfile), checked by
# sha256. Run on the host (the build container may not reach the internet): sh deps/fetch.sh
set -eu
cd "$(dirname "$0")"
get() {  # url file sha256
    [ -f "$2" ] && echo "$3  $2" | sha256sum -c --status && return 0
    curl -sSLf -o "$2.part" "$1"
    echo "$3  $2.part" | sha256sum -c --status || { echo "sha256 mismatch: $2" >&2; rm -f "$2.part"; exit 1; }
    mv "$2.part" "$2"
}
get https://github.com/openssl/openssl/releases/download/openssl-3.0.15/openssl-3.0.15.tar.gz \
    openssl-3.0.15.tar.gz 23c666d0edf20f14249b3d8f0368acaee9ab585b09e1de82107c66e1f3ec9533
get https://github.com/libimobiledevice/libplist/releases/download/2.6.0/libplist-2.6.0.tar.bz2 \
    libplist-2.6.0.tar.bz2 67be9ee3169366589c92dc7c22809b90f51911dd9de22520c39c9a64fb047c9c
echo "deps ok"
