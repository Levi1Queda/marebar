#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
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
	assert(write(fds[1], "y\nlast", 6) == 6);
	assert(read_stream(&input, Input) && !strcmp(status.text, "ready"));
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
	assert(write(fds[1], "1 9", 3) == 3);
	assert(!read_stream(&columns, ColumnsPipe));
	close(fds[1]);
	assert(!read_stream(&columns, ColumnsPipe) && columns.fd == -1 && !columns.used);
}
