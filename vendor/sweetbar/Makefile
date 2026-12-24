VERSION = 0.1.0
PREFIX = /usr/local
CC = cc
CFLAGS = -O2 -std=c11 -Wall -Wextra -Wpedantic
PKGS = wayland-client wayland-cursor fontconfig freetype2
PROTOCOLS = $(shell pkg-config --variable=pkgdatadir wayland-protocols)
WORKSPACE_XML = $(PROTOCOLS)/staging/ext-workspace/ext-workspace-v1.xml
SRC = src/main.c src/workspaces.c src/draw.c src/status.c
PROTO = build/swc.c build/workspace.c build/layer.c build/xdg.c
HEADERS = config.h build/layer.h src/bar.h build/swc.h build/workspace.h
INCS = -DVERSION='"$(VERSION)"' -I. -Ibuild -Isrc $(shell pkg-config --cflags $(PKGS))
LIBS = $(shell pkg-config --libs $(PKGS))

.PHONY: all clean install uninstall check

all: build/sweetbar

config.h:
	cp config.def.h $@

build:
	mkdir -p $@

build/layer.c: protocol/wlr-layer-shell-unstable-v1.xml | build
	wayland-scanner private-code $< $@

build/layer.h: protocol/wlr-layer-shell-unstable-v1.xml | build
	wayland-scanner client-header $< $@

build/xdg.c: $(PROTOCOLS)/stable/xdg-shell/xdg-shell.xml | build
	wayland-scanner private-code $< $@

build/swc.c: protocol/swc.xml | build
	wayland-scanner private-code $< $@

build/swc.h: protocol/swc.xml | build
	wayland-scanner client-header $< $@

build/workspace.c: $(WORKSPACE_XML) | build
	wayland-scanner private-code $< $@

build/workspace.h: $(WORKSPACE_XML) | build
	wayland-scanner client-header $< $@

build/sweetbar: $(SRC) $(PROTO) $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INCS) -o $@ $(SRC) $(PROTO) $(LDFLAGS) $(LIBS)

check: build/sweetbar
	test "$$(./build/sweetbar -v)" = "sweetbar $(VERSION)"
	./build/sweetbar -h
	! ./build/sweetbar -H 0
	./build/sweetbar -s <&- 2>&1 | grep -F -- "-s requires an open standard input"
	! ./build/sweetbar -r desconhecido

install: build/sweetbar
	install -Dm755 $< "$(DESTDIR)$(PREFIX)/bin/sweetbar"
	install -Dm644 LICENSE "$(DESTDIR)$(PREFIX)/share/licenses/sweetbar/LICENSE"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/sweetbar"
	rm -f "$(DESTDIR)$(PREFIX)/share/licenses/sweetbar/LICENSE"

clean:
	rm -rf build
