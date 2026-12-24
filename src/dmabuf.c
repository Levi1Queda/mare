/* Let EGL clients render on the display GPU while neuSWC composes with Pixman.
 * Only advertise layouts that we can read through GBM, never implicit tiling. */
#define _GNU_SOURCE
#include <drm_fourcc.h>
#include <fcntl.h>
#include <gbm.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wld/pixman.h>
#include <wld/wld.h>

#include "mare.h"
#include "dmabuf-server.h"
#include "libswc/wayland_buffer.h"

static const struct {
	uint32_t format, pad;
	uint64_t modifier;
} formats[] = {
	{ DRM_FORMAT_XRGB8888, 0, DRM_FORMAT_MOD_LINEAR },
	{ DRM_FORMAT_ARGB8888, 0, DRM_FORMAT_MOD_LINEAR },
};

struct dmabuf {
	struct wl_listener destroy;
	dev_t device;
	struct gbm_device *gbm;
	int table, fd;
};

struct params {
	struct gbm_device *gbm;
	int fd;
	uint32_t offset, stride;
	uint64_t modifier;
	bool used;
};

static void
destroy(struct wl_client *client, struct wl_resource *resource)
{
	(void)client;
	wl_resource_destroy(resource);
}

static void
params_destroy(struct wl_resource *resource)
{
	struct params *p = wl_resource_get_user_data(resource);
	if (p->fd >= 0)
		close(p->fd);
	free(p);
}

static void
add_plane(struct wl_client *client, struct wl_resource *resource, int32_t fd, uint32_t plane,
          uint32_t offset, uint32_t stride, uint32_t hi, uint32_t lo)
{
	struct params *p = wl_resource_get_user_data(resource);
	(void)client;
	if (p->used)
		wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "params already used");
	else if (plane)
		wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_PLANE_IDX, "expected plane 0");
	else if (p->fd >= 0)
		wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_PLANE_SET, "duplicate plane");
	else {
		p->fd = fd;
		p->offset = offset;
		p->stride = stride;
		p->modifier = (uint64_t)hi << 32 | lo;
		return;
	}
	close(fd);
}

static void
create_immed(struct wl_client *client, struct wl_resource *resource, uint32_t id,
             int32_t width, int32_t height, uint32_t format, uint32_t flags)
{
	struct params *p = wl_resource_get_user_data(resource);
	if (p->used) {
		wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "params already used");
		return;
	}
	p->used = true;
	if (p->fd < 0) {
		wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INCOMPLETE, "missing plane");
		return;
	}
	if (width <= 0 || height <= 0) {
		wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_DIMENSIONS, "invalid size");
		return;
	}
	if (p->modifier != DRM_FORMAT_MOD_LINEAR ||
	    (format != DRM_FORMAT_XRGB8888 && format != DRM_FORMAT_ARGB8888)) {
		if (wl_resource_get_version(resource) < 4)
			goto failed;
		wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_FORMAT,
		                       "unadvertised format or modifier");
		return;
	}
	if (flags)
		goto failed;

	/* Pixman takes a signed byte stride and a word-aligned data pointer. */
	uint64_t row = (uint64_t)width * 4;
	uint64_t size = p->offset + (uint64_t)(height - 1) * p->stride + row;
	off_t length = lseek(p->fd, 0, SEEK_END);
	if (length < 0 || size > (uint64_t)length || size > SIZE_MAX || p->offset > INT_MAX ||
	    p->stride < row || p->stride > INT_MAX || (p->offset | p->stride) % 4)
		goto failed;

	struct gbm_import_fd_modifier_data info = {
		.width = width, .height = height, .format = format,
		.num_fds = 1, .fds = { p->fd }, .strides = { p->stride },
		.offsets = { p->offset }, .modifier = p->modifier,
	};
	struct gbm_bo *bo = gbm_bo_import(p->gbm, GBM_BO_IMPORT_FD_MODIFIER, &info, GBM_BO_USE_LINEAR);
	close(p->fd);
	p->fd = -1;
	if (!bo)
		goto failed;

	/* Keep the BO alive for as long as a view can still access this buffer. */
	struct wld_buffer *buffer = wld_pixman_import_gbm(bo);
	if (!buffer) {
		gbm_bo_destroy(bo);
		wl_resource_post_no_memory(resource);
		return;
	}
	struct wl_resource *wl_buffer = wayland_buffer_create_resource(client, 1, id, buffer);
	if (!wl_buffer) {
		wld_buffer_unreference(buffer);
		wl_resource_post_no_memory(resource);
		return;
	}
	if (!id)
		zwp_linux_buffer_params_v1_send_created(resource, wl_buffer);
	return;

failed:
	if (id)
		wl_resource_post_error(resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_WL_BUFFER,
		                       "cannot import DMA-BUF");
	else
		zwp_linux_buffer_params_v1_send_failed(resource);
}

static void
create_async(struct wl_client *client, struct wl_resource *resource, int32_t width,
              int32_t height, uint32_t format, uint32_t flags)
{
	create_immed(client, resource, 0, width, height, format, flags);
}

static void
create_params(struct wl_client *client, struct wl_resource *resource, uint32_t id)
{
	static const struct zwp_linux_buffer_params_v1_interface impl = {
		.destroy = destroy, .add = add_plane, .create = create_async, .create_immed = create_immed,
	};
	struct params *p = calloc(1, sizeof *p);
	struct wl_resource *r = p ? wl_resource_create(client, &zwp_linux_buffer_params_v1_interface,
	                                               wl_resource_get_version(resource), id) : NULL;
	if (!r) {
		free(p);
		wl_resource_post_no_memory(resource);
		return;
	}
	struct dmabuf *d = wl_resource_get_user_data(resource);
	p->gbm = d->gbm;
	p->fd = -1;
	wl_resource_set_implementation(r, &impl, p, params_destroy);
}

static void
send_feedback(struct wl_client *client, struct wl_resource *resource, uint32_t id)
{
	static const struct zwp_linux_dmabuf_feedback_v1_interface impl = { .destroy = destroy };
	struct dmabuf *d = wl_resource_get_user_data(resource);
	struct wl_resource *r = wl_resource_create(client, &zwp_linux_dmabuf_feedback_v1_interface,
	                                            wl_resource_get_version(resource), id);
	if (!r) {
		wl_resource_post_no_memory(resource);
		return;
	}
	wl_resource_set_implementation(r, &impl, NULL, NULL);
	uint16_t indices[LEN(formats)] = { 0, 1 };
	struct wl_array device = { .data = &d->device, .size = sizeof d->device };
	struct wl_array tranche = { .data = indices, .size = sizeof indices };
	zwp_linux_dmabuf_feedback_v1_send_format_table(r, d->table, sizeof formats);
	zwp_linux_dmabuf_feedback_v1_send_main_device(r, &device);
	zwp_linux_dmabuf_feedback_v1_send_tranche_target_device(r, &device);
	zwp_linux_dmabuf_feedback_v1_send_tranche_flags(r, 0);
	zwp_linux_dmabuf_feedback_v1_send_tranche_formats(r, &tranche);
	zwp_linux_dmabuf_feedback_v1_send_tranche_done(r);
	zwp_linux_dmabuf_feedback_v1_send_done(r);
}

static void
surface_feedback(struct wl_client *client, struct wl_resource *resource,
                 uint32_t id, struct wl_resource *surface)
{
	(void)surface;
	send_feedback(client, resource, id);
}

static void
bind_dmabuf(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
	static const struct zwp_linux_dmabuf_v1_interface impl = {
		.destroy = destroy, .create_params = create_params,
		.get_default_feedback = send_feedback, .get_surface_feedback = surface_feedback,
	};
	struct wl_resource *r = wl_resource_create(client, &zwp_linux_dmabuf_v1_interface, version, id);
	if (!r) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(r, &impl, data, NULL);
	/* Older clients cannot negotiate an explicit linear modifier. */
	if (version == 3)
		for (size_t i = 0; i < LEN(formats); ++i)
			zwp_linux_dmabuf_v1_send_modifier(r, formats[i].format, 0, DRM_FORMAT_MOD_LINEAR);
}

static void
dmabuf_destroy(struct wl_listener *listener, void *data)
{
	struct dmabuf *d = wl_container_of(listener, d, destroy);
	(void)data;
	if (d->table >= 0)
		close(d->table);
	if (d->gbm)
		gbm_device_destroy(d->gbm);
	if (d->fd >= 0)
		close(d->fd);
	free(d);
}

bool
dmabuf_init(struct wl_display *display, const char *render_node)
{
	struct dmabuf *d = calloc(1, sizeof *d);
	if (!d)
		return false;
	d->table = -1;
	d->fd = open(render_node, O_RDWR | O_CLOEXEC);
	struct stat st;
	if (d->fd < 0 || fstat(d->fd, &st) < 0)
		goto fail;
	d->device = st.st_rdev;
	d->gbm = gbm_create_device(d->fd);
	if (!d->gbm)
		goto fail;
	for (size_t i = 0; i < LEN(formats); ++i)
		if (gbm_device_get_format_modifier_plane_count(d->gbm, formats[i].format, formats[i].modifier) != 1)
			goto fail;

	d->table = memfd_create("mare-formats", MFD_CLOEXEC | MFD_ALLOW_SEALING);
	if (d->table < 0 || write(d->table, formats, sizeof formats) != sizeof formats ||
	    fcntl(d->table, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) < 0 ||
	    !wl_global_create(display, &zwp_linux_dmabuf_v1_interface, 4, d, bind_dmabuf))
		goto fail;
	d->destroy.notify = dmabuf_destroy;
	wl_display_add_destroy_listener(display, &d->destroy);
	return true;

fail:
	dmabuf_destroy(&d->destroy, NULL);
	return false;
}
