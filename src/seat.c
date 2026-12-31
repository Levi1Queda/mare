/* Implement the neuswc launch interface via logind/seatd, without setuid. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <libseat.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "mare.h"
#include "libswc/internal.h"
#include "libswc/launch.h"

struct device {
	struct wl_list link;
	int id, fd;
};

static struct wl_list devices = { &devices, &devices };
static struct libseat *seat;
static struct wl_event_source *source;
static bool failed;

bool
seat_failed(void)
{
	return failed;
}

static void
enable(struct libseat *s, void *data)
{
	(void)s;
	(void)data;
	swc_activate();
}

static void
disable(struct libseat *s, void *data)
{
	(void)data;
	swc_deactivate();
	if (libseat_disable_seat(s) < 0) {
		perror("mare: libseat_disable_seat");
		failed = true;
		wl_display_terminate(swc.display);
	}
}

static int
dispatch_seat(int timeout)
{
	int result;
	do {
		result = libseat_dispatch(seat, timeout);
	} while (result < 0 && errno == EINTR);
	return result;
}

static int
dispatch(int fd, uint32_t mask, void *data)
{
	(void)fd;
	(void)data;
	if (mask & (WL_EVENT_ERROR | WL_EVENT_HANGUP)) {
		fputs("mare: lost connection to the seat\n", stderr);
	} else if (dispatch_seat(0) < 0) {
		perror("mare: libseat_dispatch");
	} else {
		return 0;
	}
	failed = true;
	wl_display_terminate(swc.display);
	return 0;
}

bool
launch_initialize(void)
{
	static const struct libseat_seat_listener listener = { enable, disable };

	failed = false;
	seat = libseat_open_seat(&listener, NULL);
	if (!seat)
		return false;
	while (!swc.active && !failed) {
		if (dispatch_seat(-1) < 0) {
			perror("mare: libseat_dispatch");
			goto fail;
		}
	}
	if (!failed) {
		int fd = libseat_get_fd(seat);
		if (fd < 0) {
			perror("mare: libseat_get_fd");
		} else {
			source = wl_event_loop_add_fd(swc.event_loop, fd, WL_EVENT_READABLE, dispatch, NULL);
			if (source)
				return true;
			perror("mare: seat event source");
		}
	}
fail:
	libseat_close_seat(seat);
	seat = NULL;
	swc.active = false;
	return false;
}

static bool
untrack_device(int fd)
{
	struct device *d;
	wl_list_for_each(d, &devices, link) {
		if (d->fd == fd) {
			wl_list_remove(&d->link);
			libseat_close_device(seat, d->id);
			free(d);
			return true;
		}
	}
	return false;
}

#ifdef SWC_DIRECT_CLOSE
/* Upstream calls close() directly for both libinput and DRM. Drop the
 * libseat ID before the kernel can reuse the descriptor. */
int __real_close(int fd);
int
__wrap_close(int fd)
{
	untrack_device(fd);
	return __real_close(fd);
}
#define launch_close_device close
#else
void
launch_close_device(int fd)
{
	if (untrack_device(fd))
		close(fd);
}
#endif

int
launch_open_device(const char *path, int flags)
{
	struct device *d = malloc(sizeof *d);
	if (!d)
		return -1;
	d->id = libseat_open_device(seat, path, &d->fd);
	if (d->id < 0) {
		free(d);
		return -1;
	}
	wl_list_insert(&devices, &d->link);
	int mode = fcntl(d->fd, F_GETFL);
	if (mode < 0 || fcntl(d->fd, F_SETFD, FD_CLOEXEC) < 0 ||
	    fcntl(d->fd, F_SETFL, mode | (flags & O_NONBLOCK)) < 0) {
		int error = errno;
		launch_close_device(d->fd);
		errno = error;
		return -1;
	}
	return d->fd;
}

bool
launch_activate_vt(unsigned vt)
{
	return libseat_switch_session(seat, vt) == 0;
}

void
launch_finalize(void)
{
	struct device *d, *tmp;

	wl_event_source_remove(source);
	wl_list_for_each_safe(d, tmp, &devices, link)
		launch_close_device(d->fd);
	libseat_close_seat(seat);
	seat = NULL;
	swc.active = false;
}
