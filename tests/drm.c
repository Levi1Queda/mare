/* Exercise the fork's real connector scan and primary planes without a GPU.
 * libdrm owns the returned objects and frees their arrays after each scan. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <wld/pixman.h>
#include <wld/wld.h>
#include "libswc/bindings.h"
#include "libswc/compositor.h"
#include "libswc/drm.h"
#include "libswc/internal.h"
#include "libswc/plane.h"
#include "libswc/pointer.h"
#include "libswc/screen.h"
#include "libswc/seat.h"

static unsigned connected, added, removed;
static bool query_failed, restored, removing_batch;
static bool unknown, no_modes, fail_current, fail_encoder, fail_plane;
static uint32_t fail_disable, fail_modeset;
static uint32_t encoder_masks[] = {3, 3}, plane_masks[] = {3, 3};
static uint32_t framebuffers[] = {50, 0};
static unsigned plane_queries, connector_queries;
static uint32_t query_failure_id = 21;
static unsigned physical_width, extra_modes;
static uintptr_t submitted;
static drmModeModeInfo mode = {
	.type = DRM_MODE_TYPE_PREFERRED, .hdisplay = 960, .vdisplay = 540, .vrefresh = 60,
};

/* Use real pixman surfaces. Give each size a distinct simulated KMS ID. */
bool __real_wld_export(struct wld_buffer *, uint32_t, union wld_object *);

bool
__wrap_wld_export(struct wld_buffer *buffer, uint32_t type, union wld_object *object)
{
	if (type != 0xff000000u)
		return __real_wld_export(buffer, type, object);
	object->u32 = buffer->width + 1000;
	return true;
}

static uint32_t *
ids(uint32_t first)
{
	uint32_t *array = malloc(2 * sizeof *array);
	assert(array);
	array[0] = first;
	array[1] = first + 1;
	return array;
}

drmModeRes *
drmModeGetResources(int fd)
{
	assert(fd == -1);
	drmModeRes *r = calloc(1, sizeof *r);
	r->count_crtcs = r->count_connectors = 2;
	r->crtcs = ids(10);
	r->connectors = ids(20);
	return r;
}

drmModePlaneRes *
drmModeGetPlaneResources(int fd)
{
	assert(fd == -1);
	++plane_queries;
	drmModePlaneRes *r = calloc(1, sizeof *r);
	r->count_planes = 2;
	r->planes = ids(30);
	return r;
}

struct plane *
plane_new(uint32_t id)
{
	if (fail_plane)
		return NULL;
	struct plane *p = calloc(1, sizeof *p);
	p->id = id;
	p->type = DRM_PLANE_TYPE_CURSOR;
	p->possible_crtcs = plane_masks[id - 30];
	return p;
}

void plane_destroy(struct plane *p) { free(p); }

drmModeCrtc *
drmModeGetCrtc(int fd, uint32_t id)
{
	assert(fd == -1);
	drmModeCrtc *crtc = calloc(1, sizeof *crtc);
	crtc->crtc_id = id;
	assert(id == 10 || id == 11);
	crtc->buffer_id = framebuffers[id - 10];
	crtc->mode_valid = crtc->buffer_id != 0;
	return crtc;
}

drmModeEncoder *
drmModeGetEncoder(int fd, uint32_t id)
{
	assert(fd == -1 && (id == 40 || id == 41));
	if (fail_encoder)
		return NULL;
	drmModeEncoder *encoder = calloc(1, sizeof *encoder);
	encoder->possible_crtcs = encoder_masks[id - 40];
	encoder->crtc_id = 10;
	return encoder;
}

/* CRTC 10 was originally driving connector 21, not the new assignment 20. */
drmModeConnector *
drmModeGetConnectorCurrent(int fd, uint32_t id)
{
	assert(fd == -1);
	if (fail_current && id == 21)
		return NULL;
	drmModeConnector *c = calloc(1, sizeof *c);
	c->encoder_id = id == 21 ? 40 : 0;
	return c;
}

int
drmModeSetCrtc(int fd, uint32_t crtc, uint32_t fb, uint32_t x, uint32_t y,
               uint32_t *connectors, int count, drmModeModeInfo *saved)
{
	assert(fd == -1 && (crtc == 10 || crtc == 11) && !x && !y);
	uint32_t *fail = saved ? &fail_modeset : &fail_disable;
	if (*fail == crtc) {
		*fail = 0;
		errno = EIO;
		return -1;
	}
	if (fb == 50) {
		assert(crtc == 10 && saved && count == 1 && connectors[0] == 21);
		restored = true;
	} else if (saved) {
		assert(count == 1 && connectors);
		if (!fb)
			fb = 100; /* Initial modeset without a rendered frame. */
		else
			assert(fb == 1000u + saved->hdisplay);
	} else {
		assert(!fb && !count && !connectors);
	}
	framebuffers[crtc - 10] = fb;
	return 0;
}

drmModeConnector *
drmModeGetConnector(int fd, uint32_t id)
{
	assert(fd == -1 && (id == 20 || id == 21));
	++connector_queries;
	if (query_failed && id == query_failure_id)
		return NULL;
	drmModeConnector *c = calloc(1, sizeof *c);
	c->connector_id = id;
	c->connector_type = DRM_MODE_CONNECTOR_HDMIA;
	c->connector_type_id = id - 19;
	c->connection = DRM_MODE_DISCONNECTED;
	if (connected & (1u << (id - 20))) {
		c->connection = unknown ? DRM_MODE_UNKNOWNCONNECTION : DRM_MODE_CONNECTED;
		if (no_modes)
			return c;
		c->encoders = ids(id + 20);
		c->count_encoders = 1;
		c->mmWidth = physical_width;
		c->count_modes = 1 + extra_modes;
		c->modes = calloc(c->count_modes, sizeof mode);
		*c->modes = mode;
		if (extra_modes)
			c->modes[1] = (drmModeModeInfo){ .hdisplay = 640, .vdisplay = 480 };
	}
	return c;
}

int
drmModePageFlip(int fd, uint32_t crtc, uint32_t fb, uint32_t flags, void *data)
{
	assert(fd == -1 && (crtc == 10 || crtc == 11) && flags == DRM_MODE_PAGE_FLIP_EVENT);
	assert(!fb || fb == 1000u + mode.hdisplay);
	submitted = (uintptr_t)data;
	return 0;
}

static void
destroy(void *data)
{
	(void)data;
	if (removing_batch) {
		struct screen *screen;
		wl_list_for_each(screen, &swc.screens, link)
			assert(screen->removing);
	}
	++removed;
}

static void
add(struct swc_screen *screen)
{
	static const struct swc_screen_handler handler = { .destroy = destroy };
	swc_screen_set_handler(screen, &handler, NULL);
	++added;
}

static struct screen *
scan(unsigned mask, int count)
{
	struct screen *s;
	connected = mask;
	assert(drm_create_screens(&swc.screens));
	assert(wl_list_length(&swc.screens) == count);
	return count ? wl_container_of(swc.screens.next, s, link) : NULL;
}

static uintptr_t
submit(struct screen *s)
{
	struct primary_plane *plane = &s->planes.primary;
	plane->need_modeset = false;
	assert(view_attach(&plane->view, NULL) == 0);
	assert(submitted && submitted == plane->flip_id);
	return submitted;
}

/* Hold one flip in the kernel while the other output drains its queue.
 * New damage must start another frame on the free output immediately. */
static void
independent_flips(struct screen *slow, struct screen *fast)
{
	struct primary_plane *a = &slow->planes.primary, *b = &fast->planes.primary;
	compositor_damage_all();
	wl_event_loop_dispatch_idle(swc.event_loop);
	uintptr_t held = a->flip_id, first = b->flip_id;
	assert(held && first && held != first);

	compositor_damage_all();
	wl_event_loop_dispatch_idle(swc.event_loop);
	assert(a->flip_id == held && b->flip_id == first);
	primary_plane_page_flip(first, 10);
	assert(b->flip_id && b->flip_id != first);
	primary_plane_page_flip(b->flip_id, 20);
	assert(!b->flip_id && a->flip_id == held);

	compositor_damage_all();
	wl_event_loop_dispatch_idle(swc.event_loop);
	assert(b->flip_id && a->flip_id == held);
	primary_plane_page_flip(b->flip_id, 30);
	primary_plane_page_flip(held, 40);
	assert(a->flip_id && a->flip_id != held && !b->flip_id);
	primary_plane_page_flip(a->flip_id, 50);
	assert(!a->flip_id && !b->flip_id);
}

static void
resume_with_pending_flip(struct screen *screen)
{
	struct primary_plane *plane = &screen->planes.primary;
	compositor_damage_all();
	wl_event_loop_dispatch_idle(swc.event_loop);
	uintptr_t stale = plane->flip_id;
	assert(stale);
	struct wld_buffer *pending = plane->view.buffer;

	/* The kernel does not need to deliver the old flip before the new modeset. */
	swc_deactivate();
	assert(!plane->flip_id && plane->view.buffer == pending);
	swc_activate();
	drm_schedule_rescan();
	wl_event_loop_dispatch_idle(swc.event_loop);
	assert(!plane->need_modeset && plane->view.buffer != pending);

	compositor_damage_all();
	wl_event_loop_dispatch_idle(swc.event_loop);
	uintptr_t fresh = plane->flip_id;
	assert(fresh && fresh != stale);
	primary_plane_page_flip(stale, 60);
	assert(plane->flip_id == fresh);
	primary_plane_page_flip(fresh, 70);
	assert(!plane->flip_id);
}

void
__wrap_pointer_set_region(struct pointer *pointer, pixman_region32_t *region)
{
	(void)pointer;
	(void)region;
}

int
main(void)
{
	static const struct swc_manager manager = { .new_screen = add };
	swc.display = wl_display_create();
	assert(swc.display);
	swc.event_loop = wl_display_get_event_loop(swc.display);
	swc.manager = &manager;
	swc.drm->fd = -1;
	wl_signal_init(&swc.event_signal);
	wl_list_init(&swc.screens);
	/* A partial snapshot must never be cached for restoration on exit. */
	fail_current = true;
	assert(!drm_save_crtc(10));
	fail_current = false;
	fail_encoder = true;
	assert(!drm_save_crtc(10));
	fail_encoder = false;
	scan(0, 0);
	/* A monitor can finish link training without a second udev event. */
	swc.active = true;
	connected = 3;
	no_modes = true;
	drm_schedule_rescan();
	wl_event_loop_dispatch_idle(swc.event_loop);
	assert(!added);
	/* Encoder and cursor plane queries can also fail while probing settles. */
	no_modes = false;
	fail_encoder = true;
	assert(wl_event_loop_dispatch(swc.event_loop, 1500) == 0);
	assert(!added);
	fail_encoder = false;
	fail_plane = true;
	assert(wl_event_loop_dispatch(swc.event_loop, 1500) == 0);
	assert(!added);
	fail_plane = false;
	assert(wl_event_loop_dispatch(swc.event_loop, 1500) == 0);
	assert(added == 2);
	swc.active = false;
	struct screen *a = scan(3, 2);
	uintptr_t old = submit(a);
	struct screen *b = scan(2, 1);
	assert(b->base.geometry.x == 0 && b->crtc == 11);
	unsigned probes = plane_queries;
	unsigned queries = connector_queries;
	assert(scan(2, 1) == b && plane_queries == probes);
	assert(connector_queries == queries + 2);
	query_failed = true;
	assert(scan(2, 1) == b && removed == 1);
	query_failed = false;
	unknown = true;
	assert(scan(2, 1) == b && removed == 1);
	unknown = false;
	no_modes = true;
	assert(scan(2, 1) == b && removed == 1);
	no_modes = false;
	assert(scan(3, 2) == b);
	a = wl_container_of(swc.screens.prev, a, link);
	assert(a->planes.cursor->id != b->planes.cursor->id);
	assert(a->base.geometry.x == 960 && a->id != b->id);
	uintptr_t fresh = submit(a);
	primary_plane_page_flip(old, 1);
	assert(a->planes.primary.flip_id == fresh);
	primary_plane_page_flip(fresh, 2);
	assert(!a->planes.primary.flip_id);

	/* A mode update keeps both screens, refreshes geometry and retires old flips. */
	fresh = submit(a);
	probes = plane_queries;
	queries = connector_queries;
	mode.hdisplay = 800;
	assert(scan(3, 2) == b && added == 3 && removed == 1);
	assert(a->base.geometry.width == 800 && a->base.geometry.x == 800);
	assert(b->base.geometry.width == 800 && b->base.geometry.x == 0);
	assert(plane_queries == probes && connector_queries == queries + 2);
	assert(!a->planes.primary.flip_id && a->planes.primary.need_modeset);
	uintptr_t after_resize = submit(a);
	primary_plane_page_flip(fresh, 3);
	assert(a->planes.primary.flip_id == after_resize);
	primary_plane_page_flip(after_resize, 4);
	mode.clock++;
	assert(scan(1, 1) == a && a->base.geometry.x == 0);
	assert(a->planes.primary.mode.info.clock == mode.clock);
	physical_width = 500;
	assert(scan(1, 1) == a && added == 3 && removed == 2);
	extra_modes = 1;
	assert(scan(1, 1) == a && added == 3 && a->base.geometry.width == 800);

	/* B needs CRTC 10. A can use 11 and keeps its logical screen. */
	encoder_masks[1] = plane_masks[1] = 1;
	query_failure_id = 20;
	query_failed = true;
	assert(scan(3, 1) == a && a->crtc == 10);
	query_failed = false;
	assert(scan(3, 2) == a && a->crtc == 11);
	b = wl_container_of(swc.screens.prev, b, link);
	assert(b->crtc == 10 && a->planes.cursor->id != b->planes.cursor->id);

	/* Model CRTC state across a modeset, disconnect and reuse. */
	static struct pointer pointer;
	static struct swc_seat seat = { .pointer = &pointer };
	wl_list_init(&pointer.cursor.view.handlers);
	swc.backend = &swc.drm->backend;
	swc.backend->context = wld_pixman_create_context();
	swc.backend->renderer = wld_create_renderer(swc.backend->context);
	assert(swc.backend->renderer && bindings_initialize() && compositor_initialize());
	swc.active = true;
	swc.seat = &seat;
	assert(view_attach(&b->planes.primary.view, NULL) == 0 && framebuffers[0] == 100);
	unsigned before = removed;
	fail_disable = 10;
	connected = 1;
	assert(!drm_create_screens(&swc.screens));
	assert(!fail_disable && removed == before && framebuffers[0] == 100);
	assert(b->planes.primary.configured && b->planes.primary.frame_idle);
	assert(scan(1, 1) == a && !framebuffers[0]);

	/* A rejected modeset must not register a phantom output. */
	connected = 3;
	fail_modeset = 10;
	before = added;
	assert(!drm_create_screens(&swc.screens));
	assert(!fail_modeset && added == before && !framebuffers[0]);
	assert(scan(3, 2) == a);
	b = wl_container_of(swc.screens.prev, b, link);
	assert(b->crtc == 10 && framebuffers[0] == 1800);
	assert(compositor_get_buffer(b)->width == 800);

	/* CRTC 11 changes first. Fail the second operation and roll back both
	 * routing and scanout before the manager observes any geometry change. */
	mode.hdisplay = 720;
	assert(scan(3, 2) == a && framebuffers[0] == 1720 && framebuffers[1] == 1720);
	struct wld_buffer *old_a = compositor_get_buffer(a), *old_b = compositor_get_buffer(b);
	mode.hdisplay = 640;
	fail_disable = 10;
	assert(!drm_create_screens(&swc.screens));
	assert(!fail_disable && framebuffers[0] == 1720 && framebuffers[1] == 1720);
	fail_modeset = 10;
	assert(!drm_create_screens(&swc.screens));
	assert(!fail_modeset && framebuffers[0] == 1720 && framebuffers[1] == 1720);
	assert(compositor_get_buffer(a) == old_a && compositor_get_buffer(b) == old_b);
	assert(a->base.geometry.width == 720 && b->base.geometry.x == 720);
	assert(a->planes.primary.configured && b->planes.primary.configured);
	assert(scan(3, 2) == a && framebuffers[0] == 1640 && framebuffers[1] == 1640);
	assert(a->base.geometry.width == 640 && b->base.geometry.x == 640);
	assert(compositor_get_buffer(a)->width == 640 && compositor_get_buffer(b)->width == 640);
	swc.seat = NULL;
	independent_flips(a, b);
	independent_flips(b, a);
	puts("OK — each output repaints independently of pending flips on the other");
	resume_with_pending_flip(a);
	puts("OK — DRM activation repaints without waiting for stale flips");
	removing_batch = true;
	scan(0, 0);
	removing_batch = false;
	screens_finalize();
	compositor_finalize();
	bindings_finalize();
	wld_destroy_renderer(swc.backend->renderer);
	drm_restore_crtcs();
	assert(restored && framebuffers[0] == 50);
	assert(removed == added);
	wl_display_destroy(swc.display);
	puts("OK — DRM assignments, uncertain probes, modeset rollback, CRTC restore and stale flips");
}
