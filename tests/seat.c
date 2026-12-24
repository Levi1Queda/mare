/* Test descriptor ownership without opening a real seat or input device. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <libseat.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include "libswc/internal.h"
#include "libswc/launch.h"

struct swc swc;
static struct libseat { int fd; } mock;
static int opened, released[3];

void swc_activate(void) { swc.active = true; }
void swc_deactivate(void) { swc.active = false; }

struct libseat *
libseat_open_seat(const struct libseat_seat_listener *listener, void *data)
{
	mock.fd = eventfd(0, EFD_CLOEXEC);
	assert(mock.fd >= 0);
	listener->enable_seat(&mock, data);
	return &mock;
}

int libseat_get_fd(struct libseat *seat) { return seat->fd; }
int libseat_close_seat(struct libseat *seat) { return close(seat->fd); }

int
libseat_open_device(struct libseat *seat, const char *path, int *fd)
{
	assert(seat == &mock);
	*fd = open(path, O_RDONLY);
	return *fd < 0 ? -1 : ++opened;
}

int
libseat_close_device(struct libseat *seat, int id)
{
	assert(seat == &mock && id > 0 && id <= opened && !released[id]);
	released[id]++;
	return 0;
}

int
main(void)
{
	swc.event_loop = wl_event_loop_create();
	assert(swc.event_loop && launch_initialize());
	int a = launch_open_device("/dev/null", O_NONBLOCK);
	int b = launch_open_device("/dev/null", 0);
	assert(a >= 0 && b >= 0);
	assert(fcntl(a, F_GETFD) & FD_CLOEXEC);
	assert(fcntl(a, F_GETFL) & O_NONBLOCK);
#ifdef SWC_DIRECT_CLOSE
	assert(close(a) == 0);
#else
	launch_close_device(a);
#endif
	assert(released[1] && !released[2]);

	/* A different file now occupies the same descriptor. */
	int other = open("/dev/null", O_RDONLY);
	assert(other == a);
	launch_finalize();
	assert(released[2]);
	assert(fcntl(b, F_GETFD) == -1 && errno == EBADF);
	assert(close(other) == 0);
	wl_event_loop_destroy(swc.event_loop);
}
