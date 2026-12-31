/* Hardware substitutes for the test-only, statically linked fb build of swc. */
#define _POSIX_C_SOURCE 200809L
#include <time.h>
#include <errno.h>
#include <libinput.h>
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <wld/wld.h>

#include "src/mare.h"
#include "libswc/compositor.h"
#include "libswc/fb.h"
#include "libswc/internal.h"
#include "libswc/keyboard.h"
#include "libswc/launch.h"
#include "libswc/output.h"
#include "libswc/pointer.h"
#include "libswc/screen.h"
#include "libswc/seat.h"
#include "libswc/window.h"

static struct wl_event_source *commands;
static struct screen *outputs[3];
static bool connected[3];

/* libswc/fb.c renders with pixman into fb->pixels before presenting. */
bool
framebuffer_initialize(struct swc_fb *fb)
{
	fb->width = 960;
	fb->height = 540;
	return true;
}

const char *framebuffer_name(void) { return "memory-0"; }
bool framebuffer_present(struct swc_fb *fb) { (void)fb; return true; }
void framebuffer_finalize(struct swc_fb *fb) { (void)fb; }

bool __real_fb_create_screens(struct wl_list *screens);

static struct screen *
test_screen(unsigned slot)
{
	bool small = slot && getenv("MARE_TEST_HOTPLUG");
	struct output *out = output_new_fb(small ? 400 : swc_fb.width,
	                                  small ? 300 : swc_fb.height,
	                                  slot ? "memory-1" : "memory-0");
	struct screen *screen = out ? screen_new(out) : NULL;
	if (!screen && out)
		output_destroy(out);
	return screen;
}

bool
__wrap_fb_create_screens(struct wl_list *screens)
{
#ifdef HAVE_SWC_HOTPLUG
	if (getenv("MARE_TEST_NO_OUTPUTS"))
		return true;
#endif
	if (!__real_fb_create_screens(screens))
		return false;
	if (!getenv("MARE_TEST_DUAL"))
		return true;
	struct screen *screen = test_screen(1);
	if (!screen)
		return false;
	outputs[0] = wl_container_of(screens->next, outputs[0], link);
	outputs[1] = screen;
	connected[0] = connected[1] = true;
#ifdef HAVE_SWC_HOTPLUG
	if (!screen_register(screen)) {
		screen_destroy(screen);
		return false;
	}
#else
	screen->id = 1;
	struct output *out = wl_container_of(screen->outputs.next, out, link);
	out->screen = screen;
	wl_list_insert(screens->prev, &screen->link);
#endif
	return true;
}

static void
toggle_output(unsigned slot)
{
	struct screen *screen = outputs[slot];
	if (connected[slot]) {
#ifdef HAVE_SWC_HOTPLUG
		screen_destroy(screen);
		outputs[slot] = NULL;
#else
		/* Upstream has fixed compositor targets. Drive the manager callback. */
		screen->handler->destroy(screen->handler_data);
#endif
	} else {
#ifdef HAVE_SWC_HOTPLUG
		screen = test_screen(slot);
		if (!screen || !screen_register(screen)) {
			if (screen)
				screen_destroy(screen);
			fputs("failed to reconnect test output\n", stderr);
			exit(EXIT_FAILURE);
		}
		outputs[slot] = screen;
#else
		new_screen(&screen->base);
#endif
	}
	connected[slot] = !connected[slot];
}

static void
sample_workspace(void)
{
	struct window *focused = NULL;
	struct monitor *monitor;
	printf("%d", wl_list_length(&monitors));
	if (!wl_list_empty(&monitors) && current) {
		monitor = current->monitor;
		struct column *col;
		char slot = 'a';
		for (unsigned i = 0; i < LEN(outputs); ++i)
			if ((struct screen *)monitor->screen == outputs[i])
				slot = 'a' + i;
		printf(" %c%d%s", slot, monitor->active + 1, current->fullscreen ? "f" : "");
		wl_list_for_each(col, &current->columns, link) {
			struct window *w = (struct window *)col->window;
			printf(" %s%s", col->window->app_id ? col->window->app_id : "?",
			       col == current->focus ? "*" : "");
			if (col == current->focus) {
				focused = w;
				if (w->configure.pending)
					printf("(pending)");
				if (current->fullscreen) {
					struct swc_rectangle a = monitor->screen->usable_geometry;
					struct swc_rectangle g = w->view->base.geometry;
					if (g.x != a.x || g.y != a.y || g.width != a.width || g.height != a.height)
						printf("(%d,%d %ux%u)", g.x, g.y, g.width, g.height);
				}
			}
		}
	}
	if (swc.seat->keyboard->focus.view != (focused ? focused->view : NULL))
		printf(" wrong keyboard focus");
	putchar('\n');
	fflush(stdout);
}

/* Both simulated outputs present to the same fb. Sample their own buffers. */
static void
sample_outputs(void)
{
	struct screen *screen;
	wl_list_for_each(screen, &swc.screens, link) {
		struct wld_buffer *b = compositor_get_buffer(screen);
		if (!b || !wld_map(b)) {
			puts("unavailable");
			return;
		}
		uint32_t *row = (uint32_t *)((uint8_t *)b->map + (b->height / 2) * b->pitch);
		printf("%06x%c", row[b->width / 3] & 0xffffff, screen->id ? '\n' : ' ');
		wld_unmap(b);
	}
}

/* Compare the displayed frame, capture and click target at the same points. */
static void
sample_columns(bool capture)
{
	struct screen *screen;
	const char *sep = "";
	if (current && current->monitor->animating) {
		puts("scrolling");
		return;
	}
	wl_list_for_each(screen, &swc.screens, link) {
		struct wld_buffer *b = capture ? compositor_render_to_shm(screen) : compositor_get_buffer(screen);
		if (!b || !wld_map(b)) {
			if (capture && b)
				wld_buffer_unreference(b);
			puts("unavailable");
			return;
		}
		const int x[] = { b->width / 10, b->width * 5 / 12, b->width * 9 / 10 };
		int y = b->height / 2;
		uint32_t *row = (uint32_t *)((uint8_t *)b->map + y * b->pitch);
		for (size_t j = 0; j < LEN(x); ++j) {
			struct swc_window *w = swc_window_at(screen->base.geometry.x + x[j],
			                                     screen->base.geometry.y + y);
			printf("%s%06x/%s", sep, row[x[j]] & 0xffffff,
			       w && w->app_id ? w->app_id : "-");
			sep = " ";
		}
		wld_unmap(b);
		if (capture)
			wld_buffer_unreference(b);
	}
	putchar('\n');
}

/* Keep swc's real keyboard and seat, with no device enumeration. */
struct udev *__wrap_udev_new(void) { return (struct udev *)&swc; }
struct udev *__wrap_udev_unref(struct udev *u) { (void)u; return NULL; }

struct libinput *
__wrap_libinput_udev_create_context(const struct libinput_interface *ops,
                                   void *data, struct udev *u)
{
	(void)u;
	return libinput_path_create_context(ops, data);
}

int
__wrap_libinput_udev_assign_seat(struct libinput *input, const char *name)
{
	(void)input;
	(void)name;
	return 0;
}

int
launch_open_device(const char *path, int flags)
{
	(void)path;
	(void)flags;
	errno = EPERM;
	return -1;
}

void launch_close_device(int fd) { close(fd); }
bool launch_activate_vt(unsigned vt) { (void)vt; return false; }

static void
key(uint32_t code, bool pressed)
{
	static uint32_t tick;
	keyboard_handle_key(swc.seat->keyboard, ++tick, code, pressed);
}

static int
command(int fd, uint32_t mask, void *data)
{
	char c;
	uint32_t code, *row;
	(void)mask;
	(void)data;

	if (read(fd, &c, 1) != 1) {
		wl_display_terminate(swc.display);
		return 0;
	}
	bool shift = c == 'D' || c == 'E';
	bool ctrl = c == 'i' || c == 'j' || c == 's';
	switch (c) {
#ifdef HAVE_SWC_HOTPLUG
	case 'Y': {
		struct screen *screen = outputs[0];
		struct primary_plane *plane = &screen->planes.primary;
		struct wld_surface *surface;
		struct wld_buffer *buffer;
		struct output *out = wl_container_of(screen->outputs.next, out, link);
		if (!compositor_prepare_scanout(800, 540, &surface, &buffer)) {
			fputs("failed to resize test output\n", stderr);
			exit(EXIT_FAILURE);
		}
		primary_plane_stop(plane);
		compositor_commit_scanout(screen, surface, buffer);
		mode_initialize_simple(out->preferred_mode, 800, 540, 60000);
		plane->mode = *out->preferred_mode;
		view_set_size(&plane->view, 800, 540);
		screen_output_changed(screen);
		return 0;
	}
	case 'T':
		toggle_output(2);
		return 0;
	case 'X':
		/* Mark both removals before either compositor callback runs. */
		outputs[0]->removing = outputs[1]->removing = true;
		toggle_output(0);
		toggle_output(1);
		return 0;
	case 'U':
		change_monitor(-1, false);
		return 0;
#endif
	case 'k': {
		struct compositor_view *view = swc.seat->keyboard->focus.view;
		if (view && view->window)
			puts(view->window->base.app_id ? view->window->base.app_id : "?");
		else
			puts(view ? "layer" : "none");
		fflush(stdout);
		return 0;
	}
	case 'A': case 'C':
		toggle_output(c == 'C');
		return 0;
	case 'h':
		sample_workspace();
		return 0;
	case 'L':
		swc_deactivate();
		swc_activate();
		printf("%zu %u\n", swc.seat->pointer->buttons.size / sizeof(struct button),
		       swc.seat->keyboard->modifiers);
		fflush(stdout);
		return 0;
	case 'F': {
		struct column *col = current ? current->focus : NULL;
		struct screen *screen = col ? (struct screen *)current->monitor->screen : NULL;
		struct wld_buffer *buffer = screen ? compositor_get_buffer(screen) : NULL;
		if (!buffer || !wld_map(buffer)) {
			puts("unavailable");
		} else {
			row = (uint32_t *)((uint8_t *)buffer->map + (buffer->height / 2) * buffer->pitch);
			printf("%06x\n", row[buffer->width / 2] & 0xffffff);
			wld_unmap(buffer);
		}
		fflush(stdout);
		return 0;
	}
	case 'v': {
		struct column *col = current ? current->focus : NULL;
		if (!col || !col->floating || !col->visible)
			puts("no visible float");
		else
			printf("%d %d %d %d\n", col->box.x, col->box.y,
			       col->box.width, col->box.height);
		fflush(stdout);
		return 0;
	}
	case 'd': {
		struct swc_rectangle box;
		swc_window_get_geometry(current->focus->window, &box);
		pointer_handle_absolute_motion(swc.seat->pointer, 20,
		    wl_fixed_from_int(box.x + box.width / 2),
		    wl_fixed_from_int(box.y + box.height * 3 / 4));
		key(KEY_LEFTMETA, true);
		pointer_handle_button(swc.seat->pointer, 21, BTN_RIGHT, 1);
		return 0;
	}
	case 'B': {
		/* Measure focus dispatch only, excluding frame presentation. */
		clock_t start = clock();
		for (int i = 0; i < 500; ++i) {
			step(-1, false);
			step(+1, false);
		}
		printf("%.3f us per focus switch\n", 1e6 * (clock() - start) / CLOCKS_PER_SEC / 1000);
		fflush(stdout);
		return 0;
	}
	case 'o': code = KEY_C; break;
	case 'u': code = KEY_R; break;
	case 'G': code = KEY_B; break;
	case 'n': code = KEY_ENTER; break;
	case 'M': code = KEY_D; break;
	case 'm': code = KEY_M; break;
	case 'q': code = KEY_Q; break;
	case 't': code = KEY_SPACE; break;
	case 'i': code = KEY_UP; break;
	case 'j': code = KEY_RIGHT; break;
	case 's': code = KEY_2; break;
	case 'Z': case 'R':
		pointer_handle_button(swc.seat->pointer, 23, c == 'Z' ? BTN_LEFT : BTN_RIGHT, 0);
		key(KEY_LEFTMETA, false);
		return 0;
	case 'z': case 'x': case 'r': {
		int btn = c == 'z' ? BTN_LEFT : BTN_RIGHT;
		pointer_handle_absolute_motion(swc.seat->pointer, 20, wl_fixed_from_int(620), wl_fixed_from_int(210));
		key(KEY_LEFTMETA, true);
		pointer_handle_button(swc.seat->pointer, 21, btn, 1);
		pointer_handle_absolute_motion(swc.seat->pointer, 22, wl_fixed_from_int(540), wl_fixed_from_int(180));
		if (c != 'x')
			return 0;
		pointer_handle_button(swc.seat->pointer, 23, btn, 0);
		key(KEY_LEFTMETA, false);
		return 0;
	}
	case 'w': {
		/* Include off-screen columns and check the seat against the strip. */
		struct column *col;
		struct window *focus = current->focus ? (struct window *)current->focus->window : NULL;
		printf("%d", current->offset);
		wl_list_for_each(col, &current->columns, link) {
			struct window *w = (struct window *)col->window;
			printf(" %d%s", col->width, col == current->focus ? "*" : "");
			/* Foot's committed width excludes the two one-pixel borders. */
			if (col->visible && w->view->base.geometry.width + 2 != (unsigned)col->width)
				printf("(client=%u)", w->view->base.geometry.width);
		}
		if (swc.seat->keyboard->focus.view != (focus ? focus->view : NULL))
			printf(" wrong keyboard focus");
		putchar('\n');
		fflush(stdout);
		return 0;
	}
	case 'g': {
		struct column *col = current->focus;
		if (!col || ((struct window *)col->window)->configure.pending) {
			puts(col ? "pending" : "empty");
			fflush(stdout);
			return 0;
		}
		printf("%d %d %d %d %d %d %d %d\n", current->maximized, current->fullscreen,
		       col->floating, col->width, col->box.x, col->box.y, col->box.width, col->box.height);
		fflush(stdout);
		return 0;
	}
	case 'p': /* Left edge, first window border and first content pixel. */
		row = swc_fb.pixels + (swc_fb.height / 2) * swc_fb.width;
		printf("%06x %06x %06x %06x\n", row[0] & 0xffffff, row[1] & 0xffffff,
		       row[10] & 0xffffff, row[11] & 0xffffff);
		fflush(stdout);
		return 0;
	case 'P':
		row = swc_fb.pixels + (swc_fb.height / 2) * swc_fb.width;
		printf("%06x %06x\n", row[320] & 0xffffff, row[900] & 0xffffff);
		fflush(stdout);
		return 0;
	case 'V': case 'S':
		sample_columns(c == 'S');
		fflush(stdout);
		return 0;
	case '?':
		if (getenv("MARE_TEST_DUAL")) {
			sample_outputs();
			fflush(stdout);
			return 0;
		}
		row = swc_fb.pixels + (swc_fb.height / 2) * swc_fb.width;
		printf("%06x %06x\n", row[swc_fb.width / 3] & 0xffffff,
		       row[2 * swc_fb.width / 3] & 0xffffff);
		fflush(stdout);
		return 0;
	case '1': code = KEY_1; break;
	case '2': code = KEY_2; break;
	case 'D': code = KEY_DOWN; break;
	case 'l': code = KEY_LEFT; break;
	case '>': code = KEY_RIGHT; break;
	case '[': code = KEY_HOME; break;
	case ']': code = KEY_END; break;
	case 'a': case 'b': case 'c':
		if (c != 'c' && getenv("MARE_TEST_HOTPLUG")) {
			struct screen *screen = outputs[c == 'b'];
			if (!connected[c == 'b'])
				return 0;
			/* Reconnection can change the output's position in the real backend. */
			pointer_handle_absolute_motion(swc.seat->pointer, 2,
			    wl_fixed_from_int(screen->base.geometry.x + 200),
			    wl_fixed_from_int(screen->base.geometry.y + 100));
			pointer_handle_frame(swc.seat->pointer);
			return 0;
		}
		pointer_handle_absolute_motion(swc.seat->pointer, 2,
		                               wl_fixed_from_int(200 + (c == 'b' ? swc_fb.width : 0)),
		                               wl_fixed_from_int(100));
		if (c == 'c') {
			pointer_handle_button(swc.seat->pointer, 3, BTN_LEFT, 1);
			pointer_handle_button(swc.seat->pointer, 4, BTN_LEFT, 0);
		}
		pointer_handle_frame(swc.seat->pointer);
		return 0;
	case 'f': code = KEY_F; break;
	case 'E': code = KEY_E; break;
	default: return 0;
	}

	key(KEY_LEFTMETA, true);
	if (shift)
		key(KEY_LEFTSHIFT, true);
	if (ctrl)
		key(KEY_LEFTCTRL, true);
	key(code, true);
	key(code, false);
	if (ctrl)
		key(KEY_LEFTCTRL, false);
	if (shift)
		key(KEY_LEFTSHIFT, false);
	key(KEY_LEFTMETA, false);
	return 0;
}

static void
activate(void *data)
{
	(void)data;
	swc_activate();
}

bool
launch_initialize(void)
{
	commands = wl_event_loop_add_fd(swc.event_loop, STDIN_FILENO,
	                                WL_EVENT_READABLE, command, NULL);
	return commands && wl_event_loop_add_idle(swc.event_loop, activate, NULL);
}

void launch_finalize(void) { wl_event_source_remove(commands); }
