/* ext-workspace-v1: one group per monitor, with client-local handles. */
#include <stdio.h>
#include <stdlib.h>
#include "mare.h"
#include "libswc/output.h"
#include "libswc/screen.h"
#include "ext-workspace-server.h"

struct group {
	struct wl_list link;
	struct monitor *monitor;
	struct wl_resource *resource, *handles[WorkspaceCount];
	int active, pending;
};

struct subscription {
	struct wl_list link;
	struct wl_resource *manager;
	struct wl_list groups;
};

static struct wl_list subscriptions = { &subscriptions, &subscriptions };
static bool committing;

static void
send_state(struct group *g, int index)
{
	if (g->handles[index])
		ext_workspace_handle_v1_send_state(g->handles[index],
		    index == g->active ? EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE : 0);
}

void
workspaces_changed(void)
{
	struct subscription *sub;
	if (committing)
		return;
	wl_list_for_each(sub, &subscriptions, link) {
		struct group *g;
		bool changed = false;
		wl_list_for_each(g, &sub->groups, link) {
			int old = g->active;
			if (old == g->monitor->active)
				continue;
			g->active = g->monitor->active;
			send_state(g, old);
			send_state(g, g->active);
			changed = true;
		}
		if (changed)
			ext_workspace_manager_v1_send_done(sub->manager);
	}
}

static void
group_outputs(struct group *g, bool enter)
{
	struct screen *screen = (struct screen *)g->monitor->screen;
	struct output *out;
	struct wl_resource *r;
	if (!g->resource)
		return;
	wl_list_for_each(out, &screen->outputs, link) {
		wl_resource_for_each(r, &out->resources) {
			if (wl_resource_get_client(r) != wl_resource_get_client(g->resource))
				continue;
			if (enter)
				ext_workspace_group_handle_v1_send_output_enter(g->resource, r);
			else
				ext_workspace_group_handle_v1_send_output_leave(g->resource, r);
		}
	}
}

/* Clients can destroy these resources after removal or manager shutdown. */
static void
free_group(struct group *g)
{
	if (g->resource)
		wl_resource_set_user_data(g->resource, NULL);
	for (int i = 0; i < WorkspaceCount; ++i)
		if (g->handles[i])
			wl_resource_set_user_data(g->handles[i], NULL);
	wl_list_remove(&g->link);
	free(g);
}

void
workspace_remove(struct monitor *m)
{
	struct subscription *sub;
	wl_list_for_each(sub, &subscriptions, link) {
		struct group *g;
		wl_list_for_each(g, &sub->groups, link) {
			if (g->monitor != m)
				continue;
			group_outputs(g, false);
			for (int j = 0; j < WorkspaceCount; ++j) {
				if (!g->handles[j])
					continue;
				if (g->resource)
					ext_workspace_group_handle_v1_send_workspace_leave(g->resource, g->handles[j]);
				ext_workspace_handle_v1_send_removed(g->handles[j]);
			}
			if (g->resource)
				ext_workspace_group_handle_v1_send_removed(g->resource);
			ext_workspace_manager_v1_send_done(sub->manager);
			free_group(g);
			break;
		}
	}
}

/* Some clients bind wl_output after the workspace manager. */
void
workspace_output_bound(struct swc_screen *screen, struct wl_resource *output)
{
	struct subscription *sub;
	wl_list_for_each(sub, &subscriptions, link) {
		struct group *g;
		if (wl_resource_get_client(sub->manager) != wl_resource_get_client(output))
			continue;
		wl_list_for_each(g, &sub->groups, link) {
			if (g->resource && g->monitor->screen == screen) {
				ext_workspace_group_handle_v1_send_output_enter(g->resource, output);
				ext_workspace_manager_v1_send_done(sub->manager);
			}
		}
	}
}

static void
activate(struct wl_client *client, struct wl_resource *resource)
{
	struct group *g = wl_resource_get_user_data(resource);
	(void)client;
	if (!g)
		return;
	for (int i = 0; i < WorkspaceCount; ++i)
		if (g->handles[i] == resource)
			g->pending = i;
}

static void
commit(struct wl_client *client, struct wl_resource *manager)
{
	struct subscription *sub = wl_resource_get_user_data(manager);
	struct group *g;
	(void)client;
	committing = true;
	wl_list_for_each(g, &sub->groups, link) {
		if (g->pending >= 0) {
			switch_workspace(g->monitor, g->pending, false);
			g->pending = -1;
		}
	}
	committing = false;
	workspaces_changed();
}

static void
release_handle(struct wl_resource *resource)
{
	struct group *g = wl_resource_get_user_data(resource);
	if (!g)
		return;
	if (g->resource == resource)
		g->resource = NULL;
	for (int i = 0; i < WorkspaceCount; ++i)
		if (g->handles[i] == resource)
			g->handles[i] = NULL;
}

static void
unsubscribe(struct wl_resource *manager)
{
	struct subscription *sub = wl_resource_get_user_data(manager);
	struct group *g, *next;
	wl_list_for_each_safe(g, next, &sub->groups, link)
		free_group(g);
	wl_list_remove(&sub->link);
	free(sub);
}

static void
stop(struct wl_client *client, struct wl_resource *manager)
{
	(void)client;
	ext_workspace_manager_v1_send_finished(manager);
	wl_resource_destroy(manager);
}

static void
destroy(struct wl_client *client, struct wl_resource *resource)
{
	(void)client;
	wl_resource_destroy(resource);
}

/* Fixed groups only support activation. Unsupported requests are ignored. */
static void
ignore(struct wl_client *client, struct wl_resource *resource)
{
	(void)client;
	(void)resource;
}

static void
ignore_create(struct wl_client *client, struct wl_resource *resource, const char *name)
{
	(void)name;
	ignore(client, resource);
}

static void
ignore_assign(struct wl_client *client, struct wl_resource *resource, struct wl_resource *group)
{
	(void)group;
	ignore(client, resource);
}

static bool
announce_group(struct subscription *sub, struct monitor *m)
{
	static const struct ext_workspace_group_handle_v1_interface group_impl = {
		.destroy = destroy, .create_workspace = ignore_create,
	};
	static const struct ext_workspace_handle_v1_interface handle_impl = {
		.destroy = destroy, .activate = activate, .deactivate = ignore,
		.assign = ignore_assign, .remove = ignore,
	};
	struct wl_resource *manager = sub->manager;
	struct wl_client *client = wl_resource_get_client(manager);
	struct group *g = calloc(1, sizeof *g);
	struct wl_resource *r;
	if (!g)
		return false;
	wl_list_insert(sub->groups.prev, &g->link);
	g->monitor = m;
	g->active = m->active;
	g->pending = -1;
	g->resource = wl_resource_create(client, &ext_workspace_group_handle_v1_interface, 1, 0);
	if (!g->resource)
		goto fail;
	wl_resource_set_implementation(g->resource, &group_impl, g, release_handle);
	ext_workspace_manager_v1_send_workspace_group(manager, g->resource);
	ext_workspace_group_handle_v1_send_capabilities(g->resource, 0);
	group_outputs(g, true);
	for (int i = 0; i < WorkspaceCount; ++i) {
		char name[12];
		r = wl_resource_create(client, &ext_workspace_handle_v1_interface, 1, 0);
		if (!r)
			goto fail;
		g->handles[i] = r;
		wl_resource_set_implementation(r, &handle_impl, g, release_handle);
		ext_workspace_manager_v1_send_workspace(manager, r);
		snprintf(name, sizeof name, "%d", i + 1);
		ext_workspace_handle_v1_send_name(r, name);
		ext_workspace_handle_v1_send_capabilities(r,
		    EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE);
		send_state(g, i);
		ext_workspace_group_handle_v1_send_workspace_enter(g->resource, r);
	}
	return true;
fail:
	free_group(g);
	return false;
}

void
workspace_add(struct monitor *m)
{
	struct subscription *sub;
	wl_list_for_each(sub, &subscriptions, link) {
		if (announce_group(sub, m))
			ext_workspace_manager_v1_send_done(sub->manager);
		else
			wl_resource_post_no_memory(sub->manager);
	}
}

static void
bind_manager(struct wl_client *client, void *data, uint32_t version, uint32_t id)
{
	static const struct ext_workspace_manager_v1_interface manager_impl = {
		.commit = commit, .stop = stop,
	};
	struct monitor *m;
	struct subscription *sub = calloc(1, sizeof *sub);
	(void)data;
	if (!sub)
		goto fail;
	sub->manager = wl_resource_create(client, &ext_workspace_manager_v1_interface, version, id);
	if (!sub->manager) {
		free(sub);
		goto fail;
	}
	wl_list_init(&sub->groups);
	wl_resource_set_implementation(sub->manager, &manager_impl, sub, unsubscribe);
	wl_list_insert(&subscriptions, &sub->link);
	wl_list_for_each(m, &monitors, link)
		if (!announce_group(sub, m))
			goto fail;
	ext_workspace_manager_v1_send_done(sub->manager);
	return;
fail:
	wl_client_post_no_memory(client);
}

bool
workspaces_init(struct wl_display *display)
{
	return wl_global_create(display, &ext_workspace_manager_v1_interface, 1, NULL, bind_manager) != NULL;
}
