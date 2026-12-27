_VERSION = 0.10-dev
VERSION  = `git describe --tags --dirty 2>/dev/null || echo $(_VERSION)`

PKG_CONFIG = pkg-config

# paths
PREFIX = /usr/local
MANDIR = $(PREFIX)/share/man
DATADIR = $(PREFIX)/share

# Look for a private development build alongside system pkg-config paths.
WLR_LIBDIR = $(HOME)/.local/opt/wlroots-0.21/lib
WLR_PKG_CONFIG = PKG_CONFIG_PATH="$(WLR_LIBDIR)/pkgconfig:$$PKG_CONFIG_PATH" $(PKG_CONFIG)
WLR_INCS = `$(WLR_PKG_CONFIG) --cflags wlroots-0.21`
WLR_LIBS = `$(WLR_PKG_CONFIG) --libs wlroots-0.21` \
	`test ! -f "$(WLR_LIBDIR)/pkgconfig/wlroots-0.21.pc" || echo "-Wl,-rpath,$(WLR_LIBDIR)"`

XWAYLAND =
XLIBS =
# Uncomment to build XWayland support
#XWAYLAND = -DXWAYLAND
#XLIBS = xcb xcb-icccm

# dwl itself only uses C99 features, but wlroots' headers use anonymous unions (C11).
# To avoid warnings about them, we do not use -std=c99 and instead of using the
# gmake default 'CC=c99', we use cc.
CC = cc
