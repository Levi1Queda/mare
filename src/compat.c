#include "compat.h"
#include "libswc/compositor.h"
#include "libswc/internal.h"
#include "libswc/seat.h"
#include "libswc/keyboard.h"
#ifdef ENABLE_DRM
#include <stdio.h>
#include <stdlib.h>
#include <wld/drm.h>
#include <xf86drm.h>
#include "libswc/drm.h"
#endif

#ifndef HAVE_SWC_EXTENSIONS
/* Run after neuSWC raises the clicked window, before bindings and clients. */
static bool
compat_click(struct pointer_handler *handler, uint32_t time, struct button *button, uint32_t state)
{
	struct pointer *p = swc.seat->pointer;
	(void)handler;
	(void)time;
	(void)button;
	if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
		struct swc_window *w = swc_window_at(wl_fixed_to_int(p->x), wl_fixed_to_int(p->y));
		if (w)
			click(w);
	}
	return false;
}
#endif

bool
compat_can_restore_window_focus(void)
{
	if (!swc.seat)
		return false;
	struct compositor_view *view = swc.seat->keyboard->focus.view;
	return !view || view->window;
}

bool
compat_initialize(struct wl_display *display, struct wl_event_loop *loop,
                  const struct swc_manager *manager, struct pointer_handler *pointer)
{
#ifdef HAVE_SWC_EXTENSIONS
	static const struct swc_extensions extensions = {
		.output_bound = workspace_output_bound,
		.click = click, .swipe = swipe, .restore_focus = restore_focus, .fullscreen = fullscreen,
	};
	if (!swc_initialize_with_extensions(display, loop, manager, &extensions))
		return false;
	wl_list_insert(&swc.seat->pointer->handlers, &pointer->link);
#else
	static struct swc_manager upstream;
	upstream = *manager;
	upstream.restore_focus = restore_focus;
	upstream.fullscreen = fullscreen;
	if (!swc_initialize(display, loop, &upstream))
		return false;
	pointer->button = compat_click;
	wl_list_insert(&swc.compositor->pointer_handler->link, &pointer->link);
#endif
#ifdef ENABLE_DRM
	/* neuSWC only exposes its own DMA-BUF global with a hardware renderer. */
	if (wld_drm_is_dumb(swc.drm->context) && !getenv("MARE_DISABLE_DMABUF")) {
		char *node = drmGetRenderDeviceNameFromFd(swc.drm->fd);
		if (!node || !dmabuf_init(display, node))
			fputs("mare: DMA-BUF indisponível, usando wl_shm\n", stderr);
		free(node);
	}
#endif
	return true;
}
