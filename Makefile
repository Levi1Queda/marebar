PREFIX = /usr/local
CC = cc
CFLAGS = -O2 -std=c11 -Wall -Wextra -Wpedantic
PKGS = wayland-client wayland-cursor fontconfig freetype2
PROTOCOLS = $(shell pkg-config --variable=pkgdatadir wayland-protocols)
WORKSPACE_XML = $(PROTOCOLS)/staging/ext-workspace/ext-workspace-v1.xml
SRC = src/main.c src/workspaces.c src/draw.c src/status.c
PROTO = build/swc.c build/workspace.c build/layer.c build/xdg.c
HEADERS = config.h build/layer.h src/bar.h build/swc.h build/workspace.h
INCS = -I. -Ibuild -Isrc $(shell pkg-config --cflags $(PKGS))
LIBS = $(shell pkg-config --libs $(PKGS))
SWEETWL = ../sweetwl

.PHONY: all clean install uninstall check check-sweetwl check-sway check-asan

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

# Exercise the shipped layout even if the local config.h has been edited.
build/defaults/config.h: config.def.h
	mkdir -p build/defaults
	cp $< $@

build/test: build/defaults/config.h tests/test.c src/draw.c src/status.c $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) -Ibuild/defaults $(INCS) -o $@ tests/test.c src/draw.c src/status.c $(LDFLAGS) $(LIBS)

check: build/sweetbar build/test
	./build/test
	./build/sweetbar -h
	! ./build/sweetbar -H 0
	./build/sweetbar -s <&- 2>&1 | grep -F -- "-s requires an open standard input"
	! ./build/sweetbar -r desconhecido
	+MAKE="$(MAKE)" sh tests/install.sh

check-sweetwl: check
	$(MAKE) -C "$(SWEETWL)" build/headless
	bash tests/sweetwl.sh "$(SWEETWL)"

check-sway: build/sweetbar
	bash tests/sway.sh

SAN_DIR ?= $(HOME)/.cache/sweetbar/sanitizers
SAN_FLAGS = -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all
SAN_LIBS = $(if $(wildcard $(SAN_DIR)/libasan.so),-L$(SAN_DIR) -Xlinker -rpath -Xlinker $(SAN_DIR))

check-asan: build/defaults/config.h $(SRC) $(PROTO) $(HEADERS)
	mkdir -p build/asan
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SAN_FLAGS) -Ibuild/defaults $(INCS) -o build/asan/test tests/test.c src/draw.c src/status.c $(LDFLAGS) $(SAN_LIBS) $(LIBS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SAN_FLAGS) $(INCS) -o build/asan/sweetbar $(SRC) $(PROTO) $(LDFLAGS) $(SAN_LIBS) $(LIBS)
	./build/asan/test
	./build/asan/sweetbar -h

install: build/sweetbar
	install -Dm755 $< "$(DESTDIR)$(PREFIX)/bin/sweetbar"
	install -Dm644 LICENSE "$(DESTDIR)$(PREFIX)/share/licenses/sweetbar/LICENSE"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/sweetbar"
	rm -f "$(DESTDIR)$(PREFIX)/share/licenses/sweetbar/LICENSE"

clean:
	rm -rf build
