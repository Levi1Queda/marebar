#ifndef MAREBAR_H
#define MAREBAR_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <wayland-client.h>
#include "layer.h"
#include "swc.h"
#include "workspace.h"

#define LEN(a) (sizeof(a) / sizeof((a)[0]))
enum module { Menu, Spaces, Columns, Status, Network, Battery, Clock, Modules };
enum zone { Left, Center, Right, Zones };
enum { MaxItems = 64, LineSize = 1024, MaxBarWidth = 65536 };

struct config {
	const char *font, *title, *layout[Zones], *clock[2];
	const char *const *menu_icon;
	const char *menu, *terminal, *network, *custom;
	int height, margin, gap, padding, space_padding, interval, tick;
	uint32_t bg, fg, muted, accent, selected, hover;
	bool top, reserve, stdin_status, capsule;
	int spacing, underline;
	const char *workspace_active, *workspace_inactive;
};

struct status {
	char text[LineSize], clock[128], network[64], battery[32];
	int current, total;
	bool date, offline, low;
};

struct stream {
	int fd;
	size_t used;
	char line[LineSize];
	bool overflow;
};

struct group;

struct output {
	struct wl_list link;
	struct wl_output *object;
	struct group *group, *pending_group;
	uint32_t name;
	int mode_width, mode_height, scale, logical_width;
	bool rotated;
};

struct space_state {
	struct group *group;
	char name[64];
	bool active, hidden, can_activate;
};

struct space {
	struct wl_list link;
	struct ext_workspace_handle_v1 *handle;
	struct space_state current, pending;
	uint32_t id;
};

struct hit {
	int x, width;
	enum module module;
	uint32_t id;
};

struct buffer {
	struct wl_buffer *object;
	uint32_t *pixels;
	bool busy;
};

struct bar {
	struct wl_list link;
	struct swc_screen *screen;
	struct swc_panel *panel;
	struct zwlr_layer_surface_v1 *layer;
	struct wl_surface *surface;
	struct wl_callback *frame;
	struct output *output;
	struct buffer buffers[2];
	uint32_t name;
	int width, pointer, count;
	bool dirty, closed, width_from_output, input_set;
	struct hit hits[MaxItems];
};

extern struct config cfg;
extern struct status status;
extern enum module layout[Zones][Modules + 1];
extern struct wl_list spaces, outputs;

bool parse_layout(void);
bool enabled(enum module module);
enum source { Input, ColumnsPipe };
bool read_stream(struct stream *stream, enum source source);
bool update_clock(time_t now);
bool update_system(void);
void action(struct hit hit, int button);

bool font_open(void);
void font_close(void);
void draw(struct bar *bar, uint32_t *pixels);
int hit_test(const struct bar *bar, int x);

void workspace_bind(struct wl_registry *registry, uint32_t name);
void workspace_activate(uint32_t id);
void workspace_finish(void);
void invalidate(void);

#endif
