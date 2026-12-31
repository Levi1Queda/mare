#ifndef MARE_H
#define MARE_H

#include <sys/types.h>
#include <wayland-server.h>
#include "libswc/swc.h"

#define LEN(a) (sizeof (a) / sizeof *(a))

enum { WorkspaceCount = 9 };

struct libinput_event;

struct placement {
	int x, y, width, height;
};

struct column {
	struct wl_list link;
	struct swc_window *window;
	struct strip *strip;
	size_t preset;
	int x, y, width, manual_width, index;
	struct placement box;
	bool floating, visible;
};

struct strip {
	struct wl_list columns;
	struct monitor *monitor;
	struct column *focus, *first;
	bool fullscreen, maximized;
	int floats, tiles, max_offset;
	int offset, from, target, painted_offset;
	uint32_t start;
};

struct monitor {
	struct wl_list link;
	struct swc_screen *screen;
	struct strip spaces[WorkspaceCount];
	int active, previous;
	bool animating;
	struct wl_event_source *timer, *arrange_idle;
};

void cancel_drag(void);
#ifdef ENABLE_DRM
bool seat_failed(void);
#endif

/* dmabuf.c */
bool dmabuf_init(struct wl_display *display, const char *render_node);

/* layout.c */
extern struct wl_list monitors;
extern struct strip *current;
void layout_init(struct wl_event_loop *loop);
void layout_finish(void);
void new_screen(struct swc_screen *screen);
void new_window(struct swc_window *window);
void restore_focus(void);
void click(struct swc_window *window);
void fullscreen(struct swc_window *window, bool on);
void step(int dir, bool move);
void center_column(void);
void change_monitor(int dir, bool move);
void send_column(int index);
void resize_column(void);
void toggle_maximized(void);
void toggle_floating(void);
void move_floating(int dx, int dy);
void adjust_size(int dx, int dy);
void swipe(struct libinput_event *event);
void cancel_swipe(void);
void switch_workspace(struct monitor *m, int index, bool move);

/* clients.c */
pid_t launch(char **args);
void start_bar(struct wl_event_loop *loop);
void stop_bar(void);
void toggle_bar(struct wl_event_loop *loop);
void reap_children(void);
void report_columns(int index, int total);

/* workspaces.c */
bool workspaces_init(struct wl_display *display);
void workspaces_changed(void);
void workspace_add(struct monitor *m);
void workspace_remove(struct monitor *m);
void workspace_output_bound(struct swc_screen *screen, struct wl_resource *output);

#endif
