# MusicMatch Jukebox 6.0 - native Linux reconstruction
# Dependencies: wayland-client, wayland-protocols, wayland-scanner, xkbcommon,
#               xcb (shm, shape, present, xkb, cursor) and xkbcommon-x11 (the X11 backend),
#               wlr-protocols, freetype2, fontconfig, alsa, libmpg123, lame and the
#               other system packages in PKGS; nothing is bundled. Optional: wine
#               (only its fonts: the dialogs' MS Sans Serif, sserife.fon).

# ./configure writes config.mk: PREFIX and the original files it found
-include config.mk
CC      ?= cc
PKGS    := libsystemd libmpg123 wayland-client wayland-cursor xkbcommon xcb xcb-shm xcb-shape xcb-present xcb-render xcb-xkb xkbcommon-x11 xcb-cursor freetype2 fontconfig alsa zlib ogg vorbis vorbisenc vorbisfile flac libcdio libcdio_cdda libcdio_paranoia libavformat libavcodec libavutil libswresample libopusenc opus libcurl libburn-1 libisofs-1
CFLAGS  ?= -O2 -g
CFLAGS  += $(if $(MMJB_CONTACT_URL),-DMMJB_CONTACT_URL='"$(MMJB_CONTACT_URL)"') -MMD -MP -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Ibuild $(shell pkg-config --cflags $(PKGS))
LDLIBS  += $(shell pkg-config --libs $(PKGS)) -lmp3lame -lm -lpthread -ldl

WLPROTO := $(shell pkg-config --variable=pkgdatadir wayland-protocols)
WLRPROTO := $(shell pkg-config --variable=pkgdatadir wlr-protocols)
SCANNER := $(shell pkg-config --variable=wayland_scanner wayland-scanner 2>/dev/null || echo wayland-scanner)

PROTOS  := xdg-shell:$(WLPROTO)/stable/xdg-shell/xdg-shell.xml \
           xdg-decoration-unstable-v1:$(WLPROTO)/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml \
           cursor-shape-v1:$(WLPROTO)/staging/cursor-shape/cursor-shape-v1.xml \
           tablet-v2:$(WLPROTO)/stable/tablet/tablet-v2.xml \
           viewporter:$(WLPROTO)/stable/viewporter/viewporter.xml \
           relative-pointer-unstable-v1:$(WLPROTO)/unstable/relative-pointer/relative-pointer-unstable-v1.xml
# Always on Top only with the wlr-protocols package (not packaged by Debian or openSUSE)
ifneq ($(WLRPROTO),)
PROTOS  += wlr-layer-shell-unstable-v1:$(WLRPROTO)/unstable/wlr-layer-shell-unstable-v1.xml
CFLAGS  += -DMMJB_LAYER_SHELL
endif
# Send to Device: each player family only with its distribution library
# (nothing is bundled): iPod through libgpod, Rio 600 / Nike psa[play
# through librioutil (rioutil: no pkg-config file, so rio.h + -lrioutil)
GPOD := $(shell pkg-config --exists libgpod-1.0 glib-2.0 && echo yes)
ifeq ($(GPOD),yes)
SRC_PD  += src/app/pd_ipod.c
CFLAGS  += -DMMJB_HAVE_GPOD
LDLIBS  += $(shell pkg-config --libs libgpod-1.0 glib-2.0)   # glib named too: pd_ipod.c calls it, and Arch lists it as private to libgpod
build/src/app/pd_ipod.o: CFLAGS += $(shell pkg-config --cflags libgpod-1.0 glib-2.0)
endif
RIOUTIL := $(shell printf '\043include <sys/types.h>\n\043include <rio.h>\nint main(void){return return_type_rio(0);}\n' | $(CC) -x c -o /dev/null - -lrioutil 2>/dev/null && echo yes)
ifeq ($(RIOUTIL),yes)
SRC_PD  += src/app/pd_rio.c
CFLAGS  += -DMMJB_HAVE_RIOUTIL
LDLIBS  += -lrioutil
endif
# View > Sound Enhancement: LV2 effects through lilv (Arch: lilv lv2;
# Debian / Ubuntu: liblilv-dev lv2-dev); without it the list is empty
LILV := $(shell pkg-config --exists lilv-0 lv2 && echo yes)
ifeq ($(LILV),yes)
CFLAGS  += -DMMJB_HAVE_LILV
LDLIBS  += $(shell pkg-config --libs lilv-0)
build/src/audio/lv2host.o: CFLAGS += $(shell pkg-config --cflags lilv-0 lv2)
endif
PROTO_H := $(foreach p,$(PROTOS),build/$(word 1,$(subst :, ,$(p)))-client-protocol.h)
PROTO_C := $(foreach p,$(PROTOS),build/$(word 1,$(subst :, ,$(p)))-protocol.c)

SRC := src/main.c src/app/rack.c src/gfx/canvas.c src/gfx/bmp.c src/gfx/text.c src/gfx/region.c \
       src/skin/ini.c src/skin/theme.c src/skin/builtin.c src/app/settings.c src/ui/controls.c src/ui/menu.c src/ui/menudata.c src/ui/mainwnd.c src/ui/dialog.c src/app/options.c \
       src/platform/window.c src/platform/wl_window.c src/platform/x11_window.c src/audio/audio.c src/audio/eq.c src/audio/decoder.c src/audio/dec_xiph.c src/audio/dec_cdda.c src/audio/dec_ffmpeg.c src/audio/devices.c src/audio/chime.c \
       src/cd/cdtoc.c src/cd/encoder.c src/cd/ripper.c src/cd/cdspeed.c src/cd/songdetect.c src/cd/cdmon.c src/ui/recwnd.c src/ui/libgrid.c src/ui/skinext.c src/app/tags.c src/app/library.c src/app/ddf.c src/app/datpl.c src/app/instance.c src/app/trayctl.c src/app/assoc.c src/app/recorder.c src/app/modal.c \
       src/gfx/image.c src/app/print.c src/app/printdlg.c src/app/eqdlg.c src/app/visdlg.c src/vis/mmvisual.c src/vis/smokehd.c src/vis/render_sw.c src/app/tagedit.c src/platform/portal.c src/app/convert.c src/app/opendlg.c src/ui/balloon.c \
        src/app/json.c src/app/http.c src/app/mbz.c src/app/artcache.c src/cd/burner.c src/app/cdcreate.c src/app/jewel.c src/app/jcdlg.c src/app/artwork.c src/app/mbsched.c src/app/autodj.c src/app/adjdlg.c src/app/stag.c src/app/stagdlg.c src/app/mbinfo.c src/app/mbpage.c src/app/tagwrite.c src/app/lyrics.c src/app/lyrprov.c src/app/cupsapi.c src/app/cupsgate.c src/ui/media.c src/ui/mediawnd.c src/ui/welcome.c \
        src/app/portdev.c src/app/devdlg.c src/app/pd_sys.c src/app/wallpaper.c src/audio/lv2host.c src/app/dsp.c src/app/dspui.c src/app/update.c
OBJ := $(SRC:%.c=build/%.o) $(SRC_PD:%.c=build/%.o) $(PROTO_C:.c=.o) build/builtin_skins.o
.DEFAULT_GOAL := all
# the built-in skins (src/skin/builtin.h): every folder of skins/ with a NAME
SKINDIRS := $(patsubst %/NAME,%,$(wildcard skins/*/NAME))
build/builtin_skins.c: tools/embedskins.sh $(foreach d,$(SKINDIRS),$(wildcard $(d)/*))
	@mkdir -p build
	sh tools/embedskins.sh $@ $(SKINDIRS)
# the generated protocol sources are kept (tests compile against them)
.SECONDARY: $(PROTO_H) $(PROTO_C)

TRAY_SRC := src/tray/tray.c src/tray/sni.c src/app/trayctl.c src/app/assoc.c src/app/settings.c src/skin/ini.c \
            src/ui/dialog.c src/gfx/canvas.c src/gfx/text.c src/gfx/bmp.c src/gfx/region.c src/platform/window.c src/platform/wl_window.c src/platform/x11_window.c
TRAY_OBJ := $(TRAY_SRC:%.c=build/%.o) $(PROTO_C:.c=.o)
TRAY_PKGS := wayland-client wayland-cursor xkbcommon xcb xcb-shm xcb-shape xcb-present xcb-render xcb-xkb xkbcommon-x11 xcb-cursor freetype2 fontconfig libsystemd

all: build/data.stamp mfmb mfmb_tray

# data/ = res/ (this project's files) + what tools/extract-original.sh takes
# out of the original files; the original files themselves are not copied
build/data.stamp: $(wildcard config.mk) tools/extract-original.sh tools/dialogs.py tools/tray_icon.py $(shell find res -type f) \
                  $(ORIG_EXE) $(ORIG_SKINS) $(ORIG_HP) $(foreach x,$(ORIG_EXTRA),$(firstword $(subst =, ,$(x))))
	@test -f config.mk || { echo "run ./configure first: it checks the packages and the original files in original/"; exit 1; }
	sh tools/extract-original.sh data "$(ORIG_EXE)" $(if $(ORIG_SKINS),--skins "$(ORIG_SKINS)") $(if $(ORIG_HP),--hp "$(ORIG_HP)") \
	    $(foreach x,$(ORIG_EXTRA),--extra "$(x)")
	@mkdir -p build && touch $@
data: build/data.stamp

mfmb_tray: $(TRAY_OBJ)
	$(CC) $(CFLAGS) -o $@ $(TRAY_OBJ) $(shell pkg-config --libs $(TRAY_PKGS)) -lm

mfmb: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

build/%-client-protocol.h:
	@mkdir -p build
	$(SCANNER) client-header $(word 2,$(subst :, ,$(filter $*:%,$(PROTOS)))) $@
build/%-protocol.c:
	@mkdir -p build
	$(SCANNER) private-code $(word 2,$(subst :, ,$(filter $*:%,$(PROTOS)))) $@

build/%.o: %.c $(PROTO_H)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<
build/%.o: build/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

# Installs the binary and the bundled data (27 skins + mmjb.exe UI bitmaps).
# The program finds the data next to itself (./data, ../share/mfmb) or in
# $XDG_DATA_DIRS/mfmb; nothing from the original installer is needed.
PREFIX  ?= /usr/local
BINDIR  ?= $(PREFIX)/bin
DATADIR ?= $(PREFIX)/share/mfmb

APPDIR  ?= $(PREFIX)/share/applications
ICONDIR ?= $(PREFIX)/share/icons/hicolor

install: build/data.stamp mfmb mfmb_tray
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
	rm -rf data config.mk

.PHONY: all data clean distclean install uninstall
# the libraries the program links with (what configure and the optional
# packages found): for tests that link the program's objects
print-ldlibs:
	@echo $(LDLIBS)
.PHONY: print-ldlibs

-include $(OBJ:.o=.d)

# the version, from src/version.h only
VERSION := $(shell sed -n 's/^\#define MMJB_ORIGINAL_VERSION "\(.*\)".*/\1/p' src/version.h).R$(shell sed -n 's/^\#define MMJB_NATIVE_REVISION *\([0-9]*\).*/\1/p' src/version.h)
version:
	@echo $(VERSION)
# the release archive: mfmb-dev-<version>.tar.gz (sources, no build output)
dist:
	tar --exclude=./build --exclude=./data --exclude=./config.mk --exclude='./original/*' --exclude=./mfmb --exclude=./mfmb_tray \
	    --exclude='*.tar.gz' --exclude=__pycache__ --transform 's,^\.,mfmb-dev-$(VERSION),' -cf ../.mfmb-dist.tmp . && \
	tar --transform 's,^\.,mfmb-dev-$(VERSION),' -rf ../.mfmb-dist.tmp ./original/README.txt && \
	gzip -9n < ../.mfmb-dist.tmp > mfmb-dev-$(VERSION).tar.gz && rm ../.mfmb-dist.tmp
.PHONY: version dist

# mbprobe: what MusicBrainz answers this machine (diagnosis; not installed)
MBPROBE_SRC := tools/mbprobe.c src/app/mbsched.c src/app/http.c src/app/stag.c src/app/json.c src/app/mbz.c src/app/tags.c src/app/tagwrite.c src/skin/ini.c
mbprobe: $(MBPROBE_SRC) src/app/mbsched.h src/app/http.h src/app/stag.h src/app/tags.h src/version.h
	$(CC) -O2 -std=c11 -D_DEFAULT_SOURCE -Wall -Wextra $(if $(MMJB_CONTACT_URL),-DMMJB_CONTACT_URL='"$(MMJB_CONTACT_URL)"') -o $@ $(MBPROBE_SRC) $(shell pkg-config --cflags --libs libcurl libavformat libavcodec libavutil ogg vorbis flac zlib) -lpthread -lm
