# livewall for Linux. Needs: a C compiler, pkg-config, wayland-scanner and the
# development files for wayland-client, wayland-egl, wayland-protocols, egl,
# glesv2, x11, and libxrandr, libmpv and libdbus-1 (headers only: they are
# loaded at runtime).
# livewall-web (web pages) also needs webkit2gtk-4.1 and
# gtk-layer-shell; livewall-settings (the Settings window) needs gtk+-3.0;
# livewall-playing (the playing song, for scenes) needs glib-2.0 (gio).
# What can't be built is left out, and said.
#
#   make            -> build/livewall (and build/livewall.debug, for reading crash reports)
#                      build/livewall-scene (scenes), build/livewall-model (3D models), build/livewall-playing, build/livewall-web and build/livewall-settings
#   make install    -> ~/.local/bin (PREFIX=/usr/local for everyone)

CC      ?= cc
PREFIX  ?= $(HOME)/.local
BUILD   := build
PKGS    := wayland-client wayland-egl egl glesv2 x11
CFLAGS  ?= -O2 -g
VERSION := $(shell sed -n 's/^\#define LW_VERSION_STR "\(.*\)"/\1/p' ../src/version.h)
CFLAGS  += -DLW_VERSION='"$(VERSION)"' -std=c11 -D_GNU_SOURCE -Wall -Wextra -I$(BUILD) $(shell pkg-config --cflags $(PKGS) mpv dbus-1)
LDLIBS  := $(shell pkg-config --libs $(PKGS)) -ldl -lm

WL_PROTOCOLS := $(shell pkg-config --variable=pkgdatadir wayland-protocols)
SCANNER      := $(shell pkg-config --variable=wayland_scanner wayland-scanner 2>/dev/null || echo wayland-scanner)

WEB_PKGS     := webkit2gtk-4.1 gtk-layer-shell-0 gtk+-wayland-3.0 gtk+-x11-3.0 wayland-client
HAVE_WEB     := $(shell pkg-config --exists $(WEB_PKGS) && echo yes)
SET_PKGS     := gtk+-3.0 x11
SONG_PKGS    := gio-2.0
HAVE_SONG    := $(shell pkg-config --exists $(SONG_PKGS) && echo yes)
HAVE_SET     := $(shell pkg-config --exists $(SET_PKGS) && echo yes)

GEN := $(BUILD)/builtin_shaders.h \
       $(BUILD)/wlr-layer-shell-unstable-v1-client-protocol.h $(BUILD)/wlr-layer-shell-unstable-v1-protocol.c \
       $(BUILD)/xdg-shell-client-protocol.h $(BUILD)/xdg-shell-protocol.c \
       $(BUILD)/xdg-output-client-protocol.h $(BUILD)/xdg-output-protocol.c
SRC := main.c bus.c config.c ctl.c apps.c clock.c clocktext.c crash.c decoder.c egl.c frames.c gl.c helper.c import.c json.c kwin.c media.c modelset.c page.c png.c props.c scene.c scenefold.c tray.c wayland.c x11.c
OBJ := $(SRC:%.c=$(BUILD)/%.o) $(BUILD)/sound.o $(BUILD)/spectrum.o $(BUILD)/clockface.o $(BUILD)/wlr-layer-shell-unstable-v1-protocol.o $(BUILD)/xdg-shell-protocol.o $(BUILD)/xdg-output-protocol.o
WEB_OBJ := $(BUILD)/web.o $(BUILD)/playing.o $(BUILD)/sound.o $(BUILD)/spectrum.o $(BUILD)/config.o $(BUILD)/json.o $(BUILD)/props.o

# livewall-scene: the scene player in C (../src/native) with OpenGL ES, and what it is built with that others wrote:
# QuickJS (the scenes' scripts) and FreeType (their text), the same parts and the same setup as in ../build.bat.
QUICKJS      := quickjs cutils dtoa libregexp libunicode
FREETYPE     := base/ftsystem base/ftinit base/ftdebug base/ftbase base/ftmm base/ftbitmap autofit/autofit truetype/truetype cff/cff \
                psaux/psaux psnames/psnames pshinter/pshinter sfnt/sfnt smooth/smooth
FT           := '-DFT_CONFIG_OPTIONS_H=<ftoption_lw.h>' '-DFT_CONFIG_MODULES_H=<ftmodule_lw.h>' \
                '-DFT_CONFIG_STANDARD_LIBRARY_H=<ftstdlib_lw.h>' -I../tools/freetype -I../third_party/freetype/include
THIRD_OBJ    := $(QUICKJS:%=$(BUILD)/quickjs/%.o) $(FREETYPE:%=$(BUILD)/freetype/%.o)
APART        := -ffunction-sections -fdata-sections # so the linker can leave out what nothing uses
NATIVE       := $(patsubst ../src/native/%.c,%,$(filter-out %/gfx_d3d11.c %/clip_mf.c %/voice_mf.c,$(wildcard ../src/native/*.c)))
SCENE_OBJ    := $(NATIVE:%=$(BUILD)/native/%.o) $(THIRD_OBJ) $(BUILD)/scenehelp.o $(BUILD)/helper.o $(BUILD)/egl.o $(BUILD)/scenebase.o
OBJ          += $(BUILD)/native/voice_mpv.o $(BUILD)/native/mpv_lib.o # a video's own sound
OBJ          += $(BUILD)/model/pose.o # a 3D model's settings

# livewall-model: 3D models (../src/src_model.c), drawn by the code Windows draws them with, on OpenGL ES (d3d.c). Its
# shaders are made by tools/stage/glsl.js.
MODEL_OBJ    := $(BUILD)/model/src_model.o $(BUILD)/model/room.o $(BUILD)/model/pose.o $(BUILD)/model/glbdec.o $(BUILD)/modelhelp.o \
                $(BUILD)/modelread.o $(BUILD)/d3d.o $(BUILD)/png.o $(BUILD)/helper.o $(BUILD)/egl.o $(BUILD)/rooms.o $(FREETYPE:%=$(BUILD)/freetype/%.o)

SET_OBJ := $(BUILD)/settings.o $(BUILD)/gallery.o $(BUILD)/files.o $(BUILD)/config.o $(BUILD)/ctl.o $(BUILD)/import.o $(BUILD)/json.o \
           $(BUILD)/page.o $(BUILD)/props.o $(BUILD)/clocktext.o $(BUILD)/clockface.o $(BUILD)/modelset.o $(BUILD)/model/pose.o $(BUILD)/pixels.o

all: $(BUILD)/livewall $(BUILD)/livewall-scene $(BUILD)/livewall-model $(if $(HAVE_SONG),$(BUILD)/livewall-playing) $(if $(HAVE_WEB),$(BUILD)/livewall-web) $(if $(HAVE_SET),$(BUILD)/livewall-settings)
ifneq ($(HAVE_WEB),yes)
	@echo "livewall-web (web pages) was not built: it needs the development files of webkit2gtk-4.1 and gtk-layer-shell"
endif
ifneq ($(HAVE_SET),yes)
	@echo "livewall-settings (the Settings window) was not built: it needs the development files of GTK 3"
endif

$(BUILD)/livewall: $(OBJ)
	$(CC) $(LDFLAGS) -Wl,--gc-sections -o $@ $(OBJ) $(LDLIBS)
	objcopy --only-keep-debug $@ $(BUILD)/livewall.debug  # for reading crash reports: addr2line -f -e livewall.debug 0x...
	strip $@

$(BUILD)/livewall-scene: $(SCENE_OBJ)
	$(CC) $(LDFLAGS) -Wl,--gc-sections -o $@ $(SCENE_OBJ) $(shell pkg-config --libs egl glesv2) -ldl -lm -lpthread
	objcopy --only-keep-debug $@ $(BUILD)/livewall-scene.debug
	strip $@

$(BUILD)/livewall-model: $(MODEL_OBJ)
	$(CC) $(LDFLAGS) -Wl,--gc-sections -o $@ $(MODEL_OBJ) $(shell pkg-config --libs egl glesv2) -ldl -lm -lpthread
	objcopy --only-keep-debug $@ $(BUILD)/livewall-model.debug
	strip $@

$(BUILD)/livewall-playing: $(BUILD)/songhelp.o $(BUILD)/playing.o
	$(CC) $(LDFLAGS) -o $@ $^ $(shell pkg-config --libs $(SONG_PKGS))
	strip $@

$(BUILD)/livewall-web: $(WEB_OBJ)
	$(CC) $(LDFLAGS) -o $@ $(WEB_OBJ) $(shell pkg-config --libs $(WEB_PKGS)) -ldl -lm -lpthread
	strip $@

$(BUILD)/livewall-settings: $(SET_OBJ)
	$(CC) $(LDFLAGS) -o $@ $(SET_OBJ) $(shell pkg-config --libs $(SET_PKGS)) -ldl -lm
	strip $@

$(BUILD)/settings.o $(BUILD)/gallery.o: CFLAGS += $(shell pkg-config --cflags $(SET_PKGS)) -Wno-deprecated-declarations
$(BUILD)/settings.o $(BUILD)/gallery.o: gallery.h
$(BUILD)/settings.o: props.h modelset.h ../src/clockface.h
$(BUILD)/pixels.o: frames.c frames.h helper.h | $(BUILD) # Settings' preview of a 3D model: GTK draws its frames
	$(CC) $(CFLAGS) -DFRAMES_PIXELS -c -o $@ $<
$(BUILD)/settings.o: CFLAGS += -DFRAMES_PIXELS
$(BUILD)/files.S: ../docs/images/logo.png livewall-settings.desktop ../src/rooms/small.jpg Makefile | $(BUILD)
	{ echo '.section .rodata'; echo '.global icon_start, icon_end, entry_start, entry_end, rooms_start, rooms_end'; \
	  echo 'rooms_start: .incbin "../src/rooms/small.jpg"'; echo 'rooms_end:'; \
	  echo 'icon_start: .incbin "../docs/images/logo.png"'; echo 'icon_end:'; \
	  echo 'entry_start: .incbin "livewall-settings.desktop"'; echo 'entry_end:'; \
	  echo '.section .note.GNU-stack,"",%progbits'; } > $@
$(BUILD)/files.o: $(BUILD)/files.S
	$(CC) -c -o $@ $<

# As on Windows: small, but for what is worked out every frame.
$(BUILD)/native/%.o: ../src/native/%.c $(wildcard ../src/native/*.h) Makefile # flags that change a structure must reach every part
	@mkdir -p $(BUILD)/native
	$(CC) $(NATIVE_FIRST) $(CFLAGS) -Os $(NATIVE_FAST) $(APART) $(NATIVE_ALSO) -Wno-missing-field-initializers -DNAT_GLES -c -o $@ $<
$(BUILD)/native/particles.o $(BUILD)/native/maths.o $(BUILD)/native/tex.o: NATIVE_FAST := -O2
$(BUILD)/native/text.o: NATIVE_FIRST := $(FT) # before the PC's own FreeType, which mpv's flags can bring along
$(BUILD)/native/text.o: $(wildcard ../tools/freetype/*.h)
$(BUILD)/native/script.o: NATIVE_ALSO := -Wno-unused-parameter -Wno-sign-compare # quickjs.h
$(BUILD)/native/script.o: ../third_party/quickjs/quickjs.h

# Not ours to put right: no warnings. QuickJS counts on whole numbers that wrap around (-fwrapv, as its own Makefile has it).
$(BUILD)/quickjs/%.o: ../third_party/quickjs/%.c $(wildcard ../third_party/quickjs/*.h) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -std=gnu11 -O2 -fwrapv $(APART) -w -DLW_NO_ATOMICS '-DCONFIG_VERSION="lw"' -c -o $@ $<
$(BUILD)/freetype/%.o: ../third_party/freetype/src/%.c $(wildcard ../tools/freetype/*.h) Makefile
	@mkdir -p $(@D)
	$(CC) $(FT) $(CFLAGS) -std=gnu11 -Os $(APART) -w -DFT2_BUILD_LIBRARY -c -o $@ $<
$(BUILD)/scenehelp.o: $(wildcard ../src/native/*.h) Makefile
$(BUILD)/scenehelp.o: CFLAGS += -DNAT_GLES -Wno-missing-field-initializers $(APART)
# The shaders as the .h files that fxc makes on Windows, and what comes with each room.
STAGE := $(patsubst ../shaders/stage/%.glsl,$(BUILD)/stage/%.h,$(filter-out ../shaders/stage/room%,$(wildcard ../shaders/stage/*.glsl)))
$(BUILD)/stage/%.h: ../shaders/stage/%.glsl
	@mkdir -p $(@D)
	@{ echo 'static const BYTE g_$*[] = {'; od -An -v -tu1 $< | sed 's/[0-9][0-9]*/&,/g'; echo '};'; } > $@
$(BUILD)/model/%.o: ../src/%.c $(wildcard ../src/*.h) d3d.h $(STAGE) Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(APART) -Wno-missing-field-initializers -I$(BUILD)/stage -c -o $@ $<
$(BUILD)/modelset.o: modelset.h ../src/pose.h ../src/plain.h
$(BUILD)/main.o: modelset.h
$(patsubst %.c,$(BUILD)/%.o,$(shell grep -lw LW_VERSION *.c)): ../src/version.h # the parts only work with their own version
$(BUILD)/modelhelp.o $(BUILD)/d3d.o: d3d.h $(STAGE) $(wildcard ../src/*.h)
$(BUILD)/modelhelp.o: CFLAGS := $(FT) $(CFLAGS)
$(BUILD)/modelhelp.o: CFLAGS += -I$(BUILD)/stage -Wno-format-truncation
$(BUILD)/modelread.o: ../src/model.h ../src/plain.h
$(BUILD)/rooms.S: rooms.sh ../src/scene/fonts/Monofur-PK7og.ttf $(wildcard ../src/rooms/*.jpg) $(wildcard ../shaders/stage/room*.glsl) | $(BUILD)
	sh rooms.sh > $@
$(BUILD)/rooms.o: $(BUILD)/rooms.S
	$(CC) -c -o $@ $<
OWN_FONTS := $(addprefix ../src/scene/fonts/, 8bitOperatorPlus8-Regular.ttf Monofur-PK7og.ttf PermanentMarker-Regular.ttf PoiretOne-Regular.ttf Segment7Standard.otf livewall-round.ttf livewall-segment.ttf LICENSES.txt monof_tt-be11.txt) # as tools/pack.c joins them: the length of the name, the name, the size, the bytes
$(BUILD)/scenebase.S: ../src/native/base.pkg ../src/scene/base_random.bin $(OWN_FONTS) | $(BUILD)
	{ echo '.section .rodata'; echo '.global scene_base, scene_base_end, scene_random, scene_random_end'; echo '.balign 4096'; \
	  echo 'scene_base: .incbin "../src/native/base.pkg"'; echo 'scene_base_end:'; \
	  echo 'scene_random: .incbin "../src/scene/base_random.bin"'; echo 'scene_random_end:'; \
	  echo '.global scene_fonts, scene_fonts_end'; echo 'scene_fonts:'; \
	  for f in $(OWN_FONTS); do n=$$(basename $$f); printf '.2byte %d\n.ascii "%s"\n.4byte %d\n.incbin "%s"\n' $$(printf %s $$n | wc -c) $$n $$(stat -c %s $$f) $$f; done; \
	  echo 'scene_fonts_end:'; \
	  echo '.section .note.GNU-stack,"",%progbits'; } > $@
$(BUILD)/scenebase.o: $(BUILD)/scenebase.S
	$(CC) -c -o $@ $<

# Small rather than fast: these only answer now and then, or pass on what others drew.
NOW_AND_THEN := tray kwin bus config import props json crash apps ctl page decoder helper frames modelset scene sound
$(NOW_AND_THEN:%=$(BUILD)/%.o): CFLAGS += -Os -Wno-format-truncation # a name that is too long is cut on purpose
$(BUILD)/tray.o $(BUILD)/kwin.o $(BUILD)/bus.o: bus.h
$(BUILD)/playing.o $(BUILD)/songhelp.o: CFLAGS += -Os $(shell pkg-config --cflags $(SONG_PKGS)) -Wno-pedantic
$(BUILD)/songhelp.o $(BUILD)/scene.o: playing.h
$(BUILD)/web.o: CFLAGS += $(shell pkg-config --cflags $(WEB_PKGS)) -Wno-deprecated-declarations -Wno-pedantic
$(BUILD)/web.o: ../src/page_js.h sound.h playing.h
$(BUILD)/playing.o: playing.h
$(BUILD)/sound.o: sound.h ../src/spectrum.h
$(BUILD)/import.o $(BUILD)/props.o $(BUILD)/json.o: json.h
$(BUILD)/props.o: props.h
$(BUILD)/spectrum.o: ../src/spectrum.c ../src/spectrum.h | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<
$(BUILD)/clock.o $(BUILD)/clocktext.o $(BUILD)/clockface.o: CFLAGS += -Os
$(BUILD)/clockface.o: ../src/clockface.c ../src/clockface.h | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/%.o: %.c lw.h helper.h frames.h ../src/clockface.h $(GEN) | $(BUILD)
	$(CC) $(CFLAGS) $(APART) -c -o $@ $<

$(BUILD)/%.o: $(BUILD)/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/builtin_shaders.h: embed.sh $(wildcard ../shaders/glsl/*.glsl) | $(BUILD)
	sh embed.sh ../shaders/glsl > $@

$(BUILD)/wlr-layer-shell-unstable-v1-client-protocol.h: protocols/wlr-layer-shell-unstable-v1.xml | $(BUILD)
	$(SCANNER) client-header $< $@
$(BUILD)/wlr-layer-shell-unstable-v1-protocol.c: protocols/wlr-layer-shell-unstable-v1.xml | $(BUILD)
	$(SCANNER) private-code $< $@
$(BUILD)/xdg-shell-client-protocol.h: | $(BUILD)
	$(SCANNER) client-header $(WL_PROTOCOLS)/stable/xdg-shell/xdg-shell.xml $@
$(BUILD)/xdg-output-client-protocol.h: | $(BUILD)
	$(SCANNER) client-header $(WL_PROTOCOLS)/unstable/xdg-output/xdg-output-unstable-v1.xml $@
$(BUILD)/xdg-output-protocol.c: | $(BUILD)
	$(SCANNER) private-code $(WL_PROTOCOLS)/unstable/xdg-output/xdg-output-unstable-v1.xml $@
$(BUILD)/xdg-shell-protocol.c: | $(BUILD)
	$(SCANNER) private-code $(WL_PROTOCOLS)/stable/xdg-shell/xdg-shell.xml $@

$(BUILD):
	mkdir -p $@

install: all
	install -Dm755 $(BUILD)/livewall $(DESTDIR)$(PREFIX)/bin/livewall
	install -Dm755 $(BUILD)/livewall-scene $(DESTDIR)$(PREFIX)/bin/livewall-scene
	install -Dm755 $(BUILD)/livewall-model $(DESTDIR)$(PREFIX)/bin/livewall-model
	$(if $(HAVE_SONG),install -Dm755 $(BUILD)/livewall-playing $(DESTDIR)$(PREFIX)/bin/livewall-playing)
	$(if $(HAVE_WEB),install -Dm755 $(BUILD)/livewall-web $(DESTDIR)$(PREFIX)/bin/livewall-web)
ifeq ($(HAVE_SET),yes)
	install -Dm755 $(BUILD)/livewall-settings $(DESTDIR)$(PREFIX)/bin/livewall-settings
	install -Dm644 ../docs/images/logo.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/512x512/apps/livewall.png
	mkdir -p $(DESTDIR)$(PREFIX)/share/applications
	sed 's|@BIN@|$(PREFIX)/bin|g' livewall-settings.desktop > $(DESTDIR)$(PREFIX)/share/applications/livewall-settings.desktop
endif

clean:
	rm -rf $(BUILD)

.PHONY: all install clean
