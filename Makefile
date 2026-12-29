-include config.mk
CC      ?= cc
PREFIX  ?= /usr/local
BINDIR  ?= $(PREFIX)/bin
DATADIR ?= $(PREFIX)/share/mfmb
APPDIR  ?= $(PREFIX)/share/applications
ICONDIR ?= $(PREFIX)/share/icons/hicolor
PKGS    := libsystemd libmpg123 wayland-client wayland-cursor xkbcommon xcb xcb-shm xcb-shape xcb-present xcb-render xcb-xkb xkbcommon-x11 xcb-cursor freetype2 fontconfig alsa zlib ogg vorbis vorbisenc vorbisfile flac libcdio libcdio_cdda libcdio_paranoia libavformat libavcodec libavutil libswresample libopusenc opus libcurl libburn-1 libisofs-1
CFLAGS  ?= -O2
override CFLAGS += $(if $(MMJB_CONTACT_URL),-DMMJB_CONTACT_URL='"$(MMJB_CONTACT_URL)"') -std=c11 -D_DEFAULT_SOURCE -Ibuild $(shell pkg-config --cflags $(PKGS))
override LDLIBS += $(shell pkg-config --libs $(PKGS)) -lmp3lame -lm -lpthread -ldl
WLPROTO := $(shell pkg-config --variable=pkgdatadir wayland-protocols)
WLRPROTO := $(shell pkg-config --variable=pkgdatadir wlr-protocols)
SCANNER := $(shell pkg-config --variable=wayland_scanner wayland-scanner 2>/dev/null || echo wayland-scanner)
PROTOS  := xdg-shell:$(WLPROTO)/stable/xdg-shell/xdg-shell.xml \
           xdg-decoration-unstable-v1:$(WLPROTO)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml \
           cursor-shape-v1:$(WLPROTO)/staging/cursor-shape/cursor-shape-v1.xml \
           tablet-v2:$(WLPROTO)/stable/tablet/tablet-v2.xml \
           viewporter:$(WLPROTO)/stable/viewporter/viewporter.xml \
           relative-pointer-unstable-v1:$(WLPROTO)/unstable/relative-pointer/relative-pointer-unstable-v1.xml
ifneq ($(WLRPROTO),)
PROTOS  += wlr-layer-shell-unstable-v1:$(WLRPROTO)/unstable/wlr-layer-shell-unstable-v1.xml
override CFLAGS += -DMMJB_LAYER_SHELL
endif
PROTO_H := $(foreach p,$(PROTOS),build/$(word 1,$(subst :, ,$(p)))-client-protocol.h)
PROTO_C := $(foreach p,$(PROTOS),build/$(word 1,$(subst :, ,$(p)))-protocol.c)
SRC := $(filter-out src/tray/% src/app/pd_ipod.c src/app/pd_rio.c,$(wildcard src/*.c src/*/*.c))
GPOD := $(shell pkg-config --exists libgpod-1.0 glib-2.0 && echo yes)
ifeq ($(GPOD),yes)
SRC_PD  += src/app/pd_ipod.c
override CFLAGS += -DMMJB_HAVE_GPOD
override LDLIBS += $(shell pkg-config --libs libgpod-1.0 glib-2.0)
build/src/app/pd_ipod.o: override CFLAGS += $(shell pkg-config --cflags libgpod-1.0 glib-2.0)
endif
RIOUTIL := $(shell printf '\043include <sys/types.h>\n\043include <rio.h>\nint main(void){return return_type_rio(0);}\n' | $(CC) -x c -o /dev/null - -lrioutil 2>/dev/null && echo yes)
ifeq ($(RIOUTIL),yes)
SRC_PD  += src/app/pd_rio.c
override CFLAGS += -DMMJB_HAVE_RIOUTIL
override LDLIBS += -lrioutil
endif
LILV := $(shell pkg-config --exists lilv-0 lv2 && echo yes)
ifeq ($(LILV),yes)
override CFLAGS += -DMMJB_HAVE_LILV
override LDLIBS += $(shell pkg-config --libs lilv-0)
build/src/audio/lv2host.o: override CFLAGS += $(shell pkg-config --cflags lilv-0 lv2)
endif
OBJ := $(SRC:%.c=build/%.o) $(SRC_PD:%.c=build/%.o) $(PROTO_C:.c=.o) build/builtin_skins.o
SKINDIRS := $(patsubst %/NAME,%,$(wildcard skins/*/NAME))
TRAY_SRC := src/tray/tray.c src/tray/sni.c src/app/trayctl.c src/app/assoc.c src/app/settings.c src/skin/ini.c \
            src/ui/dialog.c src/gfx/canvas.c src/gfx/text.c src/gfx/bmp.c src/gfx/region.c src/platform/window.c src/platform/wl_window.c src/platform/x11_window.c
TRAY_OBJ := $(TRAY_SRC:%.c=build/%.o) $(PROTO_C:.c=.o)
TRAY_PKGS := wayland-client wayland-cursor xkbcommon xcb xcb-shm xcb-shape xcb-present xcb-render xcb-xkb xkbcommon-x11 xcb-cursor freetype2 fontconfig libsystemd
.SECONDARY: $(PROTO_H) $(PROTO_C)
all: build/data.stamp mfmb mfmb_tray
build/data.stamp: $(wildcard config.mk) $(shell find res tools -type f) $(ORIG_EXE) $(ORIG_SKINS) $(ORIG_HP) $(foreach x,$(ORIG_EXTRA),$(firstword $(subst =, ,$(x))))
	@test -f config.mk || { echo "run ./configure first"; exit 1; }
	sh tools/extract-original.sh data "$(ORIG_EXE)" $(if $(ORIG_SKINS),--skins "$(ORIG_SKINS)") $(if $(ORIG_HP),--hp "$(ORIG_HP)") \
	    $(foreach x,$(ORIG_EXTRA),--extra "$(x)")
	@mkdir -p build && touch $@
build/builtin_skins.c: tools/embedskins.sh $(foreach d,$(SKINDIRS),$(wildcard $(d)/*))
	@mkdir -p build
	sh tools/embedskins.sh $@ $(SKINDIRS)
mfmb: $(OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)
mfmb_tray: $(TRAY_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(shell pkg-config --libs $(TRAY_PKGS)) -lm
build/%-client-protocol.h:
	@mkdir -p build
	$(SCANNER) client-header $(word 2,$(subst :, ,$(filter $*:%,$(PROTOS)))) $@
build/%-protocol.c:
	@mkdir -p build
	$(SCANNER) private-code $(word 2,$(subst :, ,$(filter $*:%,$(PROTOS)))) $@
build/%-protocol.o: build/%-protocol.c
	$(CC) $(CFLAGS) -c -o $@ $<
build/%.o: %.c $(PROTO_H)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<
install: all
	install -Dm755 mfmb $(DESTDIR)$(BINDIR)/mfmb
	install -Dm755 mfmb_tray $(DESTDIR)$(BINDIR)/mfmb_tray
	install -dm755 $(DESTDIR)$(DATADIR)
	cp -r data/. $(DESTDIR)$(DATADIR)/
	find $(DESTDIR)$(DATADIR) -type d -exec chmod 755 {} +
	find $(DESTDIR)$(DATADIR) -type f -exec chmod 644 {} +
	install -Dm644 dist/mfmb.desktop $(DESTDIR)$(APPDIR)/mfmb.desktop
	for s in 16 32 48; do install -Dm644 data/icons/mfmb-$$s.png $(DESTDIR)$(ICONDIR)/$${s}x$${s}/apps/mfmb.png; done
uninstall:
	rm -f $(DESTDIR)$(BINDIR)/mfmb $(DESTDIR)$(BINDIR)/mfmb_tray $(DESTDIR)$(APPDIR)/mfmb.desktop
	for s in 16 32 48; do rm -f $(DESTDIR)$(ICONDIR)/$${s}x$${s}/apps/mfmb.png; done
	rm -rf $(DESTDIR)$(DATADIR)
clean:
	rm -rf build mfmb mfmb_tray
distclean: clean
	rm -rf data config.mk .orig
.PHONY: all install uninstall clean distclean
print-ldlibs:
	@echo $(LDLIBS)
.PHONY: print-ldlibs
-include $(OBJ:.o=.d) $(TRAY_OBJ:.o=.d)
