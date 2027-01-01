#ifdef __FreeBSD__
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <dev/acpica/acpiio.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_types.h>
#else
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#endif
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
		const char *s = cfg.layout[z] ? cfg.layout[z] : "";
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

struct line_update {
	char text[LineSize];
	int current, total;
	bool ready;
};

static void
line(struct stream *s, enum source source, struct line_update *update)
{
	bool overflow = s->overflow;
	size_t length = s->used;
	s->line[length] = 0;
	s->used = 0;
	s->overflow = false;
	if (source == ColumnsPipe) {
		if (overflow)
			return;
		char *end;
		errno = 0;
		long index = strtol(s->line, &end, 10);
		if (errno == ERANGE || end == s->line || *end != ' ')
			return;
		char *start = end + 1;
		long total = strtol(start, &end, 10);
		if (errno == ERANGE || end == start || *end || index < 0 || index > total || total > INT_MAX)
			return;
		update->current = index;
		update->total = total;
	} else
		memcpy(update->text, s->line, length + 1);
	update->ready = true;
}

/* One bounded read per poll cycle, including when a producer floods stdin. */
bool
read_stream(struct stream *s, enum source source)
{
	char buf[4096];
	ssize_t n = read(s->fd, buf, sizeof buf);
	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return false;
	struct line_update update;
	update.ready = false;
	if (n <= 0) {
		close(s->fd);
		s->fd = -1;
		if (source == Input && s->used)
			line(s, source, &update);
		s->used = 0;
		s->overflow = false;
	}
	for (ssize_t i = 0; i < n; ++i) {
		if (buf[i] == '\n')
			line(s, source, &update);
		else if ((unsigned char)buf[i] >= ' ') {
			if (s->used < sizeof s->line - 1)
				s->line[s->used++] = buf[i];
			else
				s->overflow = true;
		}
	}
	if (!update.ready)
		return false;
	if (source == ColumnsPipe) {
		if (status.current == update.current && status.total == update.total)
			return false;
		status.current = update.current;
		status.total = update.total;
	} else {
		if (!strcmp(status.text, update.text))
			return false;
		strcpy(status.text, update.text);
	}
	return true;
}

bool
update_clock(time_t now)
{
	struct tm tm;
	char text[sizeof status.clock];
	if (!enabled(Clock) || !localtime_r(&now, &tm))
		return false;
	if (!strftime(text, sizeof text, cfg.clock[status.date], &tm) &&
	    !strftime(text, sizeof text, "%H:%M", &tm))
		return false;
	if (!strcmp(status.clock, text))
		return false;
	strcpy(status.clock, text);
	return true;
}

static void
battery_level(int level, bool charging)
{
	status.low = !charging && level <= 25;
	snprintf(status.battery, sizeof status.battery, "%s %d%%", charging ? "+" : "bat", level);
}

#ifdef __FreeBSD__
static void
battery(void)
{
	int level, state;
	size_t len = sizeof level;
	if (sysctlbyname("hw.acpi.battery.life", &level, &len, NULL, 0) ||
	    level < 0 || level > 100)
		return;
	len = sizeof state;
	if (sysctlbyname("hw.acpi.battery.state", &state, &len, NULL, 0) ||
	    state < 0 || state == ACPI_BATT_STAT_NOT_PRESENT)
		return;
	battery_level(level, state & ACPI_BATT_STAT_CHARGING);
}

static void
network(void)
{
	struct ifaddrs *list;
	if (getifaddrs(&list))
		return;
	for (struct ifaddrs *a = list; a; a = a->ifa_next) {
		const struct if_data *data = a->ifa_data;
		if (!a->ifa_addr || a->ifa_addr->sa_family != AF_LINK || !data ||
		    !(a->ifa_flags & IFF_UP) || data->ifi_link_state != LINK_STATE_UP)
			continue;
		bool wifi = data->ifi_type == IFT_IEEE80211 || !strncmp(a->ifa_name, "wlan", 4);
		if (!wifi && data->ifi_type != IFT_ETHER)
			continue;
		strcpy(status.network, wifi ? "wifi" : "wired");
		status.offline = false;
		break;
	}
	freeifaddrs(list);
}
#else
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
	if (!dir)
		return;
	while ((e = readdir(dir))) {
		const char *name = e->d_name;
		if (*name == '.' || !attribute(path, name, "type", value) ||
		    strcmp(value, "Battery") || !attribute(path, name, "capacity", value))
			continue;
		int level = atoi(value);
		bool charging = attribute(path, name, "status", value) && !strcmp(value, "Charging");
		battery_level(level, charging);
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

#endif

bool
update_system(void)
{
	struct status old = status;
	if (enabled(Network)) {
		strcpy(status.network, "offline");
		status.offline = true;
		network();
	}
	if (enabled(Battery)) {
		status.battery[0] = 0;
		status.low = false;
		battery();
	}
	return old.offline != status.offline || old.low != status.low ||
	       strcmp(old.network, status.network) || strcmp(old.battery, status.battery);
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
			if (update_clock(time(NULL)))
				invalidate();
			break;
		default: break;
		}
	}
}
