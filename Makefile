VERSION = 1.0.1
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

all: build/marebar

config.h:
	test -e $@ || cp config.def.h $@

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

build/marebar: $(SRC) $(PROTO) $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INCS) -o $@ $(SRC) $(PROTO) $(LDFLAGS) $(LIBS)

build/test-draw: test/draw.c src/draw.c $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INCS) -o $@ test/draw.c src/draw.c $(LDFLAGS) $(LIBS)

build/test-status: test/status.c src/status.c $(HEADERS) Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INCS) -o $@ test/status.c src/status.c $(LDFLAGS) $(LIBS)

check: build/marebar build/test-draw build/test-status
	./build/test-draw
	./build/test-status
	./build/marebar --check -C --padding 8 --workspace-padding 4 --spacing 10 --underline 2 \
	    --active-label '*' --inactive-label '.' --muted 999999 --selected ffffff --hover 333333 \
	    --alt-time '%F' --tick 60 --interval 30 --menu-command 'fuzzel --show-actions' \
	    --terminal-command foot --network-command '' --status-command 'notify-send ready'
	! ./build/marebar --check --spacing -1
	! ./build/marebar --check --hover fff
	! ./build/marebar --check --tick 0
	! ./build/marebar --check --interval 86401
	! ./build/marebar --check --alt-time ''
	! ./build/marebar --check -C -H 16 --underline 13
	test "$$(./build/marebar -v)" = "marebar $(VERSION)"
	./build/marebar -h
	! ./build/marebar --check -H 0
	./build/marebar -s <&- 2>&1 | grep -F -- "-s requires an open standard input"
	! ./build/marebar --check -r unknown

install: build/marebar
	mkdir -p "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/share/licenses/marebar"
	install -m755 $< "$(DESTDIR)$(PREFIX)/bin/marebar"
	install -m644 LICENSE "$(DESTDIR)$(PREFIX)/share/licenses/marebar/LICENSE"

uninstall:
	rm -f "$(DESTDIR)$(PREFIX)/bin/marebar"
	rm -f "$(DESTDIR)$(PREFIX)/share/licenses/marebar/LICENSE"

clean:
	rm -rf build
