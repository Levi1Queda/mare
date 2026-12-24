/* Real Wayland requests and Pixman copies, with a two-pixel GBM staging map. */
#define _GNU_SOURCE
#include <assert.h>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wld/pixman.h>
#include <wld/wld.h>
#include "src/mare.h"
#include "libswc/wayland_buffer.h"
#include "test-dmabuf-client.h"

static struct wl_display *server, *client;
static struct wl_client *peer;
static struct zwp_linux_dmabuf_v1 *factory;
static struct wl_buffer *created;
static unsigned devices, tables, tranches, done, failed, imports, maps, unmaps;
static bool supported, live;
static dev_t node;

struct gbm_device { int fd; };
struct gbm_bo { int fd; uint32_t pixels[2][4]; bool mapped; };
static struct gbm_device device;
static struct gbm_bo bo;

struct gbm_device *
gbm_create_device(int fd)
{
	struct stat st;
	assert(!live && fstat(fd, &st) == 0);
	node = st.st_rdev;
	device.fd = fd;
	live = true;
	return &device;
}

void
gbm_device_destroy(struct gbm_device *dev)
{
	assert(dev == &device && live && fcntl(device.fd, F_GETFD) >= 0);
	live = false;
}

int
gbm_device_get_format_modifier_plane_count(struct gbm_device *dev, uint32_t format, uint64_t mod)
{
	assert(dev == &device && live && mod == DRM_FORMAT_MOD_LINEAR);
	assert(format == DRM_FORMAT_ARGB8888 || format == DRM_FORMAT_XRGB8888);
	return supported;
}

struct gbm_bo *
gbm_bo_import(struct gbm_device *dev, uint32_t type, void *data, uint32_t usage)
{
	struct gbm_import_fd_modifier_data *info = data;
	assert(dev == &device && live && type == GBM_BO_IMPORT_FD_MODIFIER && usage == GBM_BO_USE_LINEAR);
	assert(info->width == 2 && info->height == 2 && info->num_fds == 1);
	assert(info->offsets[0] == 4 && info->strides[0] == 8 && info->modifier == DRM_FORMAT_MOD_LINEAR);
	++imports;
	if (info->format == DRM_FORMAT_XRGB8888)
		return NULL; /* Exercise the recoverable create.failed event. */
	assert(info->format == DRM_FORMAT_ARGB8888);
	bo.fd = dup(info->fds[0]);
	assert(bo.fd >= 0);
	return &bo;
}

uint32_t gbm_bo_get_width(struct gbm_bo *b) { assert(b == &bo); return 2; }
uint32_t gbm_bo_get_height(struct gbm_bo *b) { assert(b == &bo); return 2; }
uint32_t gbm_bo_get_format(struct gbm_bo *b) { assert(b == &bo); return DRM_FORMAT_ARGB8888; }
uint32_t gbm_bo_get_stride(struct gbm_bo *b) { assert(b == &bo); return 8; }

void *
gbm_bo_map(struct gbm_bo *b, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
           uint32_t flags, uint32_t *pitch, void **transfer)
{
	assert(b == &bo && !b->mapped && !x && !y && w == 2 && h == 2);
	assert(flags == GBM_BO_TRANSFER_READ && !*transfer);
	b->mapped = true;
	++maps;
	for (int i = 0; i < 2; ++i)
		assert(pread(b->fd, b->pixels[i], 8, 4 + i * 8) == 8);
	*pitch = sizeof b->pixels[0]; /* Intentionally different from the source. */
	*transfer = b;
	return b->pixels;
}

void
gbm_bo_unmap(struct gbm_bo *b, void *transfer)
{
	assert(b == &bo && b->mapped && transfer == b);
	b->mapped = false;
	++unmaps;
}

void
gbm_bo_destroy(struct gbm_bo *b)
{
	assert(b == &bo && !b->mapped && close(b->fd) == 0);
	b->fd = -1;
}

/* Both ends of this private connection run on the same thread. */
static void
roundtrip(void)
{
	struct wl_callback *cb = wl_display_sync(client);
	assert(cb && wl_display_flush(client) >= 0);
	assert(wl_event_loop_dispatch(wl_display_get_event_loop(server), 0) == 0);
	wl_display_flush_clients(server);
	assert(wl_display_dispatch(client) >= 0);
	wl_callback_destroy(cb);
}

static void
global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
	(void)data;
	assert(!strcmp(interface, "zwp_linux_dmabuf_v1") && version == 4 && !factory);
	factory = wl_registry_bind(registry, name, &zwp_linux_dmabuf_v1_interface, 4);
}

typedef struct zwp_linux_dmabuf_feedback_v1 feedback;

static void
table(void *data, feedback *f, int fd, uint32_t size)
{
	(void)data;
	(void)f;
	struct { uint32_t format, pad; uint64_t modifier; } entries[2];
	assert(size == sizeof entries && pread(fd, entries, size, 0) == size);
	assert((fcntl(fd, F_GET_SEALS) & F_SEAL_WRITE) && entries[0].format == DRM_FORMAT_XRGB8888 &&
	       entries[1].format == DRM_FORMAT_ARGB8888 && !entries[0].modifier && !entries[1].modifier);
	close(fd);
	++tables;
}

static void
check_device(void *data, feedback *f, struct wl_array *bytes)
{
	(void)data;
	(void)f;
	assert(bytes->size == sizeof node && !memcmp(bytes->data, &node, sizeof node));
	++devices;
}

static void
formats(void *data, feedback *f, struct wl_array *indices)
{
	(void)data;
	(void)f;
	uint16_t expected[] = { 0, 1 };
	assert(indices->size == sizeof expected && !memcmp(indices->data, expected, sizeof expected));
	++tranches;
}

static void
flags(void *data, feedback *f, uint32_t value)
{
	(void)data;
	(void)f;
	assert(!value);
}

static void
complete(void *data, feedback *f)
{
	(void)data;
	(void)f;
	assert(devices == 2 && tables == 1 && tranches == 1);
	++done;
}

typedef struct zwp_linux_buffer_params_v1 params;

static void
on_created(void *data, params *p, struct wl_buffer *buffer)
{
	(void)data;
	(void)p;
	assert(!created);
	created = buffer;
}

static void
on_failed(void *data, params *p)
{
	(void)data;
	(void)p;
	++failed;
}

static params *
plane(int fd, uint32_t stride)
{
	static const struct zwp_linux_buffer_params_v1_listener listener = { on_created, on_failed };
	params *p = zwp_linux_dmabuf_v1_create_params(factory);
	zwp_linux_buffer_params_v1_add_listener(p, &listener, NULL);
	zwp_linux_buffer_params_v1_add(p, fd, 0, 4, stride, 0, DRM_FORMAT_MOD_LINEAR);
	return p;
}

static void
test_import(int fd, bool immediate)
{
	params *p = plane(fd, 8);
	if (immediate)
		created = zwp_linux_buffer_params_v1_create_immed(p, 2, 2, DRM_FORMAT_ARGB8888, 0);
	else
		zwp_linux_buffer_params_v1_create(p, 2, 2, DRM_FORMAT_ARGB8888, 0);
	roundtrip();
	assert(created);
	zwp_linux_buffer_params_v1_destroy(p);
	struct wl_resource *r = wl_client_get_object(peer, wl_proxy_get_id((struct wl_proxy *)created));
	struct wld_buffer *source = wayland_buffer_get(r);
	struct wld_renderer *renderer = wld_create_renderer(wld_pixman_context);
	struct wld_buffer *target = wld_create_buffer(wld_pixman_context, 2, 2, WLD_FORMAT_XRGB8888, 0);
	assert(source && renderer && target && wld_map(target));
	assert(wld_capabilities(renderer, source) == WLD_CAPABILITY_READ);
	assert(!wld_set_target_buffer(renderer, source) && wld_set_target_buffer(renderer, target));
	wld_buffer_reference(source);
	wl_buffer_destroy(created);
	created = NULL;
	roundtrip();

	/* Like a retained view, the WLD reference alone keeps the BO alive.
	 * Reusing an earlier staging image would leave the second frame red. */
	pixman_region32_t all;
	pixman_region32_init_rect(&all, 0, 0, 2, 2);
	for (int i = 0; i < 2; ++i) {
		uint32_t color = i ? 0xff00ff00 : 0xffff0000;
		assert(pwrite(fd, &color, 4, 16) == 4);
		wld_copy_region(renderer, source, 0, 0, &all);
		assert(!bo.mapped && ((uint32_t *)target->map)[3] == color);
	}
	uint32_t red = 0x80800000;
	assert(pwrite(fd, &red, 4, 16) == 4);
	wld_blend_region(renderer, source, 0, 0, &all);
	assert(!bo.mapped && (((uint32_t *)target->map)[3] & 0xffffff) == 0x807f00);
	pixman_region32_fini(&all);
	assert(wld_set_target_buffer(renderer, NULL));
	wld_unmap(target);
	wld_destroy_renderer(renderer);
	wld_buffer_unreference(target);
	wld_buffer_unreference(source);
	assert(bo.fd == -1 && maps == unmaps);
}

int
main(void)
{
	static const struct wl_registry_listener registry_events = { .global = global };
	static const struct zwp_linux_dmabuf_feedback_v1_listener feedback_events = {
		.format_table = table, .main_device = check_device, .tranche_target_device = check_device,
		.tranche_formats = formats, .tranche_flags = flags, .tranche_done = complete, .done = complete,
	};
	int sockets[2];
	assert(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0);
	server = wl_display_create();
	assert(server && !dmabuf_init(server, "/dev/null") && !live);
	supported = true;
	assert(dmabuf_init(server, "/dev/null"));
	peer = wl_client_create(server, sockets[0]);
	client = wl_display_connect_to_fd(sockets[1]);
	assert(peer && client);
	struct wl_registry *registry = wl_display_get_registry(client);
	wl_registry_add_listener(registry, &registry_events, NULL);
	roundtrip();
	assert(factory);
	feedback *f = zwp_linux_dmabuf_v1_get_default_feedback(factory);
	zwp_linux_dmabuf_feedback_v1_add_listener(f, &feedback_events, NULL);
	roundtrip();
	assert(done == 2);
	zwp_linux_dmabuf_feedback_v1_destroy(f);

	int fd = memfd_create("test-plane", MFD_CLOEXEC);
	assert(fd >= 0 && ftruncate(fd, 20) == 0);
	const struct { uint32_t stride, flags; } rejected[] = {
		{ 4, 0 }, /* Short row. */
		{ 12, 0 }, /* Last row past the end of the buffer. */
		{ 8, ZWP_LINUX_BUFFER_PARAMS_V1_FLAGS_Y_INVERT },
		{ 8, 0 }, /* Simulated GBM import failure. */
	};
	for (size_t i = 0; i < LEN(rejected); ++i) {
		params *p = plane(fd, rejected[i].stride);
		zwp_linux_buffer_params_v1_create(p, 2, 2, DRM_FORMAT_XRGB8888, rejected[i].flags);
		roundtrip();
		zwp_linux_buffer_params_v1_destroy(p);
	}
	assert(failed == LEN(rejected) && imports == 1 && !created);
	test_import(fd, false);
	test_import(fd, true);
	assert(imports == 3 && maps == 6 && unmaps == 6);
	close(fd);
	zwp_linux_dmabuf_v1_destroy(factory);
	wl_registry_destroy(registry);
	roundtrip();
	wl_display_disconnect(client);
	wl_display_destroy_clients(server);
	wl_display_destroy(server);
	assert(!live && fcntl(device.fd, F_GETFD) < 0);
	puts("OK — DMA-BUF feedback, failed imports, buffer reuse and staged Pixman reads");
}
