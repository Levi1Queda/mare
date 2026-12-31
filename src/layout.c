#define _POSIX_C_SOURCE 200809L
#include <libinput.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "compat.h"
#include "libswc/compositor.h"
#include "libswc/screen.h"
#include "libswc/window.h"

struct appearance {
	int gap, border, outer;
	uint32_t scroll_ms, active, inactive, frame;
	const struct placement *windows;
	size_t count;
};
#include "config/layout.h"

struct wl_list monitors;
struct strip *current;
static struct wl_event_loop *loop;
static struct strip *origin;
/* Keep the last monitor's strips alive while there is no output. */
static struct monitor *parked;

void
layout_init(struct wl_event_loop *event_loop)
{
	loop = event_loop;
	wl_list_init(&monitors);
}

void
layout_finish(void)
{
	free(parked);
}

static void *
alloc(size_t size)
{
	void *p = calloc(1, size);
	if (!p) {
		perror("mare: calloc");
		exit(EXIT_FAILURE);
	}
	return p;
}

static uint32_t
now(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000u + t.tv_nsec / 1000000;
}

static struct column *
neighbor(struct column *c, int dir)
{
	struct wl_list *p = dir > 0 ? c->link.next : c->link.prev;
	return p == &c->strip->columns ? NULL : wl_container_of(p, c, link);
}

static void
hide(struct column *c)
{
	if (!c->visible)
		return;
	swc_window_hide(c->window);
	c->visible = false;
}

/* The fork also raises the window's subsurfaces in their committed order. */
static void
raise_column(struct column *c)
{
	raise_window(((struct window *)c->window)->view);
}

static void
raise_floats(struct strip *s)
{
	struct column *c;
	if (!s->floats || s->fullscreen || s->maximized)
		return;
	wl_list_for_each(c, &s->columns, link)
		if (c->floating && c->visible && c != s->focus)
			raise_column(c);
	if (s->focus && s->focus->floating)
		raise_column(s->focus);
}

static void
paint(struct strip *s)
{
	struct column *c = s->first;
	struct swc_rectangle a = s->monitor->screen->usable_geometry;
	bool shown_tile = false;
	int width = a.width;
	int border = style.border + style.outer;

	/* On a linear strip, revisit only the span of the old and new viewports. */
	bool linear = !style.count && !s->floats && !s->fullscreen && !s->maximized;
	bool scrolling = linear && c;
	int right = (s->offset > s->painted_offset ? s->offset : s->painted_offset) + width;
	if (scrolling) {
		while (c->x > s->offset && c->link.prev != &s->columns)
			c = neighbor(c, -1);
	} else if (!wl_list_empty(&s->columns)) {
		c = wl_container_of(s->columns.next, c, link);
	}
	s->first = NULL;
	s->painted_offset = s->offset;
	for (; c; c = neighbor(c, +1)) {
		if (scrolling && c->x >= right)
			break;
		if (linear && !s->first && c->x + c->width > s->offset)
			s->first = c;
		int x = c->floating ? c->box.x : c->x - s->offset;
		int y = c->floating ? c->box.y : c->y;
		if (s->fullscreen || s->maximized) {
			if (c != s->focus) {
				hide(c);
				continue;
			}
			x = y = s->fullscreen ? -border : 0;
		} else if (!c->floating && (x >= width || x + c->width <= 0)) {
			hide(c);
			continue;
		}
		swc_window_set_position(c->window, a.x + x + border, a.y + y + border);
		if (!c->visible) {
			/* Transfers hide the old view before mapping it on its new output. */
			struct window *w = (struct window *)c->window;
			w->view->base.screen_limit = screen_mask((struct screen *)s->monitor->screen);
			swc_window_show(c->window);
			c->visible = true;
			shown_tile |= !c->floating;
		}
	}
	if (shown_tile)
		raise_floats(s);
}

static int
animate(void *data)
{
	struct monitor *m = data;
	struct strip *s = &m->spaces[m->active];
	int previous = s->offset;
	uint32_t elapsed = now() - s->start;
	if (elapsed < style.scroll_ms) {
		double t = 1.0 - (double)elapsed / style.scroll_ms;
		s->offset = s->target + lround((s->from - s->target) * t * t * t);
		wl_event_source_timer_update(m->timer, 16);
	} else {
		m->animating = false;
		s->offset = s->target;
	}
	if (s->offset != previous)
		paint(s);
	return 0;
}

/* Smallest displacement that shows the whole column, gaps included. */
static int
reveal(struct column *c, int offset)
{
	int right = c->x + c->width + style.gap - (int)c->strip->monitor->screen->usable_geometry.width;
	if (offset > c->x - style.gap)
		return c->x - style.gap;
	return offset < right ? right : offset;
}

static void
stop_animation(struct monitor *m)
{
	if (!m->animating)
		return;
	wl_event_source_timer_update(m->timer, 0);
	m->animating = false;
}

static void
slide(struct strip *s, int target)
{
	struct monitor *m = s->monitor;
	bool animate = s->focus && !s->fullscreen && !s->maximized && style.scroll_ms && target != s->offset;
	if (animate && m->animating && target == s->target)
		return;
	s->target = target;
	if (animate) {
		s->from = s->offset;
		s->start = now();
		if (wl_event_source_timer_update(m->timer, 1) == 0) {
			m->animating = true;
			return;
		}
	}
	stop_animation(m);
	s->offset = target;
}

/* Respect client minimums and explicit column sizing before using a preset. */
static bool
use_placements(struct strip *s, int width, int height, int border)
{
	struct column *c;
	size_t i = 0;
	wl_list_for_each(c, &s->columns, link) {
		if (c->floating)
			continue;
		if (i >= style.count || c->preset || c->manual_width)
			return false;
		const struct placement *p = &style.windows[i++];
		int w = p->width * width / 1920 - 2 * border;
		int h = p->height * height / 1080 - 2 * border;
		if (w < 1 || h < 1 || (unsigned)w < c->window->min_width ||
		    (unsigned)h < c->window->min_height)
			return false;
	}
	return i > 0;
}

static int
column_size(int size, uint32_t minimum, int limit, int border)
{
	if (size > limit)
		size = limit;
	if (size <= 2 * border)
		size = 2 * border + 1;
	if (minimum <= (unsigned)(size - 2 * border) || limit <= 2 * border)
		return size;
	return minimum > (unsigned)(limit - 2 * border) ? limit : (int)minimum + 2 * border;
}

static int
clamp_position(int pos, int limit)
{
	if (pos < 0 || limit < 0)
		return 0;
	return pos > limit ? limit : pos;
}

static void
fit_box(struct column *c, int width, int height, int border)
{
	struct placement *p = &c->box;
	p->width = column_size(p->width, c->window->min_width, width, border);
	p->height = column_size(p->height, c->window->min_height, height, border);
	p->x = clamp_position(p->x, width - p->width);
	p->y = clamp_position(p->y, height - p->height);
}

/* Column positions are permanent strip coordinates. Only the viewport moves. */
static void
arrange(struct strip *s)
{
	struct monitor *m = s->monitor;
	if (!m->screen || s != &m->spaces[m->active])
		return;
	if (m->arrange_idle) {
		wl_event_source_remove(m->arrange_idle);
		m->arrange_idle = NULL;
	}
	struct column *c;
	int width = m->screen->usable_geometry.width;
	int height = m->screen->usable_geometry.height;
	int border = style.border + style.outer;
	bool placed = style.count && use_placements(s, width, height, border);
	int x = style.gap, target = placed ? 0 : s->target;
	int index = 0, total = 0;

	wl_list_for_each(c, &s->columns, link) {
		bool focused = c == s->focus;
		bool full = focused && s->fullscreen;
		int h = height - 2 * style.gap;
		if (c->floating) {
			fit_box(c, width, height, border);
			h = c->box.height;
		} else if (placed) {
			const struct placement *p = &style.windows[total];
			c->x = p->x * width / 1920;
			c->y = p->y * height / 1080;
			c->width = p->width * width / 1920;
			h = p->height * height / 1080;
		} else {
			c->x = x;
			c->y = style.gap;
			c->width = c->manual_width ? c->manual_width :
			           (width - style.gap) * widths[c->preset] / 6 - style.gap;
			/* Reserve the client area plus both borders, up to the output size. */
			c->width = column_size(c->width, c->window->min_width, width, border);
			h = column_size(h, c->window->min_height, height, border);
			x += c->width + style.gap;
		}
		c->index = c->floating ? 0 : ++total;
		if (focused && !c->floating) {
			index = total;
			if (!placed)
				target = reveal(c, target);
		}
		swc_window_set_border(c->window, focused && s == current ? style.active : style.inactive,
		                      full ? 0 : style.border, style.frame, full ? 0 : style.outer);
		int w = c->floating ? c->box.width : c->width;
		if (focused && s->maximized) {
			w = width;
			h = height;
		}
		w -= 2 * border;
		h -= 2 * border;
		swc_window_set_size(c->window, full ? width : w > 0 ? w : 1,
		                    full ? height : h > 0 ? h : 1);
	}
	s->tiles = total;
	s->max_offset = x > width ? x - width : 0;
	if (target > s->max_offset)
		target = s->max_offset;
	if (target < 0)
		target = 0;
	s->first = NULL; /* Geometry or column order may have changed. */
	slide(s, target);
	paint(s);
	if (s == current)
		report_columns(index, index ? total : 0);
}

void
restore_focus(void)
{
	swc_window_focus(current && current->focus ? current->focus->window : NULL);
}

static void
select_column(struct strip *s, struct column *c)
{
	struct strip *old = current;
	if (old == s && s->focus == c) {
		restore_focus();
		return;
	}
	cancel_drag();
	/* New tiles have no index until arrange() computes their geometry. */
	if (old == s && s->focus && c && (c->index || c->floating) &&
	    !s->fullscreen && !s->maximized) {
		swc_window_set_border(s->focus->window, style.inactive, style.border, style.frame, style.outer);
		s->focus = c;
		restore_focus();
		swc_window_set_border(c->window, style.active, style.border, style.frame, style.outer);
		if (c->floating) {
			raise_column(c);
		} else {
			int target = clamp_position(reveal(c, s->target), s->max_offset);
			if (target != s->target) {
				slide(s, target);
				if (!s->monitor->animating)
					paint(s);
			}
		}
		report_columns(c->index, c->floating ? 0 : s->tiles);
		return;
	}
	if (s->focus != c)
		s->maximized = false;
	if (s->fullscreen && s->focus != c) {
		swc_window_set_tiled(s->focus->window);
		s->fullscreen = false;
	}
	current = s;
	s->focus = c;
	if (c && c->floating && c->visible)
		raise_column(c);
	restore_focus();
	if (old && old != s)
		arrange(old);
	arrange(s);
}

void
fullscreen(struct swc_window *window, bool on)
{
	if (!current || !current->focus || current->focus->window != window || current->fullscreen == on)
		return;
	cancel_drag();
	current->fullscreen = on;
	if (on)
		swc_window_set_fullscreen(window, current->monitor->screen);
	else
		swc_window_set_tiled(window);
	arrange(current);
}

static void
detach_column(struct column *c)
{
	struct strip *s = c->strip;
	s->first = NULL;
	s->floats -= c->floating;
	if (s->focus == c) {
		if (s == current)
			cancel_drag();
		s->maximized = false;
		s->fullscreen = false;
		s->focus = neighbor(c, +1);
		if (!s->focus)
			s->focus = neighbor(c, -1);
	}
	wl_list_remove(&c->link);
}

static void
insert_column(struct strip *s, struct column *c)
{
	s->floats += c->floating;
	c->strip = s;
	wl_list_insert(s->focus ? &s->focus->link : &s->columns, &c->link);
}

static void
transfer(struct strip *from, struct strip *dest)
{
	struct column *c = from->focus;
	bool full = from->fullscreen, maximized = from->maximized;
	hide(c);
	detach_column(c);
	if (dest->fullscreen)
		swc_window_set_tiled(dest->focus->window);
	insert_column(dest, c);
	dest->focus = c;
	dest->fullscreen = full;
	dest->maximized = maximized;
}

void
send_column(int index)
{
	struct monitor *m = current->monitor;
	if (!current->focus || index < 0 || index >= WorkspaceCount || index == m->active)
		return;
	transfer(current, &m->spaces[index]);
	restore_focus();
	arrange(current);
}

void
change_monitor(int dir, bool move)
{
	struct monitor *m = current->monitor;
	struct wl_list *link = dir > 0 ? m->link.next : m->link.prev;
	if (link == &monitors)
		link = dir > 0 ? monitors.next : monitors.prev;
	if (link == &m->link || (move && !current->focus))
		return;
	m = wl_container_of(link, m, link);
	struct strip *dest = &m->spaces[m->active];
	if (move)
		transfer(current, dest);
	select_column(dest, dest->focus);
}

void
switch_workspace(struct monitor *m, int index, bool move)
{
	struct strip *old = &m->spaces[m->active];
	struct column *c;
	if (index < 0 || index >= WorkspaceCount || index == m->active || (move && !old->focus))
		return;

	struct strip *dest = &m->spaces[index];
	stop_animation(m);
	old->offset = old->target;
	if (move)
		transfer(old, dest);
	wl_list_for_each(c, &old->columns, link)
		hide(c);

	m->previous = m->active;
	m->active = index;
	if (current == old) {
		cancel_drag();
		current = dest;
		restore_focus();
	}
	arrange(dest);
	workspaces_changed();
}

static void
destroy_column(void *data)
{
	struct column *c = data;
	struct strip *s = c->strip;
	bool focused = s == current && s->focus == c;
	detach_column(c);
	if (focused)
		restore_focus();
	free(c);
	arrange(s);
}

#ifdef HAVE_SWC_CONSTRAINTS
static void
constraints_changed(void *data)
{
	struct column *c = data;
	arrange(c->strip);
}
#endif

static struct monitor *
create_monitor(void)
{
	struct monitor *m = alloc(sizeof *m);
	for (int i = 0; i < WorkspaceCount; ++i) {
		wl_list_init(&m->spaces[i].columns);
		m->spaces[i].monitor = m;
	}
	return m;
}

static const struct swc_window_handler column_handler = {
	.destroy = destroy_column,
#ifdef HAVE_SWC_CONSTRAINTS
	.constraints_changed = constraints_changed,
#endif
};

void
new_window(struct swc_window *window)
{
	if (!current && !parked)
		parked = create_monitor();
	struct strip *s = current ? current : &parked->spaces[parked->active];
	struct column *c = alloc(sizeof *c);

	c->window = window;
	insert_column(s, c);
	swc_window_set_handler(window, &column_handler, c);
	swc_window_set_tiled(window);
	if (current)
		select_column(current, c);
	else if (!s->focus)
		s->focus = c;
}

void
click(struct swc_window *base)
{
	struct window *window = (struct window *)base;
	if (window->handler != &column_handler)
		return;
	struct column *c = window->handler_data;
	struct strip *s = c->strip;
	struct monitor *m = s->monitor;
	if (!m->screen || s != &m->spaces[m->active])
		return;
	if (!c->floating)
		raise_floats(s);
	select_column(s, c);
}

static void
enter_screen(void *data)
{
	struct monitor *m = data;
	struct strip *s = &m->spaces[m->active];
	if (s != current)
		select_column(s, s->focus);
}

static void
resize_screen(void *data)
{
	struct monitor *m = data;
	struct strip *s = &m->spaces[m->active];
	if (s == current)
		cancel_drag();
	arrange(s);
}

static void
merge_strip(struct strip *to, struct strip *from, bool follow)
{
	struct column *c;
	if (wl_list_empty(&from->columns))
		return;
	wl_list_for_each(c, &from->columns, link) {
		hide(c);
		c->strip = to;
	}
	wl_list_insert_list(to->columns.prev, &from->columns);
	to->floats += from->floats;
	to->first = NULL;
	if (follow || !to->focus) {
		if (to->fullscreen)
			swc_window_set_tiled(to->focus->window);
		to->focus = from->focus;
		to->fullscreen = from->fullscreen;
		to->maximized = from->maximized;
	} else if (from->fullscreen) {
		swc_window_set_tiled(from->focus->window);
	}
}

static void
arrange_migrated(void *data)
{
	struct monitor *m = data;
	m->arrange_idle = NULL;
	arrange(&m->spaces[m->active]);
}

static bool
will_remove(struct monitor *m)
{
#ifdef HAVE_SWC_HOTPLUG
	return ((struct screen *)m->screen)->removing;
#else
	(void)m;
	return false;
#endif
}

static struct monitor *
migration_destination(struct monitor *removed)
{
	struct monitor *m;
	if (current && current->monitor != removed && !will_remove(current->monitor))
		return current->monitor;
	wl_list_for_each(m, &monitors, link)
		if (!will_remove(m))
			return m;
	/* With no survivors, keep the active monitor's workspaces parked. */
	return current ? current->monitor : parked;
}

static void
destroy_screen(void *data)
{
	struct monitor *m = data;
	static const struct swc_screen_handler detached;
	bool active = current && current->monitor == m;
	struct column *previous = current ? current->focus : NULL;
	cancel_drag();
	origin = NULL;
	swc_screen_set_handler(m->screen, &detached, NULL);
	workspace_remove(m);
	if (m->timer)
		wl_event_source_remove(m->timer);
	if (m->arrange_idle) {
		wl_event_source_remove(m->arrange_idle);
		m->arrange_idle = NULL;
	}
	wl_list_remove(&m->link);
	struct monitor *dest = migration_destination(m);
	if (dest == m) {
		struct column *c;
		wl_list_for_each(c, &m->spaces[m->active].columns, link)
			hide(c);
		m->screen = NULL;
		m->timer = NULL;
		m->animating = false;
		parked = m;
		current = NULL;
		report_columns(0, 0);
		if (previous && compat_can_restore_window_focus())
			restore_focus();
		return;
	}

	for (int i = 0; i < WorkspaceCount; ++i)
		merge_strip(&dest->spaces[i], &m->spaces[i], active && i == m->active && i == dest->active);
	if (active)
		current = &dest->spaces[dest->active];
	/* Avoid stealing keyboard focus from a layer on a surviving output. */
	if (current && previous != current->focus && compat_can_restore_window_focus())
		restore_focus();
	/* A geometry change can arrange the destination before this runs. */
	if (dest->screen && !will_remove(dest) && !dest->arrange_idle) {
		dest->arrange_idle = wl_event_loop_add_idle(loop, arrange_migrated, dest);
		if (!dest->arrange_idle)
			arrange_migrated(dest);
	}
	free(m);
}

void
new_screen(struct swc_screen *screen)
{
	static const struct swc_screen_handler handler = {
		.destroy = destroy_screen, .entered = enter_screen,
		.usable_geometry_changed = resize_screen,
	};
	struct monitor *m = parked ? parked : create_monitor();
	parked = NULL;
	wl_list_insert(monitors.prev, &m->link);
	m->screen = screen;
	if (style.scroll_ms) {
		m->timer = wl_event_loop_add_timer(loop, animate, m);
		if (!m->timer) {
			perror("mare: timer");
			exit(EXIT_FAILURE);
		}
	}
	swc_screen_set_handler(screen, &handler, m);
	workspace_add(m);
	if (!current) {
		current = &m->spaces[m->active];
		if (current->focus) {
			restore_focus();
			arrange(current);
		}
	}
}

void
step(int dir, bool move)
{
	struct column *c = current ? current->focus : NULL, *other;
	if (!c)
		return;
	if (dir == -2 || dir == 2) {
		struct wl_list *head = &current->columns;
		struct wl_list *end = dir < 0 ? head->next : head->prev;
		other = wl_container_of(end, other, link);
	} else {
		other = neighbor(c, dir);
	}
	if (move && c->floating)
		return;
	while (move && other && other->floating)
		other = neighbor(other, dir == 2 || dir == -2 ? -dir : dir);
	if (!other || c == other)
		return;
	if (move) {
		wl_list_remove(&c->link);
		wl_list_insert(dir > 0 ? &other->link : other->link.prev, &c->link);
		arrange(current);
	} else {
		select_column(current, other);
	}
}

void
center_column(void)
{
	struct column *c = current->focus;
	int width = current->monitor->screen->usable_geometry.width;
	if (c && !current->fullscreen && !current->maximized) {
		if (c->floating) {
			c->box.x = (width - c->box.width) / 2;
			c->box.y = ((int)current->monitor->screen->usable_geometry.height - c->box.height) / 2;
			paint(current);
			return;
		}
		slide(current, c->x - (width - c->width) / 2);
		paint(current);
	}
}

void
resize_column(void)
{
	struct column *c = current->focus;
	if (c && !c->floating && !current->fullscreen && !current->maximized) {
		c->manual_width = 0;
		c->preset = (c->preset + 1) % LEN(widths);
		arrange(current);
	}
}

void
toggle_maximized(void)
{
	if (!current->focus || current->fullscreen)
		return;
	cancel_drag();
	current->maximized = !current->maximized;
	arrange(current);
}

void
toggle_floating(void)
{
	struct column *c = current->focus;
	if (!c || current->fullscreen)
		return;
	cancel_drag();
	current->maximized = false;
	if (!c->box.width) {
		int height = current->monitor->screen->usable_geometry.height;
		c->box = (struct placement){ c->x - current->offset, height / 6,
		                             c->width, 2 * height / 3 };
	}
	c->floating = !c->floating;
	current->floats += c->floating ? 1 : -1;
	hide(c);
	arrange(current);
}

void
move_floating(int dx, int dy)
{
	struct column *c = current->focus;
	if (!c || !c->floating || current->fullscreen || current->maximized)
		return;
	struct swc_rectangle a = current->monitor->screen->usable_geometry;
	int border = style.border + style.outer;
	c->box.x = clamp_position(c->box.x + dx, (int)a.width - c->box.width);
	c->box.y = clamp_position(c->box.y + dy, (int)a.height - c->box.height);
	swc_window_set_position(c->window, a.x + c->box.x + border, a.y + c->box.y + border);
}

void
adjust_size(int dx, int dy)
{
	struct column *c = current->focus;
	if (!c || current->fullscreen || current->maximized)
		return;
	if (c->floating) {
		c->box.width += dx;
		c->box.height += dy;
		struct swc_rectangle a = current->monitor->screen->usable_geometry;
		int border = style.border + style.outer;
		fit_box(c, a.width, a.height, border);
		swc_window_set_size(c->window, c->box.width - 2 * border,
		                    c->box.height - 2 * border);
		swc_window_set_position(c->window, a.x + c->box.x + border, a.y + c->box.y + border);
		return;
	}
	if (!dx)
		return;
	c->manual_width = c->width + dx;
	if (c->manual_width < 1)
		c->manual_width = 1;
	arrange(current);
}

void
cancel_swipe(void)
{
	struct strip *s = origin;
	origin = NULL;
	if (!s || s != &s->monitor->spaces[s->monitor->active])
		return;
	int offset = s->offset;
	slide(s, s->target);
	if (s->offset != offset)
		paint(s);
}

void
swipe(struct libinput_event *event)
{
	struct libinput_event_gesture *g = libinput_event_get_gesture_event(event);
	static double dx, dy;
	struct strip *s = current;
	struct column *next;
	if (!s || libinput_event_gesture_get_finger_count(g) != 3)
		return;
	switch (libinput_event_get_type(event)) {
	case LIBINPUT_EVENT_GESTURE_SWIPE_BEGIN:
		cancel_swipe();
		origin = s;
		dx = dy = 0;
		break;
	case LIBINPUT_EVENT_GESTURE_SWIPE_UPDATE:
		if (s != origin)
			return;
		dx += libinput_event_gesture_get_dx(g);
		dy += libinput_event_gesture_get_dy(g);
		if (!s->focus || s->fullscreen || s->maximized || s->focus->floating)
			return;
		next = neighbor(s->focus, dx < 0 ? +1 : -1);
		if (fabs(dx) > fabs(dy) && next && !next->floating) {
			double t = fmin(1, fabs(dx) / (2.0 * SwipeThreshold));
			int offset = s->target + lround(t * (reveal(next, s->target) - s->target));
			stop_animation(s->monitor);
			if (offset != s->offset) {
				s->offset = offset;
				paint(s);
			}
		}
		break;
	case LIBINPUT_EVENT_GESTURE_SWIPE_END: {
		bool same_strip = s == origin;
		cancel_swipe();
		if (!same_strip || libinput_event_gesture_get_cancelled(g))
			break;
		if (fabs(dy) > fabs(dx) && fabs(dy) >= SwipeThreshold)
			switch_workspace(s->monitor, s->monitor->active + (dy < 0 ? 1 : -1), false);
		else if (!s->fullscreen && fabs(dx) > fabs(dy) && fabs(dx) >= SwipeThreshold)
			step(dx < 0 ? +1 : -1, false);
		break;
	}
	default: break;
	}
}
