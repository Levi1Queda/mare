#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/signalfd.h>
#include <unistd.h>
#include <wayland-cursor.h>
#include "bar.h"

struct wl_list outputs = { &outputs, &outputs };
static struct wl_list bars = { &bars, &bars };
static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct swc_panel_manager *manager;
static struct zwlr_layer_shell_v1 *shell;
static bool use_layer;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct wl_cursor_theme *theme;
static struct wl_surface *cursor;
static struct bar *focus;
static bool hidden;

static void
fail(const char *message)
{
	fprintf(stderr, "marebar: %s\n", message);
	exit(EXIT_FAILURE);
}

void
invalidate(void)
{
	struct bar *b;
	wl_list_for_each(b, &bars, link)
		b->dirty = true;
}

static void
release(void *data, struct wl_buffer *object)
{
	struct buffer *buf = data;
	(void)object;
	buf->busy = false;
}

static void
allocate(struct buffer *buf, int width)
{
	static const struct wl_buffer_listener listener = { .release = release };
	int size = width * cfg.height * 4;
	int fd = memfd_create("marebar", MFD_CLOEXEC);
	if (fd < 0 || ftruncate(fd, size) < 0)
		fail("failed to create shared memory");
	buf->pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (buf->pixels == MAP_FAILED)
		fail("mmap failed");
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	close(fd);
	buf->object = wl_shm_pool_create_buffer(pool, 0, width, cfg.height, width * 4,
	                                       WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	wl_buffer_add_listener(buf->object, &listener, buf);
}

/* Both buffers contain complete frames. Damage only pixels changed since
 * the previous commit when that frame is still available for comparison. */
static void
damage_frame(const struct bar *b, const struct buffer *buf)
{
	if (!b->last_buffer || buf == b->last_buffer) {
		wl_surface_damage(b->surface, 0, 0, b->width, cfg.height);
		return;
	}
	int left = b->width, top = cfg.height, right = 0, bottom = 0;
	for (int y = 0; y < cfg.height; ++y) {
		const uint32_t *old = b->last_buffer->pixels + y * b->width;
		const uint32_t *new = buf->pixels + y * b->width;
		if (memcmp(old, new, (size_t)b->width * sizeof *old) == 0)
			continue;
		if (top == cfg.height)
			top = y;
		bottom = y + 1;
		for (int x = 0; x < left; ++x)
			if (old[x] != new[x]) {
				left = x;
				break;
			}
		for (int x = b->width - 1; x >= right; --x)
			if (old[x] != new[x]) {
				right = x + 1;
				break;
			}
	}
	if (left < right)
		wl_surface_damage(b->surface, left, top, right - left, bottom - top);
}

static void
redraw(struct bar *b)
{
	if (!b->width || !b->dirty || hidden)
		return;
	struct buffer *buf = &b->buffers[b->buffers[0].busy];
	if (buf->busy)
		return;
	if (!buf->object)
		allocate(buf, b->width);
	draw(b, buf->pixels);
	if (!b->last_buffer && !cfg.capsule) {
		struct wl_region *opaque = wl_compositor_create_region(compositor);
		wl_region_add(opaque, 0, 0, b->width, cfg.height);
		wl_surface_set_opaque_region(b->surface, opaque);
		wl_region_destroy(opaque);
	}
	if (b->input_dirty) {
		struct wl_region *input = wl_compositor_create_region(compositor);
		for (int i = 0; i < b->count; ++i)
			wl_region_add(input, b->hits[i].x, 0, b->hits[i].width, cfg.height);
		wl_surface_set_input_region(b->surface, input);
		wl_region_destroy(input);
		b->input_dirty = false;
	}
	wl_surface_attach(b->surface, buf->object, 0, 0);
	damage_frame(b, buf);
	b->last_buffer = buf;
	wl_surface_commit(b->surface);
	buf->busy = true;
	b->dirty = false;
}

static void
reserve(struct bar *b)
{
	int size = !hidden && cfg.reserve ? cfg.height + cfg.gap : 0;
	swc_panel_set_strut(b->panel, size, cfg.margin, cfg.margin + b->width);
}

static void
free_buffers(struct bar *b)
{
	b->last_buffer = NULL;
	for (size_t i = 0; i < LEN(b->buffers); ++i) {
		struct buffer *buf = &b->buffers[i];
		if (buf->object) {
			wl_buffer_destroy(buf->object);
			munmap(buf->pixels, (size_t)b->width * cfg.height * 4);
			*buf = (struct buffer){0};
		}
	}
}

static void
resize_bar(struct bar *b, int width)
{
	if (b->width == width)
		return;
	free_buffers(b);
	b->width = width;
}

static void
unmap_layer(struct bar *b)
{
	if (focus == b)
		focus = NULL;
	b->pointer = -1;
	zwlr_layer_surface_v1_destroy(b->layer);
	wl_surface_destroy(b->surface);
	b->layer = NULL;
	b->surface = NULL;
	free_buffers(b);
	b->width = 0;
}

static void
configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial,
          uint32_t width, uint32_t height)
{
	struct bar *b = data;
	(void)height;
	zwlr_layer_surface_v1_ack_configure(layer, serial);
	if (!width || width > 65536)
		fail("invalid panel width");
	resize_bar(b, width);
	b->dirty = true;
}

static void
closed(void *data, struct zwlr_layer_surface_v1 *layer)
{
	struct bar *b = data;
	(void)layer;
	unmap_layer(b);
	b->closed = true;
}

static void
map_layer(struct bar *b)
{
	static const struct zwlr_layer_surface_v1_listener listener = {
		.configure = configure, .closed = closed,
	};
	b->surface = wl_compositor_create_surface(compositor);
	b->input_dirty = true;
	wl_surface_set_user_data(b->surface, b);
	b->layer = zwlr_layer_shell_v1_get_layer_surface(shell, b->surface, b->output->object,
	                                                ZWLR_LAYER_SHELL_V1_LAYER_TOP, "marebar");
	zwlr_layer_surface_v1_add_listener(b->layer, &listener, b);
	zwlr_layer_surface_v1_set_anchor(b->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
	    ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT | (cfg.top ? ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP :
	                                                  ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM));
	zwlr_layer_surface_v1_set_size(b->layer, 0, cfg.height);
	zwlr_layer_surface_v1_set_margin(b->layer, cfg.top ? cfg.gap : 0, cfg.margin,
	                                cfg.top ? 0 : cfg.gap, cfg.margin);
	/* The compositor includes the anchored margin in the exclusive zone. */
	zwlr_layer_surface_v1_set_exclusive_zone(b->layer, cfg.reserve ? cfg.height : 0);
	wl_surface_commit(b->surface);
}

static void
add_layer_bar(struct output *out)
{
	struct bar *b = calloc(1, sizeof *b);
	if (!b)
		fail("out of memory");
	b->name = out->name;
	b->output = out;
	b->pointer = -1;
	wl_list_insert(&bars, &b->link);
}

static void
toggle(void)
{
	struct bar *b;
	hidden = !hidden;
	wl_list_for_each(b, &bars, link) {
		if (b->layer && hidden)
			unmap_layer(b);
		if (!b->panel || !b->width)
			continue;
		reserve(b);
		if (hidden) {
			wl_surface_attach(b->surface, NULL, 0, 0);
			wl_surface_commit(b->surface);
			free_buffers(b);
			b->pointer = -1;
		}
		b->dirty = true;
	}
	focus = NULL;
}

static void
docked(void *data, struct swc_panel *panel, uint32_t length)
{
	struct bar *b = data;
	(void)panel;
	if (length <= 2u * cfg.margin || length > 65536)
		fail("output width is incompatible with margins");
	resize_bar(b, length - 2 * cfg.margin);
	reserve(b);
	b->dirty = true;
}

static void
enter(void *data, struct wl_surface *surface, struct wl_output *output)
{
	struct bar *b = data;
	(void)surface;
	if (output) {
		b->output = wl_output_get_user_data(output);
		b->dirty = true;
	}
}

static void
leave(void *data, struct wl_surface *surface, struct wl_output *output)
{
	struct bar *b = data;
	(void)surface;
	if (b->output && b->output->object == output) {
		b->output = NULL;
		b->dirty = true;
	}
}

static void
dock(struct bar *b)
{
	static const struct swc_panel_listener listener = { .docked = docked };
	static const struct wl_surface_listener surface_listener = { .enter = enter, .leave = leave };
	b->surface = wl_compositor_create_surface(compositor);
	b->input_dirty = true;
	wl_surface_add_listener(b->surface, &surface_listener, b);
	b->panel = swc_panel_manager_create_panel(manager, b->surface);
	swc_panel_add_listener(b->panel, &listener, b);
	swc_panel_set_offset(b->panel, cfg.margin);
	swc_panel_set_y_offset(b->panel, cfg.gap);
	swc_panel_dock(b->panel, cfg.top ? SWC_PANEL_EDGE_TOP : SWC_PANEL_EDGE_BOTTOM, b->screen, 0);
}

static void
destroy_bar(struct bar *b)
{
	if (b == focus)
		focus = NULL;
	if (b->panel) {
		swc_panel_destroy(b->panel);
		wl_surface_destroy(b->surface);
	}
	if (b->layer)
		unmap_layer(b);
	if (b->screen) {
		free_buffers(b);
		swc_screen_destroy(b->screen);
	}
	wl_list_remove(&b->link);
	free(b);
}

static void
motion(void *data, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
	(void)data; (void)p; (void)time; (void)y;
	if (!focus)
		return;
	int pos = wl_fixed_to_int(x);
	if (hit_test(focus, pos) != hit_test(focus, focus->pointer))
		focus->dirty = true;
	focus->pointer = pos;
}

static void
pointer_enter(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface,
              wl_fixed_t x, wl_fixed_t y)
{
	if (hidden || !surface)
		return;
	focus = wl_surface_get_user_data(surface);
	motion(data, p, 0, x, y);
	if (!theme)
		theme = wl_cursor_theme_load(NULL, 24, shm);
	struct wl_cursor *arrow = theme ? wl_cursor_theme_get_cursor(theme, "left_ptr") : NULL;
	if (!arrow || !arrow->image_count)
		return;
	if (!cursor)
		cursor = wl_compositor_create_surface(compositor);
	struct wl_cursor_image *image = arrow->images[0];
	wl_pointer_set_cursor(p, serial, cursor, image->hotspot_x, image->hotspot_y);
	wl_surface_attach(cursor, wl_cursor_image_get_buffer(image), 0, 0);
	wl_surface_damage(cursor, 0, 0, image->width, image->height);
	wl_surface_commit(cursor);
}

static void
pointer_leave(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface)
{
	(void)data; (void)p; (void)serial; (void)surface;
	if (focus) {
		focus->pointer = -1;
		focus->dirty = true;
		focus = NULL;
	}
}

static void
click(int button)
{
	if (!focus)
		return;
	int i = hit_test(focus, focus->pointer);
	if (i >= 0)
		action(focus->hits[i], button);
}

static void
button(void *data, struct wl_pointer *p, uint32_t serial, uint32_t time,
       uint32_t code, uint32_t state)
{
	(void)data; (void)p; (void)serial; (void)time;
	if (state == WL_POINTER_BUTTON_STATE_PRESSED && (code == BTN_LEFT || code == BTN_RIGHT))
		click(code == BTN_LEFT ? 1 : 3);
}

static void
axis(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t value)
{
	static uint32_t last;
	static double sum;
	(void)data; (void)p;
	if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL)
		return;
	if (time - last > 250 || (value < 0) != (sum < 0))
		sum = 0;
	last = time;
	sum += wl_fixed_to_double(value);
	if (sum >= 10 || sum <= -10) {
		click(sum < 0 ? 4 : 5);
		sum = 0;
	}
}

static void
capabilities(void *data, struct wl_seat *s, uint32_t caps)
{
	static const struct wl_pointer_listener listener = {
		.enter = pointer_enter, .leave = pointer_leave, .motion = motion, .button = button, .axis = axis,
	};
	(void)data;
	if (!pointer && (caps & WL_SEAT_CAPABILITY_POINTER)) {
		pointer = wl_seat_get_pointer(s);
		wl_pointer_add_listener(pointer, &listener, NULL);
	} else if (pointer && !(caps & WL_SEAT_CAPABILITY_POINTER)) {
		pointer_leave(NULL, pointer, 0, NULL);
		wl_pointer_destroy(pointer);
		pointer = NULL;
	}
}

static void
global(void *data, struct wl_registry *r, uint32_t name, const char *interface, uint32_t version)
{
	static const struct wl_seat_listener listener = { .capabilities = capabilities };
	(void)data;
#define BIND(type) wl_registry_bind(r, name, &type##_interface, 1)
	if (!strcmp(interface, "wl_compositor"))
		compositor = BIND(wl_compositor);
	else if (!strcmp(interface, "wl_shm"))
		shm = BIND(wl_shm);
	else if (!strcmp(interface, "zwlr_layer_shell_v1") && version >= 3)
		shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 3);
	else if (!strcmp(interface, "swc_panel_manager"))
		manager = BIND(swc_panel_manager);
	else if (!strcmp(interface, "wl_seat") && !seat) {
		seat = BIND(wl_seat);
		wl_seat_add_listener(seat, &listener, NULL);
	} else if (!strcmp(interface, "swc_screen")) {
		struct bar *b = calloc(1, sizeof *b);
		if (!b)
			fail("out of memory");
		b->screen = wl_registry_bind(r, name, &swc_screen_interface, SWC_SCREEN_VERSION_BASE);
		b->pointer = -1;
		b->name = name;
		wl_list_insert(&bars, &b->link);
	} else if (!strcmp(interface, "wl_output")) {
		struct output *out = calloc(1, sizeof *out);
		if (!out)
			fail("out of memory");
		out->object = BIND(wl_output);
		out->name = name;
		wl_output_set_user_data(out->object, out);
		wl_list_insert(&outputs, &out->link);
		if (use_layer)
			add_layer_bar(out);
	} else if (!strcmp(interface, "ext_workspace_manager_v1") && enabled(Spaces))
		workspace_bind(r, name);
#undef BIND
}

static void
remove_global(void *data, struct wl_registry *r, uint32_t name)
{
	struct bar *b, *next;
	struct output *out, *tmp;
	(void)data; (void)r;
	wl_list_for_each_safe(b, next, &bars, link)
		if (b->name == name)
			destroy_bar(b);
	wl_list_for_each_safe(out, tmp, &outputs, link) {
		if (out->name != name)
			continue;
		wl_list_for_each(b, &bars, link)
			if (b->output == out) {
				b->output = NULL;
				b->dirty = true;
			}
		wl_output_destroy(out->object);
		wl_list_remove(&out->link);
		free(out);
	}
}

static int
signal_fd(void)
{
	sigset_t mask;
	sigemptyset(&mask);
	sigaddset(&mask, SIGUSR1);
	sigaddset(&mask, SIGHUP);
	sigaddset(&mask, SIGINT);
	sigaddset(&mask, SIGTERM);
	signal(SIGCHLD, SIG_IGN);
	if (sigprocmask(SIG_BLOCK, &mask, NULL) < 0)
		fail("failed to block signals");
	int fd = signalfd(-1, &mask, SFD_CLOEXEC);
	if (fd < 0)
		fail("signalfd failed");
	return fd;
}

static bool
run(int signals)
{
	struct stream columns = { .fd = -1 }, input = { .fd = cfg.stdin_status ? 0 : -1 };
	bool clean = false;
	const char *fifo = enabled(Columns) ? getenv("MARE_COLUMNS") : NULL;
	time_t retry = 0;
	time_t next_clock = 0, next_system = 0;
	bool clock_enabled = enabled(Clock);
	bool monitor = enabled(Network) || enabled(Battery);
	for (;;) {
		struct bar *b;
		time_t now = time(NULL);
		bool dirty = false;
		if (!hidden && clock_enabled && (now >= next_clock || next_clock - now > cfg.tick)) {
			dirty = update_clock(now);
			next_clock = now + cfg.tick - now % cfg.tick;
		}
		if (fifo && *fifo && columns.fd < 0 && (now >= retry || retry - now > 1)) {
			columns.fd = open(fifo, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
			retry = now + 1;
		}
		if (!hidden && monitor && (now >= next_system || next_system - now > cfg.interval)) {
			dirty |= update_system();
			next_system = now + cfg.interval;
		}
		if (dirty)
			invalidate();
		wl_list_for_each(b, &bars, link) {
			if (use_layer) {
				if (!hidden && !b->layer && !b->closed)
					map_layer(b);
			} else if (!b->panel)
				dock(b);
			redraw(b);
		}
		struct pollfd fds[] = {
			{ wl_display_get_fd(display), POLLIN, 0 }, { signals, POLLIN, 0 },
			{ columns.fd, POLLIN, 0 }, { input.fd, POLLIN, 0 },
		};
		if (wl_display_flush(display) < 0) {
			if (errno != EAGAIN)
				break;
			fds[0].events |= POLLOUT;
		}
		int timeout = !hidden && clock_enabled ? next_clock - now : -1;
		if (!hidden && monitor && (timeout < 0 || next_system - now < timeout))
			timeout = next_system - now;
		if (fifo && *fifo && columns.fd < 0 && (timeout < 0 || timeout > 1))
			timeout = 1;
		if (poll(fds, LEN(fds), timeout < 0 ? -1 : timeout * 1000) < 0) {
			if (errno == EINTR)
				continue;
			fail("poll failed");
		}
		if (fds[1].revents) {
			struct signalfd_siginfo info;
			if (read(signals, &info, sizeof info) != sizeof info)
				break;
			if (info.ssi_signo == SIGUSR1 || info.ssi_signo == SIGHUP) {
				if (info.ssi_signo == SIGUSR1)
					toggle();
				next_clock = next_system = 0;
			} else {
				clean = true;
				break;
			}
		}
		if (fds[0].revents & (POLLHUP | POLLERR | POLLNVAL))
			break;
		if ((fds[0].revents & POLLIN) && wl_display_dispatch(display) < 0)
			break;
		if (fds[2].revents && read_stream(&columns, ColumnsPipe))
			invalidate();
		if (fds[3].revents && read_stream(&input, Input))
			invalidate();
	}
	if (columns.fd >= 0)
		close(columns.fd);
	return clean;
}

static int
number(const char *s, int min, int max, int base)
{
	char *end;
	long n = strtol(s, &end, base);
	if (end == s || *end || n < min || n > max ||
	    (base == 16 && (strlen(s) != 6 || strspn(s, "0123456789abcdefABCDEF") != 6)))
		fail("invalid value, see marebar -h");
	return n;
}

int
main(int argc, char **argv)
{
	static const struct wl_registry_listener listener = { .global = global, .global_remove = remove_global };
	int c;
	while ((c = getopt(argc, argv, "hvtbnsCH:m:g:f:B:F:A:l:c:r:L:T:")) != -1) {
		switch (c) {
		case 'v':
			puts("marebar " VERSION);
			return 0;
		case 'h':
			puts("marebar [-h|-v] [-t|-b] [-n] [-s] [-C] [-H height] [-m margin] [-g gap]\n"
			     "         [-f font] [-B RRGGBB] [-F RRGGBB] [-A RRGGBB]\n"
			     "         [-l left] [-c center] [-r right] [-L label] [-T format]\n"
			     "Modules: menu,workspaces,columns,status,network,battery,clock\n"
			     "-t top, -b bottom, -n do not reserve space, -s read status from stdin\n"
			     "-C center all modules in a capsule");
			return 0;
		case 't': cfg.top = true; break;
		case 'b': cfg.top = false; break;
		case 'n': cfg.reserve = false; break;
		case 's': cfg.stdin_status = true; break;
		case 'C': cfg.capsule = true; break;
		case 'H': cfg.height = number(optarg, 4, 512, 10); break;
		case 'm': cfg.margin = number(optarg, 0, 16384, 10); break;
		case 'g': cfg.gap = number(optarg, 0, 16384, 10); break;
		case 'f': cfg.font = optarg; break;
		case 'L': cfg.title = optarg; cfg.menu_icon = NULL; break;
		case 'T': cfg.clock[0] = optarg; cfg.tick = 1; break;
		case 'B': cfg.bg = number(optarg, 0, 0xffffff, 16); break;
		case 'F': cfg.fg = number(optarg, 0, 0xffffff, 16); break;
		case 'A': cfg.accent = number(optarg, 0, 0xffffff, 16); break;
		case 'l': cfg.layout[Left] = optarg; break;
		case 'c': cfg.layout[Center] = optarg; break;
		case 'r': cfg.layout[Right] = optarg; break;
		default: return EXIT_FAILURE;
		}
	}
	if (optind != argc || !parse_layout())
		fail("invalid or duplicate argument or module, see marebar -h");
	if (cfg.height < 4 || cfg.height > 512 || cfg.interval < 1 || cfg.interval > 86400 ||
	    cfg.tick < 1 || cfg.tick > 60 || cfg.margin < 0 || cfg.margin > 16384 ||
	    cfg.gap < 0 || cfg.gap > 16384 || cfg.padding < 0 || cfg.padding > 1024 ||
	    cfg.space_padding < 0 || cfg.space_padding > 1024)
		fail("invalid geometry or interval");
	if (cfg.stdin_status && fcntl(STDIN_FILENO, F_GETFD) < 0)
		fail("-s requires an open standard input");
	int signals = signal_fd();
	display = wl_display_connect(NULL);
	if (!display)
		fail("could not connect to Wayland");
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &listener, NULL);
	if (wl_display_roundtrip(display) < 0 || !compositor || !shm)
		fail("failed to initialize Wayland");
	if (wl_list_empty(&bars) && shell) {
		struct output *out;
		use_layer = true;
		wl_list_for_each(out, &outputs, link)
			add_layer_bar(out);
	}
	if ((!use_layer && !manager) || wl_list_empty(&bars))
		fail("requires swc_panel or layer-shell v3 with an active output");
	if (!font_open())
		fail("could not open font");
	bool clean = run(signals);
	signal(SIGCHLD, SIG_DFL);
	if (!clean)
		fprintf(stderr, "marebar: Wayland connection lost\n");
	struct bar *b, *next;
	struct output *out, *tmp;
	wl_list_for_each_safe(b, next, &bars, link)
		destroy_bar(b);
	workspace_finish();
	wl_list_for_each_safe(out, tmp, &outputs, link)
		remove_global(NULL, registry, out->name);
	if (pointer)
		wl_pointer_destroy(pointer);
	if (seat)
		wl_seat_destroy(seat);
	if (cursor)
		wl_surface_destroy(cursor);
	if (theme)
		wl_cursor_theme_destroy(theme);
	if (manager)
		swc_panel_manager_destroy(manager);
	if (shell)
		zwlr_layer_shell_v1_destroy(shell);
	wl_shm_destroy(shm);
	wl_compositor_destroy(compositor);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
	font_close();
	close(signals);
	return clean ? EXIT_SUCCESS : EXIT_FAILURE;
}
