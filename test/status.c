#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "bar.h"

void invalidate(void) {}
void workspace_activate(uint32_t id) { (void)id; }

int
main(void)
{
	int fds[2];
	assert(pipe(fds) == 0);
	struct stream input = { .fd = fds[0] };
	assert(write(fds[1], "read", 4) == 4);
	assert(!read_stream(&input, Input));
	assert(write(fds[1], "y\n", 2) == 2);
	assert(read_stream(&input, Input) && !strcmp(status.text, "ready"));
	const char batch[] = "checking\nready\nlast";
	assert(write(fds[1], batch, sizeof batch - 1) == (ssize_t)sizeof batch - 1);
	assert(!read_stream(&input, Input) && !strcmp(status.text, "ready"));
	close(fds[1]);
	assert(read_stream(&input, Input) && input.fd == -1 && !strcmp(status.text, "last"));

	assert(pipe(fds) == 0);
	struct stream columns = { .fd = fds[0] };
	/* The first LineSize - 1 bytes look like a valid column update. */
	char long_line[LineSize + 1];
	memset(long_line, ' ', sizeof long_line);
	memcpy(long_line + sizeof long_line - 5, "1 23\n", 5);
	assert(write(fds[1], long_line, sizeof long_line) == (ssize_t)sizeof long_line);
	assert(!read_stream(&columns, ColumnsPipe) && status.total == 0);
	assert(write(fds[1], "2 3\n", 4) == 4);
	assert(read_stream(&columns, ColumnsPipe) && status.current == 2 && status.total == 3);
	const char columns_batch[] = "1 3\ninvalid\n2 3\ninvalid\n";
	assert(write(fds[1], columns_batch, sizeof columns_batch - 1) == (ssize_t)sizeof columns_batch - 1);
	assert(!read_stream(&columns, ColumnsPipe) && status.current == 2 && status.total == 3);
	assert(write(fds[1], "1 3\ninvalid\n", 12) == 12);
	assert(read_stream(&columns, ColumnsPipe) && status.current == 1 && status.total == 3);
	assert(write(fds[1], "1 9", 3) == 3);
	assert(!read_stream(&columns, ColumnsPipe));
	close(fds[1]);
	assert(!read_stream(&columns, ColumnsPipe) && columns.fd == -1 && !columns.used);

	assert(setenv("TZ", "UTC0", 1) == 0);
	tzset();
	cfg.layout[Left] = cfg.layout[Center] = "";
	cfg.layout[Right] = "clock";
	assert(parse_layout());
	cfg.clock[0] = "%F";
	assert(update_clock(0) && !strcmp(status.clock, "1970-01-01"));
	char long_format[sizeof status.clock + 1];
	memset(long_format, 'x', sizeof long_format - 1);
	long_format[sizeof long_format - 1] = '\0';
	cfg.clock[1] = long_format;
	status.date = true;
	assert(update_clock(60) && !strcmp(status.clock, "00:01"));
}
