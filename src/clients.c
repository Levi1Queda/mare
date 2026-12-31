#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "mare.h"

static char fifo[PATH_MAX];
static pid_t bar;
static int status_fd = -1;
static struct wl_event_source *writable;
static bool status_pending;
static int pending_index, pending_total;

pid_t
launch(char **args)
{
	pid_t pid = fork();
	if (pid < 0)
		fprintf(stderr, "mare: fork %s: %s\n", args[0], strerror(errno));
	if (pid != 0)
		return pid;
	sigset_t mask;
	sigemptyset(&mask);
	sigprocmask(SIG_SETMASK, &mask, NULL);
	setsid();
	execvp(args[0], args);
	perror(args[0]);
	_exit(127);
}

static void
close_status(void)
{
	if (status_fd >= 0) {
		wl_event_source_remove(writable);
		close(status_fd);
		status_fd = -1;
		status_pending = false;
		unlink(fifo);
	}
}

void
reap_children(void)
{
	pid_t pid;
	while ((pid = waitpid(-1, NULL, WNOHANG)) > 0) {
		if (pid == bar) {
			bar = 0;
			close_status();
		}
	}
}

/* Keep only the newest complete line while the FIFO is full. */
static int
flush_status(int fd, uint32_t mask, void *data)
{
	char line[48];
	int len = snprintf(line, sizeof line, "%d %d\n", pending_index, pending_total);
	ssize_t n;
	(void)data;
	(void)mask;
	do {
		n = write(fd, line, len);
	} while (n < 0 && errno == EINTR);
	if (n >= 0 || errno != EAGAIN) {
		wl_event_source_fd_update(writable, 0);
		status_pending = false;
	}
	return 0;
}

static void
queue_status(void)
{
	if (status_fd >= 0 && !status_pending)
		status_pending = wl_event_source_fd_update(writable, WL_EVENT_WRITABLE) == 0;
}

void
report_columns(int index, int total)
{
	if (index == pending_index && total == pending_total)
		return;
	pending_index = index;
	pending_total = total;
	queue_status();
}

void
start_bar(struct wl_event_loop *loop)
{
	const char *runtime = getenv("XDG_RUNTIME_DIR");
	const char *command = getenv("MAREBAR");
	char pid[24];

	if (bar > 0 || !runtime || (command && !*command))
		return;
	if (!command)
		command = "marebar";

	snprintf(pid, sizeof pid, "%ld", (long)getpid());
	if (snprintf(fifo, sizeof fifo, "%s/mare-%s.fifo", runtime, pid) >= (int)sizeof fifo ||
	    mkfifo(fifo, 0600) < 0)
		return;
	int fd = open(fifo, O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		goto unlink_fifo;
	writable = wl_event_loop_add_fd(loop, fd, 0, flush_status, NULL);
	if (!writable) {
		close(fd);
		goto unlink_fifo;
	}
	status_fd = fd;
	setenv("MARE_COLUMNS", fifo, 1);
	setenv("MARE_PID", pid, 1);
	bar = launch((char *[]){ (char *)command, NULL });
	unsetenv("MARE_COLUMNS");
	unsetenv("MARE_PID");
	if (bar > 0)
		queue_status();
	else
		close_status();
	return;

unlink_fifo:
	unlink(fifo);
}

void
toggle_bar(struct wl_event_loop *loop)
{
	reap_children();
	if (bar > 0)
		kill(bar, SIGUSR1);
	else
		start_bar(loop);
}

void
stop_bar(void)
{
	if (bar > 0)
		kill(bar, SIGTERM);
	close_status();
}
