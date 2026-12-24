/* A persistent Wayland client for the hotplug test. Query it only after the
 * compositor has processed the corresponding keyboard or monitor command. */
#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>
#include "ext-workspace-client.h"

typedef struct ext_workspace_manager_v1 Manager;
typedef struct ext_workspace_group_handle_v1 Group;
typedef struct ext_workspace_handle_v1 Handle;

static Manager *manager;
static struct {
	uint32_t name;
	struct wl_output *output;
	Group *group;
} outputs[2];
static struct space {
	Handle *handle;
	Group *group;
	int number;
	bool active;
} spaces[18];
static int groups;
static bool complete;

static void
name(void *data, Handle *handle, const char *value)
{
	struct space *s = data;
	assert(s->handle == handle);
	s->number = atoi(value);
	assert(s->number >= 1 && s->number <= 9);
}

static void
state(void *data, Handle *handle, uint32_t flags)
{
	struct space *s = data;
	assert(s->handle == handle);
	s->active = flags & EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE;
	complete = false;
}

static void
removed(void *data, Handle *handle)
{
	struct space *s = data;
	assert(s->handle == handle && !s->group);
	*s = (struct space){0};
	ext_workspace_handle_v1_destroy(handle);
	complete = false;
}

static void
caps(void *data, Handle *handle, uint32_t flags)
{
	(void)data;
	(void)handle;
	assert(flags & EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE);
}

static void
workspace(void *data, Manager *m, Handle *handle)
{
	static const struct ext_workspace_handle_v1_listener listener = {
		.name = name, .state = state, .capabilities = caps, .removed = removed,
	};
	(void)data;
	assert(m == manager);
	for (int i = 0; i < 18; ++i) {
		if (spaces[i].handle)
			continue;
		spaces[i].handle = handle;
		ext_workspace_handle_v1_add_listener(handle, &listener, &spaces[i]);
		return;
	}
	abort();
}

static void
output_enter(void *data, Group *g, struct wl_output *output)
{
	(void)data;
	Group **slot = wl_output_get_user_data(output);
	assert(!*slot);
	*slot = g;
	complete = false;
}

static void
output_leave(void *data, Group *g, struct wl_output *output)
{
	(void)data;
	Group **slot = wl_output_get_user_data(output);
	assert(*slot == g);
	*slot = NULL;
	complete = false;
}

static void
enter(void *data, Group *g, Handle *h)
{
	(void)data;
	struct space *s = ext_workspace_handle_v1_get_user_data(h);
	assert(!s->group);
	s->group = g;
	complete = false;
}

static void
leave(void *data, Group *g, Handle *h)
{
	(void)data;
	struct space *s = ext_workspace_handle_v1_get_user_data(h);
	assert(s->group == g);
	s->group = NULL;
	complete = false;
}

static void
group_removed(void *data, Group *g)
{
	(void)data;
	for (int i = 0; i < 18; ++i)
		assert(spaces[i].group != g);
	assert(outputs[0].group != g && outputs[1].group != g);
	ext_workspace_group_handle_v1_destroy(g);
	--groups;
	complete = false;
}

static void
group_caps(void *data, Group *g, uint32_t flags)
{
	(void)data;
	(void)g;
	assert(flags == 0);
}

static void
group(void *data, Manager *m, Group *g)
{
	static const struct ext_workspace_group_handle_v1_listener listener = {
		.capabilities = group_caps, .output_enter = output_enter, .output_leave = output_leave,
		.workspace_enter = enter, .workspace_leave = leave, .removed = group_removed,
	};
	(void)data;
	assert(m == manager);
	++groups;
	complete = false;
	ext_workspace_group_handle_v1_add_listener(g, &listener, NULL);
}

static void
done(void *data, Manager *m)
{
	(void)data;
	assert(m == manager);
	complete = true;
}

static void
global(void *data, struct wl_registry *registry, uint32_t id, const char *interface, uint32_t version)
{
	static const struct ext_workspace_manager_v1_listener listener = {
		.workspace_group = group, .workspace = workspace, .done = done,
	};
	(void)data;
	(void)version;
	if (!strcmp(interface, "ext_workspace_manager_v1")) {
		manager = wl_registry_bind(registry, id, &ext_workspace_manager_v1_interface, 1);
		ext_workspace_manager_v1_add_listener(manager, &listener, NULL);
	} else if (!strcmp(interface, "wl_output")) {
		int i = outputs[0].output ? 1 : 0;
		assert(!outputs[i].output);
		outputs[i].name = id;
		outputs[i].output = wl_registry_bind(registry, id, &wl_output_interface, 3);
		wl_output_set_user_data(outputs[i].output, &outputs[i].group);
	}
}

static void
global_remove(void *data, struct wl_registry *registry, uint32_t id)
{
	(void)data;
	(void)registry;
	for (int i = 0; i < 2; ++i) {
		if (outputs[i].output && outputs[i].name == id) {
			assert(!outputs[i].group);
			wl_output_release(outputs[i].output);
			outputs[i].output = NULL;
		}
	}
}

static int
active(Group *g)
{
	int index = 0, mask = 0;
	if (!g)
		return 0;
	for (int i = 0; i < 18; ++i) {
		struct space *s = &spaces[i];
		if (s->group != g)
			continue;
		mask |= 1 << s->number;
		if (s->active) {
			assert(!index);
			index = s->number;
		}
	}
	assert(mask == 0x3fe && index);
	return index;
}

int
main(void)
{
	static const struct wl_registry_listener listener = { global, global_remove };
	struct wl_display *display = wl_display_connect(NULL);
	assert(display);
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &listener, NULL);
	assert(chdir(getenv("XDG_RUNTIME_DIR")) == 0);
	FILE *queries = fopen("queries", "r"), *replies = fopen("replies", "w");
	FILE *columns = fopen(getenv("MARE_COLUMNS"), "r");
	assert(queries && replies && columns);
	assert(fcntl(fileno(columns), F_SETFL, O_NONBLOCK) == 0);
	char line[64], last[64] = "-";
	while (fgetc(queries) == '?') {
		/* Bind globals announced during the first round trip. */
		assert(wl_display_roundtrip(display) >= 0);
		assert(wl_display_roundtrip(display) >= 0);
		assert(complete && manager);
		int count = 0;
		for (int i = 0; i < 18; ++i)
			count += !!spaces[i].handle;
		assert(count == groups * 9);
		int a = active(outputs[0].group), b = active(outputs[1].group);
		assert(!!a + !!b == groups);
		clearerr(columns);
		while (fgets(line, sizeof line, columns)) {
			line[strcspn(line, "\n")] = 0;
			strcpy(last, line);
		}
		fprintf(replies, "%d %d %s\n", a > b ? a : b, a > b ? b : a, last);
		fflush(replies);
	}
	assert(!groups);
	for (int i = 0; i < 2; ++i)
		if (outputs[i].output)
			wl_output_release(outputs[i].output);
	ext_workspace_manager_v1_destroy(manager);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
	fclose(columns);
	fclose(queries);
	fputs("done\n", replies);
	fclose(replies);
	return 0;
}
