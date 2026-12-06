# SPDX-License-Identifier: GPL-3.0-or-later
# airplayd, the AirPlay receiver tool of My Bmw AirPlay. See README.md.
#
#   make image      the build image (Ubuntu 18.04: gcc 7.5, glibc 2.27, the
#                   head unit's ABI; OpenSSL 3.0 and libplist 2.6 static)
#   make target     build/target/airplayd for the head unit, linked against
#                   stubs of its libmfxhw64, libva and libva-drm, then
#                   prebuilt/airplayd (what the Store installs: mgu-repo.json
#                   "tools") refreshed
#   make test       unit tests and the end-to-end test (a fake MSDK in place
#                   of the GPU), in the build image
# Everything compiles in Docker; deps/fetch.sh downloads the two libraries'
# sources first (checked by sha256).

IMAGE   ?= mybmw-airplayd-build
DOCKER  ?= docker
VERSION := $(shell cat VERSION)
JOBS    ?= $(shell nproc 2>/dev/null || echo 4)

.PHONY: image target test test-multi clean in-docker-target in-docker-test

image:
	sh deps/fetch.sh
	cd deps && $(DOCKER) build -t $(IMAGE) -f ../docker/Dockerfile .

RUN = $(DOCKER) run --rm -v $(CURDIR):/src -w /src $(IMAGE)

target:
	$(RUN) make -j$(JOBS) in-docker-target VERSION=$(VERSION)
	cp build/target/airplayd prebuilt/airplayd

test:
	$(RUN) sh -c 'make -j$(JOBS) in-docker-test VERSION=$(VERSION) && sh test/run_tests.sh'
# the receiver on two networks at once (a container with a second network)
test-multi:
	$(RUN) make -j$(JOBS) in-docker-test VERSION=$(VERSION)
	$(DOCKER) network create apd-net2 >/dev/null 2>&1 || true
	$(DOCKER) create --name apd-multi -v $(CURDIR):/src -w /src $(IMAGE) python3 -I test/e2e_multi.py build/test/airplayd >/dev/null
	$(DOCKER) network connect apd-net2 apd-multi
	$(DOCKER) start -a apd-multi; rc=$$?; $(DOCKER) container rm apd-multi >/dev/null; exit $$rc

clean:
	rm -rf build

# ---- inside the build image ------------------------------------------------
UX       = third_party/uxplay/lib
UX_SRC   = $(filter-out $(UX)/dns_sd/%,$(wildcard $(UX)/*.c $(UX)/mdnsd/*.c $(UX)/playfair/*.c $(UX)/fairplay_v2/*.c $(UX)/llhttp/*.c))
UX_FLAGS = -std=gnu99 -O2 -fPIC -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable \
           -Wno-format-truncation -Wno-deprecated-declarations \
           -DSTANDALONE -D__STDC_CONSTANT_MACROS -D__STDC_LIMIT_MACROS -DTARGET_POSIX -D_LINUX -D_REENTRANT \
           -D_LARGEFILE64_SOURCE -D_FILE_OFFSET_BITS=64 -DNOHOLD -DPLIST_210 -DPLIST_230 \
           -DOPENSSL_API_COMPAT=0x10101000L \
           -I$(UX) -I$(UX)/playfair -I$(UX)/fairplay_v2 -I$(UX)/llhttp -I/opt/dep/include

CR       = third_party/cluster-render
WOC      = third_party/woc
CPPFLAGS = -Isrc -I$(WOC)/src -I$(WOC)/abi/include -I$(CR)/kit -I$(CR)/include -I$(CR)/src -I$(UX) -I/opt/dep/include
CXXFLAGS = -std=c++14 -O2 -g0 -Wall -Wextra -msse4.2 -mtune=intel -pthread -DAPD_VERSION='"$(VERSION)"'
CR_SRC   = $(CR)/client/client.cpp $(CR)/client/protocol.cpp $(CR)/src/log.cpp $(CR)/kit/yuv_atlas.cpp
WOC_SRC  = $(WOC)/src/decoder_msdk.cpp $(WOC)/src/nal_reader.cpp
APD_SRC  = src/main.cpp src/receiver.cpp src/pipeline.cpp src/hud_feed.cpp src/video_out.cpp src/atlas_ops.cpp \
           src/netif.cpp src/status.cpp
DEP_LIBS = /opt/dep/lib/libplist-2.0.a /opt/dep/lib/libcrypto.a
LINK     = -static-libstdc++ -static-libgcc -Wl,--dynamic-linker=/lib/ld-linux-x86-64.so.2 -Wl,--as-needed \
           -pthread -ldl -lm

B = build
T = $(B)/target

$(B)/ux/%.o: %.c
	@mkdir -p $(@D)
	gcc $(UX_FLAGS) -c -o $@ $<

$(B)/obj/%.o: %.cpp
	@mkdir -p $(@D)
	g++ $(CPPFLAGS) $(CXXFLAGS) -MD -MP -c -o $@ $<

-include $(wildcard $(B)/obj/*/*.d $(B)/obj/*/*/*.d $(B)/obj/*/*/*/*.d)

UX_OBJ  = $(patsubst %.c,$(B)/ux/%.o,$(UX_SRC))
APP_OBJ = $(patsubst %.cpp,$(B)/obj/%.o,$(APD_SRC) $(CR_SRC) $(WOC_SRC)) $(B)/obj/src/selftest_clip.o

$(B)/obj/src/selftest_clip.o: src/selftest_clip.S test/data/selftest.h264
	@mkdir -p $(@D)
	gcc -c -o $@ $<

# Link-only stubs of the head unit's libraries (cluster-render's ramses_abi.py,
# from waze-on-cluster's symbol lists): the binary loads the real ones there.
$(T)/stub/libmfxhw64.so: $(WOC)/abi/libmfx.symbols
	@mkdir -p $(@D)
	sh tools/stub_source.sh $< > $(@D)/mfx_stub.c
	gcc -shared -Wl,-soname,libmfxhw64.so -o $@ $(@D)/mfx_stub.c
$(T)/stub/libva.so.1: $(WOC)/abi/libva.symbols
	@mkdir -p $(@D)
	sh tools/stub_source.sh $< > $(@D)/va_stub.c
	gcc -shared -Wl,-soname,libva.so.1 -o $@ $(@D)/va_stub.c
$(T)/stub/libva-drm.so.1: $(WOC)/abi/libva-drm.symbols
	@mkdir -p $(@D)
	sh tools/stub_source.sh $< > $(@D)/va_drm_stub.c
	gcc -shared -Wl,-soname,libva-drm.so.1 -o $@ $(@D)/va_drm_stub.c
STUBS = $(T)/stub/libmfxhw64.so $(T)/stub/libva.so.1 $(T)/stub/libva-drm.so.1

$(T)/airplayd: $(APP_OBJ) $(UX_OBJ) $(STUBS)
	g++ $(CXXFLAGS) -o $@ $(APP_OBJ) $(UX_OBJ) $(DEP_LIBS) $(STUBS) $(LINK)
	strip $@
	sh tools/check_target.sh $@

in-docker-target: $(T)/airplayd

# ---- tests (fake MSDK: third_party/woc's test stand-in, test/fake_msdk.*) --
TB = $(B)/test
$(TB)/airplayd: $(filter-out $(B)/obj/$(WOC)/src/decoder_msdk.o,$(APP_OBJ)) $(B)/obj/$(WOC)/src/decoder_msdk.o $(B)/obj/test/fake_msdk.o $(UX_OBJ)
	@mkdir -p $(@D)
	g++ $(CXXFLAGS) -o $@ $^ $(DEP_LIBS) -pthread -ldl -lm
$(TB)/unit_test: $(B)/obj/test/unit_test.o $(B)/obj/src/atlas_ops.o $(B)/obj/src/video_out.o $(B)/obj/src/status.o $(B)/obj/src/netif.o \
                 $(B)/obj/src/hud_feed.o $(B)/obj/src/pipeline.o $(B)/obj/$(WOC)/src/decoder_msdk.o \
                 $(B)/obj/$(WOC)/src/nal_reader.o $(B)/obj/test/fake_msdk.o $(B)/obj/$(CR)/client/client.o \
                 $(B)/obj/$(CR)/client/protocol.o $(B)/obj/$(CR)/src/log.o $(B)/obj/$(CR)/kit/yuv_atlas.o
	@mkdir -p $(@D)
	g++ $(CXXFLAGS) -o $@ $^ -pthread -ldl -lm
in-docker-test: $(TB)/airplayd $(TB)/unit_test
