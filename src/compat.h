#ifndef MARE_COMPAT_H
#define MARE_COMPAT_H

#include "mare.h"
#include "libswc/pointer.h"

bool compat_initialize(struct wl_display *display, struct wl_event_loop *loop,
                       const struct swc_manager *manager, struct pointer_handler *pointer);
bool compat_can_restore_window_focus(void);
void compat_release_buttons(void);

#endif
