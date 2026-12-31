VERSION = 0.4.0
PREFIX = /usr/local
CC = cc
CFLAGS = -O2 -std=c11 -Wall -Wextra -Wpedantic
BINDIR = $(DESTDIR)$(PREFIX)/bin
LICENSES = $(DESTDIR)$(PREFIX)/share/licenses/mare
SESSIONDIR = $(DESTDIR)$(PREFIX)/share/wayland-sessions

NEUSWC ?= fork
SWC_fork = be42f7a91b26758b483c803f9a66cc9639b661a2
SWC_upstream = 0a80f1f8a1a0792c61eb74f42933ff09b95e7215
UPSTREAM_PATCH = patches/neuswc-upstream-clients.patch
ifeq ($(NEUSWC),fork)
SWC = $(SWC_fork)
SWC_PATCH = patches/neuswc-hotplug.patch
else ifeq ($(NEUSWC),upstream)
SWC = $(SWC_upstream)
SWC_PATCH = $(UPSTREAM_PATCH)
else
$(error NEUSWC must be fork or upstream)
endif
SWCDIR = build/$(NEUSWC)
CLIP_PATCH = patches/neuswc-clip.patch
WLD_PATCH = patches/neuwld-dmabuf.patch
WLD = 712fa71be579f3796b3cd500de87c736a8617dd7
VENDOR = vendor/neuswc-$(SWC_fork).tar.gz vendor/neuswc-$(SWC_upstream).tar.gz vendor/neuwld-$(WLD).tar.gz
ARCHIVES = $(addprefix build/,$(VENDOR))
DEPS = build/deps
PKGS = wayland-server xkbcommon libinput libudev libdrm gbm pixman-1 fontconfig freetype2
# Probe the extracted headers only when compiling Maré.
SWC_HEADER = $(SWCDIR)/neuswc/libswc/swc.h
SWC_API = $(shell grep -q swc_initialize_with_extensions $(SWC_HEADER) && echo -DHAVE_SWC_EXTENSIONS; \
                  grep -q constraints_changed $(SWC_HEADER) && echo -DHAVE_SWC_CONSTRAINTS)
SEAT_FLAGS = $(shell grep -q launch_close_device $(SWCDIR)/neuswc/libswc/launch.h || echo -DSWC_DIRECT_CLOSE -Wl,--wrap=close)
INCS = $(SWC_API) $(if $(filter fork,$(NEUSWC)),-DHAVE_SWC_HOTPLUG) -DVERSION='"$(VERSION)"' -I. -Ibuild -I$(SWCDIR)/neuswc -I$(DEPS)/prefix/include
LIBS = $(DEPS)/prefix/lib/libwld.a $(shell pkg-config --libs $(PKGS)) -lm
DRM = $(SWCDIR)/build-drm/libswc/libswc.a
FB = $(SWCDIR)/build-fb/libswc/libswc.a
WORKSPACE_XML = $(shell pkg-config --variable=pkgdatadir wayland-protocols)/staging/ext-workspace/ext-workspace-v1.xml

SRC = src/main.c src/compat.c src/layout.c src/clients.c src/workspaces.c src/dmabuf.c
HEADERS = src/mare.h src/compat.h config/input.h config/layout.h
SOURCES = $(SRC) build/ext-workspace.c
COMMON = $(SOURCES) $(HEADERS) Makefile build/ext-workspace-server.h build/dmabuf-server.h
BAR_DIST = vendor/marebar/.gitignore vendor/marebar/Makefile vendor/marebar/LICENSE \
           vendor/marebar/config.def.h vendor/marebar/src vendor/marebar/protocol
DIST = .gitattributes .gitignore Makefile README.md LICENSE mare.desktop patches/neuswc-hotplug.patch $(CLIP_PATCH) $(UPSTREAM_PATCH) $(WLD_PATCH) $(SRC) src/seat.c $(HEADERS) \
       assets/icon.png assets/icon.svg assets/scrolling.gif tests/headless.c tests/bar.c tests/drm.c tests/layer.c tests/panel.c \
       tests/popup.c tests/seat.c tests/dmabuf.c tests/features.sh tests/upstream.supp \
       rice/ondas $(BAR_DIST)

# Keep instrumented binaries separate, even when both builds share the libraries.
ifeq ($(SANITIZE),1)
suffix = -san
override CFLAGS += -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all
ifeq ($(NEUSWC),upstream)
check-ui: export LSAN_OPTIONS = suppressions=tests/upstream.supp
endif
endif
MARE = build/mare$(suffix)
HEADLESS = build/headless$(suffix)
TEST_SEAT = $(SWCDIR)/test-seat$(suffix)
TEST_DMABUF = $(SWCDIR)/test-dmabuf$(suffix)

.PHONY: $(MARE) $(HEADLESS) bench check-ui check-both check-sanitize all mare check dist clean install uninstall
all: $(MARE)
mare: all

build:
	mkdir -p $@

build/ext-workspace.c: $(WORKSPACE_XML) | build
	wayland-scanner private-code $< $@

build/ext-workspace-server.h: $(WORKSPACE_XML) | build
	wayland-scanner server-header $< $@

DMABUF_XML = $(shell pkg-config --variable=pkgdatadir wayland-protocols)/unstable/linux-dmabuf/linux-dmabuf-unstable-v1.xml
build/dmabuf-server.h: $(DMABUF_XML) | build
	wayland-scanner server-header $< $@

build/test-dmabuf-client.h: $(DMABUF_XML) | build
	wayland-scanner client-header $< $@

# Prefer packaged sources, then a sibling checkout, then the pinned remote.
build/vendor/neuswc-$(SWC_fork).tar.gz: URL = https://github.com/Levi1Queda/neuswc.git
build/vendor/neuswc-$(SWC_upstream).tar.gz: URL = https://git.sr.ht/~shrub900/neuswc
build/vendor/neuwld-$(WLD).tar.gz: URL = https://git.sr.ht/~shrub900/neuwld
build/vendor/%.tar.gz: | build
	@mkdir -p build/vendor
	@set -e; name=$(firstword $(subst -, ,$*)); rev=$(lastword $(subst -, ,$*)); \
	if test -f vendor/$*.tar.gz; then \
		cp vendor/$*.tar.gz $@.tmp; \
	else \
		repo=../$$name; \
		if ! git -C "$$repo" cat-file -e "$$rev^{commit}" 2>/dev/null; then \
			repo=build/git/$*; \
			git init -q "$$repo"; \
			git -C "$$repo" fetch --depth=1 "$(URL)" "$$rev"; \
		fi; \
		git -C "$$repo" archive --format=tar.gz --prefix="$$name/" "$$rev" > $@.tmp; \
	fi; mv $@.tmp $@

$(DEPS)/wld-$(WLD): build/vendor/neuwld-$(WLD).tar.gz $(WLD_PATCH)
	mkdir -p $(DEPS)
	rm -rf $(DEPS)/wld-* $(DEPS)/build-wld $(DEPS)/neuwld $(DEPS)/prefix
	tar -xzf $< -C $(DEPS)
	GIT_CEILING_DIRECTORIES="$(abspath $(DEPS))" git -C $(DEPS)/neuwld apply $(abspath $(WLD_PATCH))
	env -u CFLAGS meson setup $(DEPS)/build-wld $(DEPS)/neuwld --prefix="$(abspath $(DEPS)/prefix)" \
		--libdir=lib --buildtype=release -Ddrivers=[] -Dwayland=disabled -Ddoxygen=disabled
	meson install -C $(DEPS)/build-wld
	touch $@

$(SWCDIR)/swc-$(SWC): build/vendor/neuswc-$(SWC).tar.gz $(DEPS)/wld-$(WLD) $(SWC_PATCH) $(CLIP_PATCH)
	mkdir -p $(SWCDIR)
	rm -rf $(SWCDIR)/swc-* $(SWCDIR)/neuswc $(SWCDIR)/build-fb $(SWCDIR)/build-drm
	tar -xzf $< -C $(SWCDIR)
	GIT_CEILING_DIRECTORIES="$(abspath $(SWCDIR))" git -C $(SWCDIR)/neuswc apply $(abspath $(SWC_PATCH) $(CLIP_PATCH))
	touch $@

$(DRM) $(FB): $(SWCDIR)/build-%/libswc/libswc.a: $(SWCDIR)/swc-$(SWC)
	env -u CFLAGS PKG_CONFIG_PATH="$(abspath $(DEPS)/prefix/lib/pkgconfig):$$PKG_CONFIG_PATH" \
		meson setup $(SWCDIR)/build-$* $(SWCDIR)/neuswc --buildtype=release -Dvideo=$* \
		-Dudev=enabled -Dextra=false -Ddefault_library=static -Dxwayland=disabled
	ninja -C $(SWCDIR)/build-$* libswc/libswc.a

# Keep the public paths stable when switching between cached builds.
$(MARE) $(HEADLESS): build/%: $(SWCDIR)/%
	ln -sfn $(NEUSWC)/$* $@

$(SWCDIR)/mare$(suffix): $(COMMON) src/seat.c $(DRM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INCS) $(SEAT_FLAGS) -DENABLE_DRM $(shell pkg-config --cflags $(PKGS) libseat) \
		-o $@ $(SOURCES) src/seat.c $(DRM) $(LDFLAGS) $(LIBS) $(shell pkg-config --libs libseat)

WRAPS = udev_new udev_unref libinput_udev_create_context libinput_udev_assign_seat fb_create_screens
$(SWCDIR)/headless$(suffix): $(COMMON) tests/headless.c $(FB)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INCS) $(shell pkg-config --cflags $(PKGS)) -o $@ $(SOURCES) tests/headless.c $(FB) $(LDFLAGS) $(LIBS) $(WRAPS:%=-Wl,--wrap=%)

build/ext-workspace-client.h: $(WORKSPACE_XML) | build
	wayland-scanner client-header $< $@

build/test-bar$(suffix): tests/bar.c build/ext-workspace.c build/ext-workspace-client.h Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -Ibuild -o $@ tests/bar.c build/ext-workspace.c $(LDFLAGS) $(shell pkg-config --cflags --libs wayland-client)

XDG_XML = $(shell pkg-config --variable=pkgdatadir wayland-protocols)/stable/xdg-shell/xdg-shell.xml
TEST_POPUP = build/test-popup$(suffix)
build/test-xdg-client.h: $(XDG_XML) Makefile | build
	wayland-scanner client-header $< $@

build/test-xdg-code.c: $(XDG_XML) Makefile | build
	wayland-scanner private-code $< $@

$(TEST_POPUP): tests/popup.c build/test-xdg-client.h build/test-xdg-code.c Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -Ibuild -o $@ tests/popup.c build/test-xdg-code.c $(LDFLAGS) $(shell pkg-config --cflags --libs wayland-client)

TEST_LAYER = $(SWCDIR)/test-layer$(suffix)
LAYER_XML = $(SWCDIR)/neuswc/protocol/wlr-layer-shell-unstable-v1.xml
$(SWCDIR)/test-layer-client.h: $(SWCDIR)/swc-$(SWC)
	wayland-scanner client-header $(LAYER_XML) $@

$(SWCDIR)/test-layer-code.c: $(SWCDIR)/swc-$(SWC)
	wayland-scanner private-code $(LAYER_XML) $@

$(TEST_LAYER): tests/layer.c $(SWCDIR)/test-layer-client.h $(SWCDIR)/test-layer-code.c build/test-xdg-code.c Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -I$(SWCDIR) -o $@ tests/layer.c $(SWCDIR)/test-layer-code.c build/test-xdg-code.c $(LDFLAGS) $(shell pkg-config --cflags --libs wayland-client)

ifeq ($(NEUSWC),fork)
TEST_PANEL = build/test-panel$(suffix)
SWC_XML = $(SWCDIR)/neuswc/protocol/swc.xml
build/test-panel-client.h: $(SWCDIR)/swc-$(SWC)
	wayland-scanner client-header $(SWC_XML) $@

build/test-panel-code.c: $(SWCDIR)/swc-$(SWC)
	wayland-scanner private-code $(SWC_XML) $@

$(TEST_PANEL): tests/panel.c build/test-panel-client.h build/test-panel-code.c Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG -Ibuild -o $@ tests/panel.c build/test-panel-code.c $(LDFLAGS) $(shell pkg-config --cflags --libs wayland-client)

check-ui: export TEST_PANEL := $(TEST_PANEL)
endif

$(TEST_DMABUF): tests/dmabuf.c src/dmabuf.c src/mare.h build/dmabuf-server.h build/test-dmabuf-client.h Makefile $(FB)
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG $(INCS) $(shell pkg-config --cflags $(PKGS) wayland-client) \
		-o $@ tests/dmabuf.c src/dmabuf.c $(FB) $(LDFLAGS) $(LIBS) $(shell pkg-config --libs wayland-client)

check-ui bench: export HEADLESS := $(HEADLESS)
check-ui: export TEST_BAR := build/test-bar$(suffix)
check-ui: export TEST_POPUP := $(TEST_POPUP)
check-ui: export TEST_LAYER := $(TEST_LAYER)
check-ui: $(HEADLESS) build/test-bar$(suffix) $(TEST_LAYER) $(TEST_PANEL) $(TEST_POPUP) $(TEST_DMABUF)
	$(TEST_DMABUF)
	bash tests/features.sh
	bash tests/features.sh strip
	bash tests/features.sh dual
	bash tests/features.sh clip
	bash tests/features.sh popup
	bash tests/features.sh clients
	bash tests/features.sh resume
	bash tests/features.sh session
	bash tests/features.sh hotplug
ifeq ($(NEUSWC),fork)
	bash tests/features.sh focus-hotplug
	bash tests/features.sh batch-hotplug
	bash tests/features.sh cold-bar
endif

check-both:
	$(MAKE) NEUSWC=upstream check check-ui
	$(MAKE) NEUSWC=fork check check-ui

check-sanitize:
	$(MAKE) SANITIZE=1 check-both

bench: $(HEADLESS)
	bash tests/features.sh bench

$(TEST_SEAT): tests/seat.c src/seat.c src/mare.h Makefile $(SWCDIR)/swc-$(SWC)
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG $(INCS) $(SEAT_FLAGS) -DENABLE_DRM \
		-o $@ tests/seat.c src/seat.c $(LDFLAGS) $(shell pkg-config --cflags --libs wayland-server libseat)

ifeq ($(NEUSWC),fork)
TEST_DRM = $(SWCDIR)/test-drm$(suffix)
$(TEST_DRM): tests/drm.c Makefile $(DRM)
	$(CC) $(CPPFLAGS) $(CFLAGS) -UNDEBUG $(INCS) -DENABLE_DRM $(shell pkg-config --cflags $(PKGS)) \
		-o $@ tests/drm.c $(DRM) $(LDFLAGS) $(LIBS) -Wl,--wrap=pointer_set_region -Wl,--wrap=wld_export
endif

check: all $(TEST_SEAT) $(TEST_DRM)
	$(TEST_DRM)
	$(TEST_SEAT)
	test "$$($(MARE) -v)" = "mare $(VERSION)"

install: $(MARE)
	install -Dm755 $< "$(BINDIR)/mare"
	install -Dm644 mare.desktop "$(SESSIONDIR)/mare.desktop"
	install -Dm644 LICENSE "$(LICENSES)/LICENSE"
	install -Dm644 $(SWCDIR)/neuswc/LICENSE "$(LICENSES)/neuswc"
	install -Dm644 $(DEPS)/neuwld/COPYING "$(LICENSES)/neuwld"

uninstall:
	rm -f "$(BINDIR)/mare" "$(SESSIONDIR)/mare.desktop" \
		"$(LICENSES)/LICENSE" "$(LICENSES)/neuswc" "$(LICENSES)/neuwld"

dist: $(DIST) $(ARCHIVES)
	tar --transform='s,^,mare/,' --owner=0 --group=0 --numeric-owner \
		--mode='u+rwX,go+rX,go-w' -czf build/mare.tar.gz $(DIST) -C build $(VENDOR)

clean:
	rm -rf build
