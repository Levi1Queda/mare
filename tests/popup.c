/* Exercise XDG popup placement and client requests on an XDG toplevel. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "test-xdg-client.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;

struct configure {
	int32_t width, height;
	unsigned received;
	bool fullscreen;
};

static void
ping(void *data, struct xdg_wm_base *base, uint32_t serial)
{
	(void)data;
	xdg_wm_base_pong(base, serial);
}

static void
global(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
       uint32_t version)
{
	static const struct xdg_wm_base_listener events = { .ping = ping };
	(void)data;
	(void)version;
	if (!strcmp(interface, "wl_compositor"))
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 1);
	else if (!strcmp(interface, "wl_shm"))
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	else if (!strcmp(interface, "xdg_wm_base")) {
		wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(wm_base, &events, NULL);
	}
}

static void
global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
	(void)data;
	(void)registry;
	(void)name;
}

static void
surface_configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
	struct configure *state = data;
	xdg_surface_ack_configure(surface, serial);
	++state->received;
}

static void
toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width,
                   int32_t height, struct wl_array *states)
{
	struct configure *state = data;
	(void)toplevel;
	uint32_t *value;
	state->fullscreen = false;
	wl_array_for_each(value, states)
		if (*value == XDG_TOPLEVEL_STATE_FULLSCREEN)
			state->fullscreen = true;
	if (width > 0 && height > 0) {
		state->width = width;
		state->height = height;
	}
}

static void
popup_configure(void *data, struct xdg_popup *popup, int32_t x, int32_t y,
                int32_t width, int32_t height)
{
	struct configure *state = data;
	(void)popup;
	(void)x;
	(void)y;
	assert(width > 0 && height > 0);
	state->width = width;
	state->height = height;
}

static struct wl_buffer *
paint(struct wl_surface *surface, struct configure state, uint32_t color)
{
	int stride = state.width * 4;
	int size = stride * state.height;
	int fd = memfd_create("mare-test-popup", MFD_CLOEXEC);
	assert(fd >= 0 && ftruncate(fd, size) == 0);
	uint32_t *pixels = mmap(NULL, size, PROT_WRITE, MAP_SHARED, fd, 0);
	assert(pixels != MAP_FAILED);
	for (int i = 0; i < size / 4; ++i)
		pixels[i] = color;
	munmap(pixels, size);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
	    pool, 0, state.width, state.height, stride, WL_SHM_FORMAT_XRGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage(surface, 0, 0, state.width, state.height);
	wl_surface_commit(surface);
	return buffer;
}

static void
test_requests(struct wl_display *display, struct wl_surface *window,
              struct xdg_toplevel *toplevel, struct configure *state)
{
	assert(wl_display_roundtrip(display) >= 0 && state->width == 478);
	unsigned before = state->received;
	xdg_toplevel_set_min_size(toplevel, 640, 0);
	assert(wl_display_roundtrip(display) >= 0 && state->received == before);
	wl_surface_commit(window);
	assert(wl_display_roundtrip(display) >= 0 && state->width == 640);
	struct wl_buffer *wider = paint(window, *state, 0xffff0000);

	xdg_toplevel_set_fullscreen(toplevel, NULL);
	assert(wl_display_roundtrip(display) >= 0 && state->fullscreen &&
	       state->width == 960 && state->height == 540);
	struct wl_buffer *full = paint(window, *state, 0xffff0000);
	before = state->received;
	xdg_toplevel_set_fullscreen(toplevel, NULL);
	assert(wl_display_roundtrip(display) >= 0 && state->fullscreen &&
	       state->received > before);

	xdg_toplevel_unset_fullscreen(toplevel);
	assert(wl_display_roundtrip(display) >= 0 && !state->fullscreen && state->width == 640);
	xdg_toplevel_set_min_size(toplevel, 0, 0);
	wl_surface_commit(window);
	assert(wl_display_roundtrip(display) >= 0 && state->width == 478);
	wl_buffer_destroy(full);
	wl_buffer_destroy(wider);
}

int
main(int argc, char **argv)
{
	static const struct wl_registry_listener globals = { global, global_remove };
	static const struct xdg_surface_listener surface_events = { .configure = surface_configure };
	static const struct xdg_toplevel_listener toplevel_events = { .configure = toplevel_configure };
	static const struct xdg_popup_listener popup_events = { .configure = popup_configure };
	assert(argc == 1 || (argc == 2 && !strcmp(argv[1], "requests")));
	struct configure window_state = { .width = 480, .height = 540 }, popup_state = {0};
	struct wl_display *display = wl_display_connect(NULL);
	assert(display);
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &globals, NULL);
	assert(wl_display_roundtrip(display) >= 0 && compositor && shm && wm_base);

	struct wl_surface *window = wl_compositor_create_surface(compositor);
	struct xdg_surface *window_shell = xdg_wm_base_get_xdg_surface(wm_base, window);
	xdg_surface_add_listener(window_shell, &surface_events, &window_state);
	struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(window_shell);
	xdg_toplevel_add_listener(toplevel, &toplevel_events, &window_state);
	xdg_toplevel_set_app_id(toplevel, "popup-review");
	wl_surface_commit(window);
	while (!window_state.received)
		assert(wl_display_dispatch(display) >= 0);
	struct wl_buffer *initial = paint(window, window_state, 0xffff0000);
	if (argc == 2) {
		test_requests(display, window, toplevel, &window_state);
		goto done;
	}

	/* The headless harness maximizes the window after it first maps. */
	while (window_state.width < 900)
		assert(wl_display_dispatch(display) >= 0);
	struct wl_buffer *maximized = paint(window, window_state, 0xffff0000);
	struct xdg_positioner *positioner = xdg_wm_base_create_positioner(wm_base);
	xdg_positioner_set_size(positioner, 180, 120);
	xdg_positioner_set_anchor_rect(positioner, window_state.width - 1,
	                               window_state.height / 2, 1, 1);
	xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_RIGHT);
	xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_RIGHT);
	xdg_positioner_set_constraint_adjustment(positioner, XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X);

	struct wl_surface *menu = wl_compositor_create_surface(compositor);
	struct xdg_surface *menu_shell = xdg_wm_base_get_xdg_surface(wm_base, menu);
	xdg_surface_add_listener(menu_shell, &surface_events, &popup_state);
	struct xdg_popup *popup = xdg_surface_get_popup(menu_shell, window_shell, positioner);
	xdg_popup_add_listener(popup, &popup_events, &popup_state);
	xdg_positioner_destroy(positioner);
	wl_surface_commit(menu);
	while (!popup_state.received)
		assert(wl_display_dispatch(display) >= 0);
	struct wl_buffer *green = paint(menu, popup_state, 0xff00ff00);

	while (wl_display_dispatch(display) >= 0)
		;

	wl_buffer_destroy(green);
	xdg_popup_destroy(popup);
	xdg_surface_destroy(menu_shell);
	wl_surface_destroy(menu);
	wl_buffer_destroy(maximized);
done:
	wl_buffer_destroy(initial);
	xdg_toplevel_destroy(toplevel);
	xdg_surface_destroy(window_shell);
	wl_surface_destroy(window);
	xdg_wm_base_destroy(wm_base);
	wl_shm_destroy(shm);
	wl_compositor_destroy(compositor);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
}
