# Loaded after the respective Makefile for each profile binary.
$(out)/mare: $(COMMON) src/seat.c $(DRM) $(rice)/config/layout.h $(rice)/profile.mk
	$(CC) -I"$(rice)" $(CPPFLAGS) $(CFLAGS) $(INCS) $(SEAT_FLAGS) -DENABLE_DRM $(shell pkg-config --cflags $(PKGS) libseat) \
		-o "$@" $(SOURCES) src/seat.c $(DRM) $(LDFLAGS) $(LIBS) $(shell pkg-config --libs libseat)

$(out)/sweetbar: $(SRC) $(PROTO) $(filter-out config.h,$(HEADERS)) $(rice)/config.h $(rice)/profile.mk
	$(CC) -I"$(rice)" $(CPPFLAGS) $(CFLAGS) $(INCS) -o "$@" $(SRC) $(PROTO) $(LDFLAGS) $(LIBS)
