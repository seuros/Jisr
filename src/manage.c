// SPDX-License-Identifier: BSD-3-Clause
#include "config.h"
#include "metrics.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

int radio_up(unsigned phy)
{
	struct radio radios[2];
	sleep(1);
	collect(radios);
	return phy < 2 && radios[phy].health == UP;
}

int manage(struct transaction *t, unsigned op)
{
	static const char *actions[] = {NULL,"check","apply","confirm","cancel"};
	if (!op || op > 4) return -1;
	if (op == 1) {
		FILE *f = fopen("/proc/sys/kernel/random/uuid","r");
		if (!f) return -1;
		char uuid[37];
		int ok = fscanf(f,"%36s",uuid) == 1;
		fclose(f);
		if (!ok) return -1;
		unsigned n = 0;
		for (char *p = uuid; *p && n < 32; p++)
			if (*p != '-') t->token[n++] = *p;
		if (n != 32) return -1;
	}
	char a[64], b[64];
	const struct target *v = &t->target;
	if (v->band) {
		snprintf(a, sizeof a, "jrc2:%u:%u:%u:%u:%u", v->phy, v->band,
		         v->channel, v->width, v->power);
	} else {
		snprintf(a, sizeof a, "default_radio0.ssid=%s", v->ssid);
		snprintf(b, sizeof b, "default_radio1.ssid=%s", v->ssid);
	}
	int fd[2];
	if (pipe(fd)) return -1;
	pid_t pid = fork();
	if (!pid) {
		close(fd[0]);
		if (op == 1 && dup2(fd[1], STDOUT_FILENO) < 0) _exit(1);
		close(fd[1]);
		alarm(t->limit ? t->limit : 15);
		execl("/usr/sbin/jisr-manage", "/usr/sbin/jisr-manage", actions[op], t->token,
		      op > 2 ? NULL : op == 1 ? "revision" : t->revision,
		      v->mask == 2 ? b : a, v->mask == 3 ? b : NULL, (char *)NULL);
		_exit(1);
	}
	close(fd[1]);
	char buf[65];
	ssize_t n = read(fd[0], buf, sizeof buf);
	close(fd[0]);
	int status;
	if (pid < 0) return -1;
	while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
	if (status) return WIFEXITED(status) ? 1 : -1;
	if (op == 1) {
		if (n != 65 || buf[64] != '\n') return -1;
		memcpy(t->revision, buf, 64);
	}
	return 0;
}
