# Read after the project's Makefile. Use local headers only for these targets.
$(out)/mare: $(COMMON) src/seat.c $(DRM) $(rice)/config/layout.h $(rice)/profile.mk
	$(CC) -I$(rice) $(CPPFLAGS) $(CFLAGS) $(INCS) $(SEAT_FLAGS) -DENABLE_DRM $(shell pkg-config --cflags $(PKGS) libseat) \
		-o $@ $(SOURCES) src/seat.c $(DRM) $(LDFLAGS) $(LIBS) $(shell pkg-config --libs libseat)

# Older releases use the text title.
$(out)/sweetbar: CPPFLAGS += $(shell grep -q menu_icon src/bar.h && echo -DHAVE_MENU_ICON)
$(out)/sweetbar: $(SRC) $(PROTO) $(filter-out config.h,$(HEADERS)) $(rice)/config.h $(rice)/profile.mk
	$(CC) -I$(rice) $(CPPFLAGS) $(CFLAGS) $(INCS) -o $@ $(SRC) $(PROTO) $(LDFLAGS) $(LIBS)
