/* A mapped layer that retains its buffer while outputs come and go. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "test-layer-client.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct zwlr_layer_shell_v1 *shell;
static struct wl_output *first_output, *second_output;
static unsigned outputs;
static bool configured;
static int32_t scale;

static int
output_event(const void *implementation, void *target, uint32_t opcode,
             const struct wl_message *message, union wl_argument *arguments)
{
	(void)implementation;
	(void)target;
	(void)opcode;
	if (!strcmp(message->name, "scale"))
		scale = arguments[0].i;
	return 0;
}

static void
global(void *data, struct wl_registry *registry, uint32_t name, const char *interface,
       uint32_t version)
{
	(void)data;
	(void)version;
	if (!strcmp(interface, "wl_compositor"))
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 1);
	else if (!strcmp(interface, "wl_shm"))
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	else if (!strcmp(interface, "zwlr_layer_shell_v1"))
		shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 1);
	else if (!strcmp(interface, "wl_output")) {
		if (++outputs == 1) {
			assert(version >= 2);
			first_output = wl_registry_bind(registry, name, &wl_output_interface, 2);
			assert(wl_proxy_add_dispatcher((struct wl_proxy *)first_output,
			                              output_event, NULL, NULL) == 0);
		} else if (outputs == 2) {
			second_output = wl_registry_bind(registry, name, &wl_output_interface, 1);
		}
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
configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial,
          uint32_t width, uint32_t height)
{
	(void)data;
	(void)width;
	(void)height;
	zwlr_layer_surface_v1_ack_configure(layer, serial);
	configured = true;
}

static void
closed(void *data, struct zwlr_layer_surface_v1 *layer)
{
	(void)data;
	(void)layer;
	assert(!"test layer closed during hotplug");
}

int
main(int argc, char **argv)
{
	static const struct wl_registry_listener globals = { global, global_remove };
	static const struct zwlr_layer_surface_v1_listener events = { configure, closed };
	enum { Width = 128, Height = 64, Stride = Width * 4, Size = Stride * Height };

	assert(argc == 2);
	bool automatic = !strcmp(argv[1], "automatic");
	assert(automatic || !strcmp(argv[1], "second"));
	struct wl_display *display = wl_display_connect(NULL);
	assert(display);
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &globals, NULL);
	assert(wl_display_roundtrip(display) >= 0);
	assert(compositor && shm && shell && (automatic || second_output));

	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	struct zwlr_layer_surface_v1 *layer = zwlr_layer_shell_v1_get_layer_surface(
	    shell, surface, automatic ? NULL : second_output,
	    ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "mare-test");
	zwlr_layer_surface_v1_add_listener(layer, &events, NULL);
	zwlr_layer_surface_v1_set_size(layer, Width, Height);
	zwlr_layer_surface_v1_set_keyboard_interactivity(
	    layer, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
	wl_surface_commit(surface);
	assert(wl_display_roundtrip(display) >= 0 && configured && scale == 1);

	int fd = memfd_create("mare-test-layer", MFD_CLOEXEC);
	assert(fd >= 0 && ftruncate(fd, Size) == 0);
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, Size);
	struct wl_buffer *buffer = wl_shm_pool_create_buffer(
	    pool, 0, Width, Height, Stride, WL_SHM_FORMAT_XRGB8888);
	wl_shm_pool_destroy(pool);
	close(fd);
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage(surface, 0, 0, Width, Height);
	wl_surface_commit(surface);

	while (wl_display_dispatch(display) >= 0)
		;
	wl_buffer_destroy(buffer);
	zwlr_layer_surface_v1_destroy(layer);
	wl_surface_destroy(surface);
	wl_output_destroy(first_output);
	if (second_output)
		wl_output_destroy(second_output);
	zwlr_layer_shell_v1_destroy(shell);
	wl_shm_destroy(shm);
	wl_compositor_destroy(compositor);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
}
