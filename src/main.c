#define _POSIX_C_SOURCE 200809L
#include <libinput.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include "compat.h"

struct key {
	uint32_t mods, sym;
	enum {
		Terminal, Menu, Bar, Focus, Move, Resize, Fullscreen, Close, Quit,
		Workspace, MoveToWorkspace, AdjacentWorkspace, MoveToAdjacent,
		Previous, Send, Center, FocusMonitor, MoveMonitor,
		Maximize, Float, AdjustWidth, AdjustHeight
	} action;
	int arg;
};

#include "config/input.h"

static struct wl_display *display;
static struct wl_event_source *drag_timer;
static enum { DragNone, DragMove, DragResize } drag_kind;
static wl_fixed_t drag_x, drag_y;
static bool drag_pending, bar_waiting_for_output;
static struct { uint32_t time; int delta; } wheel[2];

/* Coalesce motion bursts, leaving the timer disarmed at rest. */
static bool
pointer_motion(struct pointer_handler *handler, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
	(void)handler;
	(void)time;
	if (drag_kind && !drag_pending && (x != drag_x || y != drag_y))
		drag_pending = wl_event_source_timer_update(drag_timer, 16) == 0;
	return false;
}

void
cancel_drag(void)
{
	if (drag_kind == DragNone)
		return;
	drag_kind = DragNone;
	drag_pending = false;
	if (drag_timer)
		wl_event_source_timer_update(drag_timer, 0);
}

static int
drag_motion(void *data)
{
	int32_t x, y;
	(void)data;
	drag_pending = false;
	if (drag_kind == DragNone || !swc_cursor_position(&x, &y))
		return 0;
	int dx = wl_fixed_to_int(x) - wl_fixed_to_int(drag_x);
	int dy = wl_fixed_to_int(y) - wl_fixed_to_int(drag_y);
	drag_x = x;
	drag_y = y;
	if (dx || dy) {
		if (drag_kind == DragMove)
			move_floating(dx, dy);
		else
			adjust_size(dx, dy);
	}
	return 0;
}

static void
button(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	unsigned kind = value == BTN_LEFT ? DragMove : DragResize;
	int32_t x, y;
	(void)time;
	if (state) {
		if (drag_kind || !swc_cursor_position(&x, &y))
			return;
		struct swc_window *w = swc_window_at(wl_fixed_to_int(x), wl_fixed_to_int(y));
		if (!w)
			return;
		click(w);
		if (!current || !current->focus || current->focus->window != w ||
		    current->fullscreen || current->maximized ||
		    (kind == DragMove && !current->focus->floating))
			return;
		drag_x = x;
		drag_y = y;
		drag_kind = kind;
	} else if (drag_kind == kind) {
		drag_motion(NULL);
		cancel_drag();
	}
	(void)data;
}

static void
key(void *data, uint32_t time, uint32_t sym, uint32_t state)
{
	const struct key *k = data;
	struct column *c = current ? current->focus : NULL;
	(void)time;
	(void)sym;
	if (!state || (!current && k->action != Quit))
		return;
	switch (k->action) {
	case Terminal: launch(terminal); break;
	case Menu: launch(menu); break;
	case Bar: toggle_bar(wl_display_get_event_loop(display)); break;
	case Focus: step(k->arg, false); break;
	case Move: step(k->arg, true); break;
	case Workspace: case MoveToWorkspace:
		switch_workspace(current->monitor, k->arg - 1, k->action == MoveToWorkspace);
		break;
	case AdjacentWorkspace: case MoveToAdjacent:
		switch_workspace(current->monitor, current->monitor->active + k->arg,
		                 k->action == MoveToAdjacent);
		break;
	case Previous: switch_workspace(current->monitor, current->monitor->previous, false); break;
	case Send: send_column(k->arg - 1); break;
	case Center: center_column(); break;
	case FocusMonitor: case MoveMonitor: change_monitor(k->arg, k->action == MoveMonitor); break;
	case Resize: resize_column(); break;
	case Maximize: toggle_maximized(); break;
	case Float: toggle_floating(); break;
	case AdjustWidth: adjust_size(k->arg, 0); break;
	case AdjustHeight: adjust_size(0, k->arg); break;
	case Fullscreen:
		if (c)
			fullscreen(c->window, !current->fullscreen);
		break;
	case Close:
		if (c)
			swc_window_close(c->window);
		break;
	case Quit: wl_display_terminate(display); break;
	}
}

static void
scroll(void *data, uint32_t time, uint32_t axis, int32_t delta)
{
	int i = axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL;
	(void)data;
	if (!delta || time - wheel[i].time > 250 || (delta < 0) != (wheel[i].delta < 0))
		wheel[i].delta = 0;
	wheel[i].time = time;
	wheel[i].delta += delta;
	if (wheel[i].delta >= 120 || wheel[i].delta <= -120) {
		step(wheel[i].delta > 0 ? +1 : -1, false);
		wheel[i].delta %= 120;
		wheel[!i].delta = 0;
	}
}

static void
deactivate(void)
{
	cancel_drag();
	cancel_swipe();
	memset(wheel, 0, sizeof wheel);
	compat_release_buttons();
}

static void
new_device(struct libinput_device *device)
{
	if (libinput_device_config_tap_get_finger_count(device))
		libinput_device_config_tap_set_enabled(device, LIBINPUT_CONFIG_TAP_ENABLED);
}

static int
handle_signal(int sig, void *data)
{
	(void)data;
	if (sig == SIGCHLD) {
		reap_children();
	} else if (sig == SIGUSR1 || sig == SIGUSR2) {
		step(sig == SIGUSR1 ? -1 : +1, false);
	} else {
		wl_display_terminate(display);
	}
	return 0;
}

static void
handle_new_screen(struct swc_screen *screen)
{
	new_screen(screen);
	if (bar_waiting_for_output) {
		bar_waiting_for_output = false;
		start_bar(wl_display_get_event_loop(display));
	}
}

int
main(int argc, char **argv)
{
	static struct pointer_handler motion = { .motion = pointer_motion };
	static const struct swc_manager manager = {
		.new_screen = handle_new_screen, .new_window = new_window, .new_device = new_device,
		.deactivate = deactivate,
	};
	const int signals[] = { SIGCHLD, SIGINT, SIGTERM, SIGHUP, SIGUSR1, SIGUSR2 };
	struct wl_event_source *sources[LEN(signals)] = {0};
	struct wl_event_loop *loop;
	int status = EXIT_FAILURE;
	const char *socket;

	if (argc == 2 && !strcmp(argv[1], "-v")) {
		puts("mare " VERSION);
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "-h")) {
		puts("mare [-h|-v] [program [arguments...]]");
		return 0;
	}
	if (!getenv("XKB_DEFAULT_LAYOUT")) {
		setenv("XKB_DEFAULT_LAYOUT", LAYOUT, 1);
		setenv("XKB_DEFAULT_VARIANT", VARIANT, 0);
	}
	display = wl_display_create();
	if (!display || !(socket = wl_display_add_socket_auto(display))) {
		perror("mare: Wayland");
		if (display)
			wl_display_destroy(display);
		return EXIT_FAILURE;
	}
	loop = wl_display_get_event_loop(display);
	layout_init(loop);
	if (!compat_initialize(display, loop, &manager, &motion)) {
		fputs("mare: falha ao iniciar a sessão gráfica\n", stderr);
		layout_finish();
		wl_display_destroy(display);
		return EXIT_FAILURE;
	}
	if (!workspaces_init(display))
		fputs("mare: falha ao anunciar workspaces na barra\n", stderr);
	drag_timer = wl_event_loop_add_timer(loop, drag_motion, NULL);
	if (!drag_timer) {
		perror("mare: drag timer");
		goto done;
	}
	for (size_t i = 0; i < LEN(signals); ++i) {
		sources[i] = wl_event_loop_add_signal(loop, signals[i], handle_signal, NULL);
		if (!sources[i]) {
			perror("mare: sinal");
			goto done;
		}
	}
	for (size_t i = 0; i < LEN(keys); ++i) {
		if (swc_add_binding(SWC_BINDING_KEY, keys[i].mods, keys[i].sym,
		                    key, (void *)&keys[i]) < 0) {
			fprintf(stderr, "mare: falha ao registrar atalho %zu\n", i);
			goto done;
		}
	}
	if (swc_add_binding(SWC_BINDING_BUTTON, MOD, BTN_LEFT, button, NULL) < 0 ||
	    swc_add_binding(SWC_BINDING_BUTTON, MOD, BTN_RIGHT, button, NULL) < 0) {
		fputs("mare: falha ao registrar arrasto\n", stderr);
		goto done;
	}
	if (swc_add_axis_binding(MOD, WL_POINTER_AXIS_VERTICAL_SCROLL, scroll, NULL) < 0 ||
	    swc_add_axis_binding(MOD, WL_POINTER_AXIS_HORIZONTAL_SCROLL, scroll, NULL) < 0) {
		fputs("mare: falha ao registrar rolagem\n", stderr);
		goto done;
	}

	unsetenv("DISPLAY");
	unsetenv("WAYLAND_SOCKET");
	unsetenv("SWAYSOCK");
	setenv("WAYLAND_DISPLAY", socket, 1);
	setenv("XDG_SESSION_TYPE", "wayland", 1);
	setenv("XDG_CURRENT_DESKTOP", "mare", 1);
	setenv("XDG_SESSION_DESKTOP", "mare", 1);
	fprintf(stderr, "mare: WAYLAND_DISPLAY=%s\n", socket);
	if (current)
		start_bar(loop);
	else
		bar_waiting_for_output = true;
	if (argc > 1)
		launch(argv + 1);
	wl_display_run(display);
	stop_bar();
	status = EXIT_SUCCESS;
#ifdef ENABLE_DRM
	if (seat_failed())
		status = EXIT_FAILURE;
#endif
done:
	wl_display_destroy_clients(display);
	wl_list_remove(&motion.link);
	if (drag_timer)
		wl_event_source_remove(drag_timer);
	for (size_t i = 0; i < LEN(signals); ++i)
		if (sources[i])
			wl_event_source_remove(sources[i]);
	swc_finalize();
	layout_finish();
	wl_display_destroy(display);
	return status;
}
