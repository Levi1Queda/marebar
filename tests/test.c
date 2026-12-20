#undef NDEBUG /* Assertions also perform the test setup. */
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "bar.h"

struct wl_list spaces = { &spaces, &spaces };
static uint32_t activated;

void workspace_activate(uint32_t id) { activated = id; }
void invalidate(void) {}

static void
streams(void)
{
	int fds[2];
	assert(pipe(fds) == 0);
	struct stream stream = { .fd = fds[0] };
	assert(write(fds[1], "1 3\n2 ", 6) == 6);
	assert(read_stream(&stream, ColumnsPipe));
	assert(status.current == 1 && status.total == 3);
	assert(write(fds[1], "5\n6 5\n", 6) == 6);
	assert(read_stream(&stream, ColumnsPipe));
	assert(status.current == 2 && status.total == 5);
	const char input[] = "música\n%{A:teste:}\r\nfim";
	assert(write(fds[1], input, sizeof input - 1) == sizeof input - 1);
	close(fds[1]);
	assert(read_stream(&stream, Input));
	assert(!strcmp(status.text, "%{A:teste:}"));
	assert(read_stream(&stream, Input));
	assert(!strcmp(status.text, "fim") && stream.fd == -1);
}

static void
render(void)
{
	struct output out = { .group = (void *)&out };
	struct space s = { .name = "2", .id = 17, .active = true, .group = out.group };
	struct space other = { .name = "3", .id = 18, .group = (void *)&other };
	wl_list_insert(&spaces, &s.link);
	wl_list_insert(&spaces, &other.link);
	struct bar b = { .width = 960, .pointer = -1, .output = &out };
	uint32_t *pixels = calloc(b.width * cfg.height, sizeof *pixels);
	assert(pixels);
	assert(font_open());
	update_clock(0);
	draw(&b, pixels);
	assert(b.count == 5); /* área, menu, indicador, status, relógio */
	assert(b.hits[0].module == Spaces && b.hits[0].id == s.id);
	assert(b.hits[2].module == Columns);
	assert(pixels[0] == (0xff000000 | cfg.accent));
	assert(pixels[400] == (0xff000000 | cfg.bg) && hit_test(&b, 400) == -1);
	assert(cfg.top && !cfg.margin && !cfg.gap);
	assert(!enabled(Network) && !enabled(Battery));
	memset(status.text, 'A', sizeof status.text - 1);
	draw(&b, pixels);
	assert(b.hits[b.count - 1].module == Clock);
	assert(hit_test(&b, 2) == 0);
	action(b.hits[0], 1);
	assert(activated == s.id);
	action(b.hits[b.count - 1], 1);
	assert(status.date);

	status.current = status.total = INT_MAX;
	memset(status.text, 0xff, sizeof status.text - 1);
	for (int width = 1; width <= 960; width = width * 2 + 1) {
		b.width = width;
		size_t count = (size_t)width * cfg.height;
		pixels[count] = 42;
		draw(&b, pixels);
		assert(pixels[count] == 42);
		int end = 0;
		for (int i = 0; i < b.count; ++i) {
			assert(b.hits[i].x >= end);
			end = b.hits[i].x + b.hits[i].width;
			assert(end <= width);
		}
	}
	free(pixels);
	wl_list_remove(&s.link);
	wl_list_remove(&other.link);
	font_close();
}

int
main(void)
{
	assert(parse_layout() && enabled(Clock));
	streams();
	render();
	cfg.layout[Left] = "menu,areas";
	cfg.layout[Center] = "status";
	cfg.layout[Right] = "rede,bateria,relogio";
	assert(parse_layout() && enabled(Network) && enabled(Battery));
	cfg.layout[Right] = "menu";
	assert(!parse_layout());
	cfg.layout[Right] = "invalido";
	assert(!parse_layout());
	cfg.layout[Left] = cfg.layout[Right] = "";
	assert(parse_layout() && !enabled(Clock) && enabled(Status));
	puts("OK — módulos, FIFO, stdin, áreas por monitor, cliques e desenho");
	return 0;
}
