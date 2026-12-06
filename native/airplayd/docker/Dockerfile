# Build image for airplayd: Ubuntu 18.04 amd64, gcc 7.5 and glibc 2.27, the head unit's (as
# idrive-apps' cluster-render and waze-on-cluster build). OpenSSL and libplist are built here as
# static libraries, from the sources deps/fetch.sh downloaded (checked by sha256).
FROM ubuntu:18.04
RUN for i in 1 2 3 4 5; do \
      apt-get update -q \
      && DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends \
           g++ make perl python3 pkg-config file bzip2 binutils \
      && break; \
      [ "$i" = 5 ] && exit 1; sleep 20; \
    done && rm -rf /var/lib/apt/lists/*
COPY openssl-3.0.15.tar.gz libplist-2.6.0.tar.bz2 /deps/
RUN cd /tmp && tar xzf /deps/openssl-3.0.15.tar.gz && cd openssl-3.0.15 \
 && ./Configure linux-x86_64 no-shared no-tests no-engine no-dso no-ui-console \
      --prefix=/opt/dep --libdir=lib -fPIC -O2 \
 && make -j"$(nproc)" >/dev/null && make install_sw >/dev/null && cd / && rm -rf /tmp/openssl-3.0.15
RUN cd /tmp && tar xjf /deps/libplist-2.6.0.tar.bz2 && cd libplist-2.6.0 \
 && ./configure --prefix=/opt/dep --enable-static --disable-shared --without-cython --without-tools CFLAGS="-O2 -fPIC" >/dev/null \
 && make -j"$(nproc)" >/dev/null && make install >/dev/null && cd / && rm -rf /tmp/libplist-2.6.0
WORKDIR /src
