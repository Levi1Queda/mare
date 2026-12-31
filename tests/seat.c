/* Test the libseat lifecycle without opening a real seat or input device. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <libseat.h>
#include <unistd.h>
#include "src/mare.h"
#include "libswc/internal.h"
#include "libswc/launch.h"

struct swc swc;
static struct libseat {
	int connection[2];
	const struct libseat_seat_listener *listener;
	void *data;
} mock;
static int opened, released[3], acknowledged;
static bool interrupted, reject_disable;

void swc_activate(void) { swc.active = true; }
void swc_deactivate(void) { swc.active = false; }

struct libseat *
libseat_open_seat(const struct libseat_seat_listener *listener, void *data)
{
	assert(pipe(mock.connection) == 0);
	mock.listener = listener;
	mock.data = data;
	listener->enable_seat(&mock, data);
	return &mock;
}

int libseat_get_fd(struct libseat *seat) { return seat->connection[0]; }

int
libseat_close_seat(struct libseat *seat)
{
	if (seat->connection[1] >= 0)
		assert(close(seat->connection[1]) == 0);
	return close(seat->connection[0]);
}

int
libseat_disable_seat(struct libseat *seat)
{
	assert(seat == &mock && !swc.active);
	++acknowledged;
	if (!reject_disable)
		return 0;
	errno = EIO;
	return -1;
}

int
libseat_dispatch(struct libseat *seat, int timeout)
{
	char message;
	assert(seat == &mock && timeout == 0);
	if (interrupted) {
		interrupted = false;
		errno = EINTR;
		return -1;
	}
	assert(read(seat->connection[0], &message, 1) == 1);
	if (message == '+')
		seat->listener->enable_seat(seat, seat->data);
	else
		seat->listener->disable_seat(seat, seat->data);
	return 1;
}

static void
send_seat_event(char event)
{
	assert(write(mock.connection[1], &event, 1) == 1);
	assert(wl_event_loop_dispatch(swc.event_loop, 0) == 0);
}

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
	swc.display = wl_display_create();
	assert(swc.display);
	swc.event_loop = wl_display_get_event_loop(swc.display);
	assert(launch_initialize() && swc.active && !seat_failed());
	interrupted = true;
	send_seat_event('-');
	assert(!swc.active && !seat_failed() && acknowledged == 1);
	send_seat_event('+');
	assert(swc.active && !seat_failed());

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
	assert(close(mock.connection[1]) == 0);
	mock.connection[1] = -1;
	assert(wl_event_loop_dispatch(swc.event_loop, 0) == 0 && seat_failed());
	launch_finalize();
	assert(released[2]);
	assert(fcntl(b, F_GETFD) == -1 && errno == EBADF);
	assert(close(other) == 0);

	assert(launch_initialize() && swc.active && !seat_failed());
	reject_disable = true;
	send_seat_event('-');
	assert(!swc.active && seat_failed() && acknowledged == 2);
	launch_finalize();
	wl_display_destroy(swc.display);
}
