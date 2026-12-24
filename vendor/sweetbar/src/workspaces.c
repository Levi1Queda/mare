#include <stdio.h>
#include <stdlib.h>
#include "bar.h"

typedef struct ext_workspace_manager_v1 Manager;
typedef struct ext_workspace_group_handle_v1 Group;
typedef struct ext_workspace_handle_v1 Handle;

struct group {
	struct wl_list link;
	Group *handle;
};

static Manager *manager;
static struct wl_list groups = { &groups, &groups };
struct wl_list spaces = { &spaces, &spaces };

static void
name(void *data, Handle *handle, const char *value)
{
	struct space *s = data;
	(void)handle;
	snprintf(s->name, sizeof s->name, "%s", value);
}

static void
state(void *data, Handle *handle, uint32_t flags)
{
	struct space *s = data;
	(void)handle;
	s->active = flags & EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE;
	s->hidden = flags & EXT_WORKSPACE_HANDLE_V1_STATE_HIDDEN;
}

static void
capabilities(void *data, Handle *handle, uint32_t flags)
{
	struct space *s = data;
	(void)handle;
	s->can_activate = flags & EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE;
}

static void
removed(void *data, Handle *handle)
{
	struct space *s = data;
	wl_list_remove(&s->link);
	ext_workspace_handle_v1_destroy(handle);
	free(s);
}

static void ignore_id(void *d, Handle *h, const char *id) { (void)d; (void)h; (void)id; }
static void ignore_coords(void *d, Handle *h, struct wl_array *a) { (void)d; (void)h; (void)a; }
static void ignore_caps(void *d, Group *g, uint32_t flags) { (void)d; (void)g; (void)flags; }

static void
workspace(void *data, Manager *m, Handle *handle)
{
	static const struct ext_workspace_handle_v1_listener listener = {
		.id = ignore_id, .name = name, .coordinates = ignore_coords,
		.state = state, .capabilities = capabilities, .removed = removed,
	};
	struct space *s = calloc(1, sizeof *s);
	(void)data;
	(void)m;
	if (!s)
		exit(EXIT_FAILURE);
	s->handle = handle;
	s->id = wl_proxy_get_id((struct wl_proxy *)handle);
	wl_list_insert(spaces.prev, &s->link);
	ext_workspace_handle_v1_add_listener(handle, &listener, s);
}

static void
output_enter(void *data, Group *group, struct wl_output *output)
{
	(void)data;
	if (output) {
		struct output *out = wl_output_get_user_data(output);
		out->group = group;
	}
}

static void
output_leave(void *data, Group *group, struct wl_output *output)
{
	(void)data;
	if (output) {
		struct output *out = wl_output_get_user_data(output);
		if (out->group == group)
			out->group = NULL;
	}
}

static void
workspace_enter(void *data, Group *group, Handle *handle)
{
	struct space *s = ext_workspace_handle_v1_get_user_data(handle);
	(void)data;
	s->group = group;
}

static void
workspace_leave(void *data, Group *group, Handle *handle)
{
	struct space *s = ext_workspace_handle_v1_get_user_data(handle);
	(void)data;
	if (s->group == group)
		s->group = NULL;
}

static void
group_removed(void *data, Group *handle)
{
	struct group *g = data;
	struct space *s;
	struct output *out;
	wl_list_for_each(s, &spaces, link)
		if (s->group == handle)
			s->group = NULL;
	wl_list_for_each(out, &outputs, link)
		if (out->group == handle)
			out->group = NULL;
	wl_list_remove(&g->link);
	ext_workspace_group_handle_v1_destroy(handle);
	free(g);
}

static void
workspace_group(void *data, Manager *m, Group *handle)
{
	static const struct ext_workspace_group_handle_v1_listener listener = {
		.capabilities = ignore_caps, .output_enter = output_enter, .output_leave = output_leave,
		.workspace_enter = workspace_enter, .workspace_leave = workspace_leave, .removed = group_removed,
	};
	struct group *g = calloc(1, sizeof *g);
	(void)data;
	(void)m;
	if (!g)
		exit(EXIT_FAILURE);
	g->handle = handle;
	wl_list_insert(&groups, &g->link);
	ext_workspace_group_handle_v1_add_listener(handle, &listener, g);
}

static void
done(void *data, Manager *m)
{
	(void)data;
	(void)m;
	invalidate();
}

static void
finished(void *data, Manager *m)
{
	(void)data;
	(void)m;
	workspace_finish();
	invalidate();
}

void
workspace_bind(struct wl_registry *registry, uint32_t name)
{
	static const struct ext_workspace_manager_v1_listener listener = {
		.workspace_group = workspace_group, .workspace = workspace, .done = done, .finished = finished,
	};
	manager = wl_registry_bind(registry, name, &ext_workspace_manager_v1_interface, 1);
	ext_workspace_manager_v1_add_listener(manager, &listener, NULL);
}

void
workspace_activate(uint32_t id)
{
	struct space *s;
	wl_list_for_each(s, &spaces, link) {
		if (s->id == id && s->can_activate && !s->active) {
			ext_workspace_handle_v1_activate(s->handle);
			ext_workspace_manager_v1_commit(manager);
			return;
		}
	}
}

void
workspace_finish(void)
{
	struct space *s, *next;
	struct group *g, *tmp;
	wl_list_for_each_safe(s, next, &spaces, link)
		removed(s, s->handle);
	wl_list_for_each_safe(g, tmp, &groups, link)
		group_removed(g, g->handle);
	if (manager)
		ext_workspace_manager_v1_destroy(manager);
	manager = NULL;
}
