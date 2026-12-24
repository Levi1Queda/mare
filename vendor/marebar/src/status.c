#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "bar.h"
#include "config.h"

struct status status;
enum module layout[Zones][Modules + 1];

bool
parse_layout(void)
{
	static const char *names[Modules][2] = {
		[Menu] = { "menu" },
		[Spaces] = { "workspaces", "areas" },
		[Columns] = { "columns", "colunas" },
		[Status] = { "status" },
		[Network] = { "network", "rede" },
		[Battery] = { "battery", "bateria" },
		[Clock] = { "clock", "relogio" },
	};
	bool seen[Modules] = {0};
	for (int z = 0; z < Zones; ++z) {
		const char *s = cfg.layout[z];
		int n = 0;
		while (*s) {
			size_t len = strcspn(s, ",");
			int i;
			for (i = 0; i < Modules; ++i) {
				const char *name = names[i][0], *alias = names[i][1];
				if ((strlen(name) == len && !strncmp(name, s, len)) ||
				    (alias && strlen(alias) == len && !strncmp(alias, s, len)))
					break;
			}
			if (i == Modules || seen[i])
				return false;
			seen[i] = true;
			layout[z][n++] = i;
			s += len;
			if (*s) {
				++s;
				if (!*s)
					return false;
			}
		}
		layout[z][n] = Modules;
	}
	return true;
}

bool
enabled(enum module module)
{
	for (int z = 0; z < Zones; ++z)
		for (int i = 0; layout[z][i] != Modules; ++i)
			if (layout[z][i] == module)
				return true;
	return false;
}

static bool
line(struct stream *s, enum source source)
{
	s->line[s->used] = 0;
	s->used = 0;
	if (source == ColumnsPipe) {
		char *end;
		long index = strtol(s->line, &end, 10);
		if (end == s->line || *end != ' ')
			return false;
		char *start = end + 1;
		long total = strtol(start, &end, 10);
		if (end == start || *end || index < 0 || index > total || total > INT_MAX)
			return false;
		if (index == status.current && total == status.total)
			return false;
		status.current = index;
		status.total = total;
	} else {
		if (!strcmp(status.text, s->line))
			return false;
		strcpy(status.text, s->line);
	}
	return true;
}

/* One bounded read per poll cycle, including when a producer floods stdin. */
bool
read_stream(struct stream *s, enum source source)
{
	char buf[4096];
	ssize_t n = read(s->fd, buf, sizeof buf);
	bool changed = false;
	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return false;
	if (n <= 0) {
		close(s->fd);
		s->fd = -1;
		if (source == ColumnsPipe) {
			s->used = 0;
			return false;
		}
		return s->used && line(s, source);
	}
	for (ssize_t i = 0; i < n; ++i) {
		if (buf[i] == '\n')
			changed |= line(s, source);
		else if ((unsigned char)buf[i] >= ' ' && s->used < sizeof s->line - 1)
			s->line[s->used++] = buf[i];
	}
	return changed;
}

bool
update_clock(time_t now)
{
	struct tm tm;
	char text[sizeof status.clock];
	if (!enabled(Clock) || !localtime_r(&now, &tm) ||
	    !strftime(text, sizeof text, cfg.clock[status.date], &tm) ||
	    !strcmp(status.clock, text))
		return false;
	strcpy(status.clock, text);
	return true;
}

static bool
attribute(const char *dir, const char *name, const char *key, char value[64])
{
	char path[PATH_MAX];
	snprintf(path, sizeof path, "%s/%s/%s", dir, name, key);
	FILE *f = fopen(path, "r");
	if (!f)
		return false;
	bool ok = fgets(value, 64, f) != NULL;
	fclose(f);
	if (ok)
		value[strcspn(value, "\n")] = 0;
	return ok;
}

static void
battery(void)
{
	const char *path = "/sys/class/power_supply";
	DIR *dir = opendir(path);
	struct dirent *e;
	char value[64];
	status.battery[0] = 0;
	status.low = false;
	if (!dir)
		return;
	while ((e = readdir(dir))) {
		const char *name = e->d_name;
		if (*name == '.' || !attribute(path, name, "type", value) ||
		    strcmp(value, "Battery") || !attribute(path, name, "capacity", value))
			continue;
		int level = atoi(value);
		bool charging = attribute(path, name, "status", value) && !strcmp(value, "Charging");
		status.low = !charging && level <= 25;
		snprintf(status.battery, sizeof status.battery, "%s %d%%", charging ? "+" : "bat", level);
		break;
	}
	closedir(dir);
}

static void
network(void)
{
	const char *path = "/sys/class/net";
	DIR *dir = opendir(path);
	struct dirent *e;
	char value[64], file[PATH_MAX];
	strcpy(status.network, "offline");
	status.offline = true;
	if (!dir)
		return;
	while ((e = readdir(dir))) {
		const char *name = e->d_name;
		if (*name == '.' || !strcmp(name, "lo"))
			continue;
		snprintf(file, sizeof file, "%s/%s/device", path, name);
		if (access(file, F_OK) || !attribute(path, name, "operstate", value) ||
		    strcmp(value, "up"))
			continue;
		snprintf(file, sizeof file, "%s/%s/wireless", path, name);
		strcpy(status.network, access(file, F_OK) ? "wired" : "wifi");
		status.offline = false;
		break;
	}
	closedir(dir);
}

bool
update_system(void)
{
	struct status old = status;
	if (enabled(Network))
		network();
	if (enabled(Battery))
		battery();
	return strcmp(old.network, status.network) || strcmp(old.battery, status.battery);
}

static void
launch(const char *command)
{
	if (!command || !*command)
		return;
	sigset_t mask;
	pid_t pid = fork();
	if (pid < 0)
		perror("marebar: fork");
	if (pid)
		return;
	sigemptyset(&mask);
	sigprocmask(SIG_SETMASK, &mask, NULL);
	signal(SIGCHLD, SIG_DFL);
	setsid();
	if (cfg.stdin_status && !freopen("/dev/null", "r", stdin))
		_exit(127);
	execl("/bin/sh", "sh", "-c", command, (char *)NULL);
	perror("marebar: action");
	_exit(127);
}

void
action(struct hit hit, int button)
{
	if (hit.module == Columns && (button == 4 || button == 5)) {
		const char *s = getenv("MARE_PID");
		char *end;
		if (s) {
			long pid = strtol(s, &end, 10);
			if (!*end && pid > 1 && pid <= INT_MAX)
				kill((pid_t)pid, button == 4 ? SIGUSR1 : SIGUSR2);
		}
	} else if ((hit.module == Menu || hit.module == Columns) && button == 3) {
		launch(cfg.terminal);
	} else if (button == 1) {
		switch (hit.module) {
		case Spaces: workspace_activate(hit.id); break;
		case Menu: case Columns: launch(cfg.menu); break;
		case Network: launch(cfg.network); break;
		case Status: launch(cfg.custom); break;
		case Clock:
			status.date = !status.date;
			update_clock(time(NULL));
			invalidate();
			break;
		default: break;
		}
	}
}
