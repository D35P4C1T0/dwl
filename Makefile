.POSIX:
.SUFFIXES:

include config.mk

# flags for compiling
DWLCPPFLAGS = -I. -DWLR_USE_UNSTABLE -D_POSIX_C_SOURCE=200809L \
	-DVERSION=\"$(VERSION)\" $(XWAYLAND) $(CPPFLAGS)
DWLDEVCFLAGS = -g -Wpedantic -Wall -Wextra -Wdeclaration-after-statement \
	-Wno-unused-parameter -Wshadow -Wunused-macros -Werror=strict-prototypes \
	-Werror=implicit -Werror=return-type -Werror=incompatible-pointer-types \
	-Wfloat-conversion

# CFLAGS / LDFLAGS
PKGS      = wayland-server xkbcommon libinput $(XLIBS)
DWLCFLAGS = `$(PKG_CONFIG) --cflags $(PKGS)` $(WLR_INCS) $(DWLCPPFLAGS) $(DWLDEVCFLAGS) $(CFLAGS)
LDLIBS    = `$(PKG_CONFIG) --libs $(PKGS)` $(WLR_LIBS) -lm $(LIBS)

CONFIG_SRC = src/config/devices.c src/config/device_match.c src/config/rules.c src/config/match.c src/config/chord.c src/config/bindings.c src/config/read.c src/config/parse.c src/config/load.c tomlc17.o
CONFIG_HEADERS = src/config/devices.h src/config/rules.h src/config/runtime.h src/config/bindings.h src/vendor/tomlc17/tomlc17.h

SRC = dwl.c $(DWL_MODULES)
DWL_MODULES = $(CONFIG_SRC) src/config/watch.c src/ipc/server.c src/ipc/parse.c src/ipc/json.c src/render/dim.c src/render/preview.c src/layouts/split.c src/layouts/resize.c src/layouts/direction.c src/tags.c src/ancestry.c src/layouts/master.c src/layouts/columns.c src/layouts/weights.c src/layouts/floating.c src/render/pacing.c
HEADERS = src/input_profiles.h src/input_pointers.h $(CONFIG_HEADERS) src/config/watch.h src/actions.h src/output_actions.h src/window_actions.h src/ipc/server.h src/ipc/json.h src/ipc/queries.h src/ipc/protocol.h src/render/dim.h src/render/preview.h src/layouts/split.h src/layouts/resize.h src/layouts/direction.h src/tags.h src/ancestry.h src/layouts/master.h src/layouts/columns.h src/layouts/weights.h src/layouts/floating.h src/render/pacing.h

all: dwl dwlctl

.PHONY: check check-ipc check-focus check-swallow check-windows check-outputs check-pointer check-input check-unit check-smoke-verify
tomlc17.o: src/vendor/tomlc17/tomlc17.c src/vendor/tomlc17/tomlc17.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c17 -Wall -Wextra -Wpedantic -c src/vendor/tomlc17/tomlc17.c -o $@

dwlctl: $(CONFIG_SRC) $(CONFIG_HEADERS) src/ipc/dwlctl.c src/actions.h src/ipc/protocol.h src/layouts/direction.h
	$(CC) $(CPPFLAGS) $(DWLDEVCFLAGS) $(CFLAGS) src/ipc/dwlctl.c $(CONFIG_SRC) $(LDFLAGS) -o $@
check-ipc: dwl dwlctl
	python3 tests/ipc/test_ctl.py ./dwlctl
	python3 tests/ipc/check.py ./dwl ./dwlctl
	python3 tests/ipc/watch.py ./dwl ./dwlctl
	python3 tests/config/reload.py ./dwl ./dwlctl
	python3 tests/config/rules.py ./dwl ./dwlctl
	python3 tests/config/style.py ./dwl ./dwlctl
	python3 tests/config/devices.py ./dwl ./dwlctl
check-unit: tomlc17.o
	@set -e; dir=$$(mktemp -d); trap 'rm -rf "$$dir"' EXIT; \
	$(CC) -Isrc/config $(DWLDEVCFLAGS) $(CFLAGS) tests/config/test_watch.c src/config/watch.c $(LDFLAGS) -o "$$dir/config-watch"; \
	"$$dir/config-watch"; \
	$(CC) -Isrc $(DWLDEVCFLAGS) $(CFLAGS) tests/input/test_profiles.c $(LDFLAGS) -o "$$dir/pointers"; \
	"$$dir/pointers"; \
	for test in read parse chord match devices device_match; do \
		$(CC) -Isrc/config $(DWLDEVCFLAGS) $(CFLAGS) tests/config/test_$$test.c $(CONFIG_SRC) $(LDFLAGS) -o "$$dir/config-$$test"; \
		"$$dir/config-$$test"; \
	done; \
	for test in parse json; do \
		$(CC) -Isrc/ipc $(DWLDEVCFLAGS) $(CFLAGS) tests/ipc/test_$$test.c src/ipc/$$test.c $(LDFLAGS) -o "$$dir/$$test"; \
		"$$dir/$$test"; \
	done; \
	$(CC) -I. $(DWLDEVCFLAGS) $(CFLAGS) tests/layouts/master.c src/layouts/master.c $(LDFLAGS) -lm -o "$$dir/master"; \
	"$$dir/master"; \
	$(CC) -Isrc/layouts $(DWLDEVCFLAGS) $(CFLAGS) tests/split/test_split.c src/layouts/split.c $(LDFLAGS) -lm -o "$$dir/split"; \
	"$$dir/split"; \
	$(CC) -Isrc/layouts $(DWLDEVCFLAGS) $(CFLAGS) tests/resize/test_resize.c src/layouts/resize.c src/layouts/split.c src/layouts/weights.c $(LDFLAGS) -lm -o "$$dir/resize"; \
	"$$dir/resize"; \
	$(CC) -Isrc/render $(DWLCFLAGS) tests/preview/test_preview.c src/render/preview.c src/render/dim.c $(LDFLAGS) $(LDLIBS) -o "$$dir/preview"; \
	"$$dir/preview"; \
	$(CC) -Isrc/layouts $(DWLDEVCFLAGS) $(CFLAGS) tests/columns/test_columns.c src/layouts/columns.c src/layouts/master.c $(LDFLAGS) -lm -o "$$dir/columns"; \
	"$$dir/columns"; \
	$(CC) -Isrc/layouts $(DWLDEVCFLAGS) $(CFLAGS) tests/weights/test_weights.c src/layouts/weights.c $(LDFLAGS) -lm -o "$$dir/weights"; \
	"$$dir/weights"; \
	$(CC) -Isrc/layouts $(DWLDEVCFLAGS) $(CFLAGS) tests/floating/test_floating.c src/layouts/floating.c $(LDFLAGS) -lm -o "$$dir/floating"; \
	"$$dir/floating"; \
	$(CC) -Isrc/layouts $(DWLDEVCFLAGS) $(CFLAGS) tests/direction/test_direction.c src/layouts/direction.c $(LDFLAGS) -o "$$dir/direction"; \
	"$$dir/direction"; \
	$(CC) -Isrc $(DWLDEVCFLAGS) $(CFLAGS) tests/tags/test_tags.c src/tags.c $(LDFLAGS) -o "$$dir/tags"; \
	"$$dir/tags"; \
	$(CC) -Isrc $(DWLDEVCFLAGS) $(CFLAGS) tests/ancestry/test_ancestry.c src/ancestry.c $(LDFLAGS) -o "$$dir/ancestry"; \
	"$$dir/ancestry"; \
	$(CC) -Isrc/render $(DWLDEVCFLAGS) $(CFLAGS) tests/pacing/test_pacing.c src/render/pacing.c $(LDFLAGS) -o "$$dir/pacing"; \
	"$$dir/pacing"; \
	$(CC) -Isrc/render $(DWLCFLAGS) tests/dim/test_dim.c src/render/dim.c $(LDFLAGS) $(LDLIBS) -o "$$dir/dim"; \
	"$$dir/dim"
check-swallow: dwl
	@set -e; dir=$$(mktemp -d); trap 'rm -rf "$$dir"' EXIT; \
	python3 tests/windows/swallow.py --disabled ./dwl; \
	$(CC) $(SRC) $(DWLCFLAGS) -DSWALLOW_TERMINALS=1 $(LDFLAGS) $(LDLIBS) -o "$$dir/dwl"; \
	python3 tests/windows/swallow.py "$$dir/dwl"
check-windows: dwl
	./tests/windows/actions.sh ./dwl
check-outputs:
	./tests/outputs/m1-exit.sh
check-focus: dwl
	python3 tests/focus/check.py ./dwl
check-pointer: dwl
	python3 tests/pointer/check.py ./dwl
check-input: dwl
	@set -e; dir=$$(mktemp -d); trap 'rm -rf "$$dir"' EXIT; \
	$(CC) tests/input/keyboards.c $(DWL_MODULES) $(DWLCFLAGS) $(LDFLAGS) $(LDLIBS) -o "$$dir/keyboards"; \
	"$$dir/keyboards"
	./tests/input/vkb.sh --profiles ./dwl
check-smoke-verify: dwl
	./tests/smoke/verify.sh ./dwl
check: dwl check-unit
	./tests/launcher/check.sh
	./tests/smoke/headless.sh $(SMOKE_FLAGS) ./dwl

dwl: $(SRC) $(HEADERS) client.h config.h ime.h util.h config.mk cursor-shape-v1-protocol.h \
	ext-image-copy-capture-v1-protocol.h \
	pointer-constraints-unstable-v1-protocol.h wlr-layer-shell-unstable-v1-protocol.h \
	wlr-output-power-management-unstable-v1-protocol.h xdg-shell-protocol.h
	$(CC) $(SRC) $(DWLCFLAGS) $(LDFLAGS) $(LDLIBS) -o $@

# wayland-scanner is a tool which generates C headers and rigging for Wayland
# protocols, which are specified in XML. wlroots requires you to rig these up
# to your build system yourself and provide them in the include path.
WAYLAND_SCANNER   = `$(PKG_CONFIG) --variable=wayland_scanner wayland-scanner`
WAYLAND_PROTOCOLS = `$(PKG_CONFIG) --variable=pkgdatadir wayland-protocols`

cursor-shape-v1-protocol.h:
	$(WAYLAND_SCANNER) enum-header \
		$(WAYLAND_PROTOCOLS)/staging/cursor-shape/cursor-shape-v1.xml $@
ext-image-copy-capture-v1-protocol.h:
	$(WAYLAND_SCANNER) enum-header \
		$(WAYLAND_PROTOCOLS)/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml $@
pointer-constraints-unstable-v1-protocol.h:
	$(WAYLAND_SCANNER) enum-header \
		$(WAYLAND_PROTOCOLS)/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml $@
wlr-layer-shell-unstable-v1-protocol.h:
	$(WAYLAND_SCANNER) enum-header \
		protocols/wlr-layer-shell-unstable-v1.xml $@
wlr-output-power-management-unstable-v1-protocol.h:
	$(WAYLAND_SCANNER) server-header \
		protocols/wlr-output-power-management-unstable-v1.xml $@
xdg-shell-protocol.h:
	$(WAYLAND_SCANNER) server-header \
		$(WAYLAND_PROTOCOLS)/stable/xdg-shell/xdg-shell.xml $@

config.h:
	test -e $@ || cp config.def.h $@
clean:
	rm -f dwl dwlctl *.o *-protocol.h

dist: clean
	mkdir -p dwl-$(VERSION)
	cp -R LICENSE* Makefile CHANGELOG.md README.md client.h config.def.h \
		config.mk protocols src tests dwl.1 dwl.c ime.h util.h dwl.desktop \
		dwl-$(VERSION)
	tar -caf dwl-$(VERSION).tar.gz dwl-$(VERSION)
	rm -rf dwl-$(VERSION)

install: dwl dwlctl
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	rm -f $(DESTDIR)$(PREFIX)/bin/dwl $(DESTDIR)$(PREFIX)/bin/dwlctl
	cp -f dwl dwlctl $(DESTDIR)$(PREFIX)/bin
	chmod 755 $(DESTDIR)$(PREFIX)/bin/dwl $(DESTDIR)$(PREFIX)/bin/dwlctl
	mkdir -p $(DESTDIR)$(MANDIR)/man1
	cp -f dwl.1 $(DESTDIR)$(MANDIR)/man1
	chmod 644 $(DESTDIR)$(MANDIR)/man1/dwl.1
	mkdir -p $(DESTDIR)$(DATADIR)/wayland-sessions
	cp -f dwl.desktop $(DESTDIR)$(DATADIR)/wayland-sessions/dwl.desktop
	chmod 644 $(DESTDIR)$(DATADIR)/wayland-sessions/dwl.desktop
uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/dwl $(DESTDIR)$(PREFIX)/bin/dwlctl $(DESTDIR)$(MANDIR)/man1/dwl.1 \
		$(DESTDIR)$(DATADIR)/wayland-sessions/dwl.desktop
