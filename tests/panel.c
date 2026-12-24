/* Exercise native panel geometry and pending binds during output withdrawal. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <wayland-client.h>
#include "test-panel-client.h"

static struct wl_compositor *compositor;
static struct swc_panel_manager *manager;
static uint32_t output_name, screen_name, width;
static bool output_removed, screen_removed;

static void
global(void *data, struct wl_registry *registry, uint32_t name,
       const char *interface, uint32_t version)
{
	(void)data;
	(void)version;
	if (!strcmp(interface, "wl_compositor"))
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 1);
	else if (!strcmp(interface, "swc_panel_manager"))
		manager = wl_registry_bind(registry, name, &swc_panel_manager_interface, 1);
	else if (!strcmp(interface, "wl_output") && !output_name)
		output_name = name;
	else if (!strcmp(interface, "swc_screen") && !screen_name)
		screen_name = name;
}

static void
global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
	(void)data;
	(void)registry;
	output_removed |= name == output_name;
	screen_removed |= name == screen_name;
}

static void
docked(void *data, struct swc_panel *panel, uint32_t length)
{
	(void)data;
	(void)panel;
	width = length;
}

static void
expect_command(const char *expected)
{
	char line[32];
	assert(fgets(line, sizeof line, stdin) && !strcmp(line, expected));
}

int
main(void)
{
	static const struct wl_registry_listener globals = { global, global_remove };
	static const struct swc_panel_listener panel_events = { docked };
	struct wl_display *display = wl_display_connect(NULL);
	assert(display);
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &globals, NULL);
	assert(wl_display_roundtrip(display) >= 0);
	assert(compositor && manager && output_name && screen_name);

	struct swc_screen *screen = wl_registry_bind(registry, screen_name, &swc_screen_interface, 1);
	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	struct swc_panel *panel = swc_panel_manager_create_panel(manager, surface);
	swc_panel_add_listener(panel, &panel_events, NULL);
	swc_panel_dock(panel, SWC_PANEL_EDGE_TOP, screen, 0);
	assert(wl_display_roundtrip(display) >= 0 && width == 960);
	puts("ready");
	fflush(stdout);

	expect_command("resize\n");
	assert(wl_display_roundtrip(display) >= 0 && width == 800);
	puts("resized");
	fflush(stdout);

	expect_command("remove\n");
	/* The server has withdrawn both globals, but this registry has yet to
	 * dispatch global_remove. In-flight binds remain valid until it does. */
	struct wl_output *output = wl_registry_bind(registry, output_name, &wl_output_interface, 3);
	struct swc_screen *pending_screen = wl_registry_bind(registry, screen_name, &swc_screen_interface, 1);
	assert(wl_display_roundtrip(display) >= 0 && output_removed && screen_removed);
	swc_panel_dock(panel, SWC_PANEL_EDGE_TOP, pending_screen, 0);
	wl_output_release(output);
	swc_screen_destroy(pending_screen);
	swc_screen_destroy(screen);
	swc_panel_destroy(panel);
	wl_surface_destroy(surface);
	swc_panel_manager_destroy(manager);
	wl_compositor_destroy(compositor);
	assert(wl_display_roundtrip(display) >= 0);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
	puts("removed");
	return 0;
}
