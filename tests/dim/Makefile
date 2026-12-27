.POSIX:

CC = cc
PKG_CONFIG = pkg-config
WLR_LIBDIR = $(HOME)/.local/opt/wlroots-0.21/lib
WLR_PKG_CONFIG = PKG_CONFIG_PATH="$(WLR_LIBDIR)/pkgconfig:$$PKG_CONFIG_PATH" $(PKG_CONFIG)
WLR_INCS = `$(WLR_PKG_CONFIG) --cflags wlroots-0.21 wayland-server`
WLR_LIBS = `$(WLR_PKG_CONFIG) --libs wlroots-0.21 wayland-server` \
	`test ! -f "$(WLR_LIBDIR)/pkgconfig/wlroots-0.21.pc" || echo "-Wl,-rpath,$(WLR_LIBDIR)"`

WARNFLAGS = -g -O2 -Wpedantic -Wall -Wextra -Wdeclaration-after-statement \
	-Wno-unused-parameter -Wshadow -Wunused-macros -Werror=strict-prototypes \
	-Werror=implicit -Werror=return-type -Werror=incompatible-pointer-types \
	-Wfloat-conversion
SANFLAGS = -fsanitize=address,undefined -fno-omit-frame-pointer
CPPFLAGS = -I../../src/render -DWLR_USE_UNSTABLE -D_POSIX_C_SOURCE=200809L
LDLIBS = $(WLR_LIBS) -lm

all: test

test_dim: ../../src/render/dim.c ../../src/render/dim.h test_dim.c
	$(CC) $(WARNFLAGS) $(CPPFLAGS) $(WLR_INCS) $(CFLAGS) \
		../../src/render/dim.c test_dim.c $(LDFLAGS) $(LDLIBS) -o $@

test_dim_san: ../../src/render/dim.c ../../src/render/dim.h test_dim.c
	$(CC) $(WARNFLAGS) $(SANFLAGS) $(CPPFLAGS) $(WLR_INCS) $(CFLAGS) \
		../../src/render/dim.c test_dim.c $(LDFLAGS) $(LDLIBS) -o $@

test: test_dim
	./test_dim

test-sanitizers: test_dim_san
	./test_dim_san

clean:
	rm -f test_dim test_dim_san

.PHONY: all test test-sanitizers clean
