#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include "bar.h"

struct wl_list spaces = { &spaces, &spaces };
struct config cfg = {
	.font = "monospace:pixelsize=13", .height = 24, .space_padding = 4,
	.padding = 6, .spacing = 8, .underline = 2, .accent = 0xff8800,
	.workspace_active = "*", .workspace_inactive = ".",
};
struct status status = { .clock = "12:00", .text = "a long status message" };
enum module layout[Zones][Modules + 1] = {
	{ Spaces, Modules }, { Modules }, { Status, Clock, Modules }
};

int
main(void)
{
	struct output out = { .group = (void *)&out };
	struct space a = { .current = { .group = out.group, .name = "first", .active = true }, .id = 1 };
	struct space b = { .current = { .group = out.group, .name = "second" }, .id = 2 };
	wl_list_insert(&spaces, &a.link);
	wl_list_insert(&a.link, &b.link);
	struct bar bar = { .output = &out, .pointer = -1, .width = 640 };
	uint32_t pixels[640 * 24];
	assert(font_open());
	draw(&bar, pixels);
	assert(bar.count == 4 && bar.hits[0].id == 1 && bar.hits[1].id == 2);
	assert(bar.hits[0].width == bar.hits[1].x);
	assert(pixels[0] == 0xff000000 && pixels[23 * 640] == 0xffff8800);
	assert(bar.hits[3].x - bar.hits[2].x - bar.hits[2].width == cfg.spacing);
	assert(hit_test(&bar, bar.hits[3].x - 1) == -1);
	int clock_width = bar.hits[3].width;
	int spaces_width = bar.hits[0].width + bar.hits[1].width;
	layout[Left][0] = Modules;
	bar.width = clock_width;
	draw(&bar, pixels);
	assert(bar.count == 1 && bar.hits[0].module == Clock && bar.hits[0].width == clock_width);
	bar.width += cfg.spacing + 5;
	draw(&bar, pixels);
	assert(bar.count == 1 && bar.hits[0].module == Clock && bar.hits[0].width == clock_width);
	assert(bar.hits[0].x + clock_width == bar.width);
	layout[Left][0] = Spaces;
	layout[Center][0] = Status;
	layout[Center][1] = Modules;
	layout[Right][0] = Clock;
	layout[Right][1] = Modules;
	bar.width = spaces_width + clock_width + 20;
	draw(&bar, pixels);
	assert(bar.count == 4 && bar.hits[2].module == Status && bar.hits[2].width == 20);
	assert(bar.hits[3].module == Clock && bar.hits[3].width == clock_width);
	bar.width -= 20;
	draw(&bar, pixels);
	assert(bar.count == 3 && bar.hits[2].module == Clock && bar.hits[2].width == clock_width);
	layout[Center][0] = Modules;
	layout[Right][0] = Status;
	layout[Right][1] = Clock;
	for (int w = 1; w <= 320; ++w) {
		bar.width = w;
		cfg.capsule = w % 2;
		uint32_t *buf = malloc(w * cfg.height * sizeof *buf);
		assert(buf);
		draw(&bar, buf);
		int end = 0;
		for (int i = 0; i < bar.count; ++i) {
			struct hit h = bar.hits[i];
			assert(h.x >= end && h.width > 0 && h.x + h.width <= w);
			end = h.x + h.width;
		}
		free(buf);
	}
	font_close();
}
