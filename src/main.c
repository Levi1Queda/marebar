#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <limits.h>
#include <locale.h>
#ifdef __FreeBSD__
#include <dev/evdev/input-event-codes.h>
#else
#include <linux/input-event-codes.h>
#endif
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wayland-cursor.h>
#include "bar.h"

struct wl_list outputs = { &outputs, &outputs };
static struct wl_list bars = { &bars, &bars };
static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct swc_panel_manager *manager;
static struct zwlr_layer_shell_v1 *shell;
static bool use_layer;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct wl_cursor_theme *theme;
static struct wl_surface *cursor;
static struct bar *focus;
static bool hidden;

static void
fail(const char *message)
{
	fprintf(stderr, "marebar: %s\n", message);
	exit(EXIT_FAILURE);
}

void
invalidate(void)
{
	struct bar *b;
	wl_list_for_each(b, &bars, link)
		b->dirty = true;
}

static void
release(void *data, struct wl_buffer *object)
{
	struct buffer *buf = data;
	(void)object;
	buf->busy = false;
}

static void
allocate(struct buffer *buf, int width)
{
	static const struct wl_buffer_listener listener = { .release = release };
	int size = width * cfg.height * 4;
	int fd = memfd_create("marebar", MFD_CLOEXEC);
	if (fd < 0 || ftruncate(fd, size) < 0)
		fail("failed to create shared memory");
	buf->pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (buf->pixels == MAP_FAILED)
		fail("mmap failed");
	struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
	close(fd);
	buf->object = wl_shm_pool_create_buffer(pool, 0, width, cfg.height, width * 4,
	                                       WL_SHM_FORMAT_ARGB8888);
	wl_shm_pool_destroy(pool);
	wl_buffer_add_listener(buf->object, &listener, buf);
}

static void
frame_done(void *data, struct wl_callback *callback, uint32_t time)
{
	struct bar *b = data;
	(void)time;
	wl_callback_destroy(callback);
	b->frame = NULL;
}

static void
update_input_region(struct bar *b, const struct hit *previous, int count)
{
	if (b->input_set && count == b->count) {
		int i = 0;
		while (i < count && previous[i].x == b->hits[i].x &&
		       previous[i].width == b->hits[i].width)
			++i;
		if (i == count)
			return;
	}
	struct wl_region *input = wl_compositor_create_region(compositor);
	for (int i = 0; i < b->count; ++i)
		wl_region_add(input, b->hits[i].x, 0, b->hits[i].width, cfg.height);
	wl_surface_set_input_region(b->surface, input);
	wl_region_destroy(input);
	b->input_set = true;
}

static void
redraw(struct bar *b)
{
	static const struct wl_callback_listener listener = { .done = frame_done };
	if (!b->width || !b->dirty || b->frame || hidden)
		return;
	struct buffer *buf = &b->buffers[b->buffers[0].busy];
	if (buf->busy)
		return;
	if (!buf->object)
		allocate(buf, b->width);
	struct hit previous[MaxItems];
	int count = b->count;
	memcpy(previous, b->hits, count * sizeof *previous);
	draw(b, buf->pixels);
	update_input_region(b, previous, count);
	wl_surface_attach(b->surface, buf->object, 0, 0);
	wl_surface_damage(b->surface, 0, 0, b->width, cfg.height);
	b->frame = wl_surface_frame(b->surface);
	wl_callback_add_listener(b->frame, &listener, b);
	wl_surface_commit(b->surface);
	buf->busy = true;
	b->dirty = false;
}

static void
reserve(struct bar *b)
{
	int size = b->width && !hidden && cfg.reserve ? cfg.height + cfg.gap : 0;
	int begin = b->width ? cfg.margin : 0;
	swc_panel_set_strut(b->panel, size, begin, begin + b->width);
}

static void
reset_buffers(struct bar *b)
{
	for (size_t i = 0; i < LEN(b->buffers); ++i) {
		struct buffer *buf = &b->buffers[i];
		if (buf->object) {
			wl_buffer_destroy(buf->object);
			munmap(buf->pixels, (size_t)b->width * cfg.height * 4);
			*buf = (struct buffer){0};
		}
	}
	b->width = 0;
}

static void
cancel_frame(struct bar *b)
{
	if (b->frame)
		wl_callback_destroy(b->frame);
	b->frame = NULL;
}

static void
resize(struct bar *b, int width)
{
	if (width == b->width)
		return;
	cancel_frame(b);
	reset_buffers(b);
	b->width = width;
	b->dirty = true;
}

static void
unmap_layer(struct bar *b)
{
	if (focus == b)
		focus = NULL;
	b->pointer = -1;
	cancel_frame(b);
	zwlr_layer_surface_v1_destroy(b->layer);
	wl_surface_destroy(b->surface);
	b->layer = NULL;
	b->surface = NULL;
	b->width_from_output = false;
	b->input_set = false;
	reset_buffers(b);
}

static void
configure(void *data, struct zwlr_layer_surface_v1 *layer, uint32_t serial,
          uint32_t width, uint32_t height)
{
	struct bar *b = data;
	(void)height;
	zwlr_layer_surface_v1_ack_configure(layer, serial);
	b->width_from_output = !width;
	if (width)
		resize(b, width > MaxBarWidth ? MaxBarWidth : (int)width);
	b->dirty = true;
}

static void
closed(void *data, struct zwlr_layer_surface_v1 *layer)
{
	struct bar *b = data;
	(void)layer;
	unmap_layer(b);
	b->closed = true;
}

static void
map_layer(struct bar *b)
{
	static const struct zwlr_layer_surface_v1_listener listener = {
		.configure = configure, .closed = closed,
	};
	b->surface = wl_compositor_create_surface(compositor);
	wl_surface_set_user_data(b->surface, b);
	b->layer = zwlr_layer_shell_v1_get_layer_surface(shell, b->surface, b->output->object,
	                                                ZWLR_LAYER_SHELL_V1_LAYER_TOP, "marebar");
	zwlr_layer_surface_v1_add_listener(b->layer, &listener, b);
	zwlr_layer_surface_v1_set_anchor(b->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
	    ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT | (cfg.top ? ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP :
	                                                  ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM));
	zwlr_layer_surface_v1_set_size(b->layer, 0, cfg.height);
	zwlr_layer_surface_v1_set_margin(b->layer, cfg.top ? cfg.gap : 0, cfg.margin,
	                                cfg.top ? 0 : cfg.gap, cfg.margin);
	/* The compositor includes the anchored margin in the exclusive zone. */
	zwlr_layer_surface_v1_set_exclusive_zone(b->layer, cfg.reserve ? cfg.height : 0);
	wl_surface_commit(b->surface);
}

static void
add_layer_bar(struct output *out)
{
	struct bar *b = calloc(1, sizeof *b);
	if (!b)
		fail("out of memory");
	b->name = out->name;
	b->output = out;
	b->pointer = -1;
	wl_list_insert(&bars, &b->link);
}

static void
toggle(void)
{
	struct bar *b;
	hidden = !hidden;
	wl_list_for_each(b, &bars, link) {
		if (b->layer && hidden)
			unmap_layer(b);
		if (!b->panel || !b->width)
			continue;
		reserve(b);
		if (hidden) {
			cancel_frame(b);
			wl_surface_attach(b->surface, NULL, 0, 0);
			wl_surface_commit(b->surface);
			b->pointer = -1;
		}
		b->dirty = true;
	}
	focus = NULL;
}

static void
docked(void *data, struct swc_panel *panel, uint32_t length)
{
	struct bar *b = data;
	(void)panel;
	uint32_t margins = 2u * cfg.margin;
	uint32_t width = length > margins ? length - margins : 0;
	if (width > MaxBarWidth)
		width = 0;
	if (!width && b->width) {
		if (focus == b)
			focus = NULL;
		b->pointer = -1;
		wl_surface_attach(b->surface, NULL, 0, 0);
		wl_surface_commit(b->surface);
	}
	resize(b, width);
	reserve(b);
	b->dirty = true;
}

static void
enter(void *data, struct wl_surface *surface, struct wl_output *output)
{
	struct bar *b = data;
	(void)surface;
	if (output) {
		b->output = wl_output_get_user_data(output);
		b->dirty = true;
	}
}

static void
leave(void *data, struct wl_surface *surface, struct wl_output *output)
{
	struct bar *b = data;
	(void)surface;
	if (b->output && b->output->object == output) {
		b->output = NULL;
		b->dirty = true;
	}
}

static void
dock(struct bar *b)
{
	static const struct swc_panel_listener listener = { .docked = docked };
	static const struct wl_surface_listener surface_listener = { .enter = enter, .leave = leave };
	b->surface = wl_compositor_create_surface(compositor);
	wl_surface_add_listener(b->surface, &surface_listener, b);
	b->panel = swc_panel_manager_create_panel(manager, b->surface);
	swc_panel_add_listener(b->panel, &listener, b);
	swc_panel_set_offset(b->panel, cfg.margin);
	swc_panel_set_y_offset(b->panel, cfg.gap);
	swc_panel_dock(b->panel, cfg.top ? SWC_PANEL_EDGE_TOP : SWC_PANEL_EDGE_BOTTOM, b->screen, 0);
}

static void
destroy_bar(struct bar *b)
{
	if (b == focus)
		focus = NULL;
	if (b->panel) {
		cancel_frame(b);
		swc_panel_destroy(b->panel);
		wl_surface_destroy(b->surface);
	}
	if (b->layer)
		unmap_layer(b);
	if (b->screen) {
		reset_buffers(b);
		swc_screen_destroy(b->screen);
	}
	wl_list_remove(&b->link);
	free(b);
}

static void
motion(void *data, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y)
{
	(void)data; (void)p; (void)time; (void)y;
	if (!focus)
		return;
	int pos = wl_fixed_to_int(x);
	if (hit_test(focus, pos) != hit_test(focus, focus->pointer))
		focus->dirty = true;
	focus->pointer = pos;
}

static void
pointer_enter(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface,
              wl_fixed_t x, wl_fixed_t y)
{
	if (hidden || !surface)
		return;
	focus = wl_surface_get_user_data(surface);
	motion(data, p, 0, x, y);
	if (!theme)
		theme = wl_cursor_theme_load(NULL, 24, shm);
	struct wl_cursor *arrow = theme ? wl_cursor_theme_get_cursor(theme, "left_ptr") : NULL;
	if (!arrow || !arrow->image_count)
		return;
	if (!cursor)
		cursor = wl_compositor_create_surface(compositor);
	struct wl_cursor_image *image = arrow->images[0];
	wl_pointer_set_cursor(p, serial, cursor, image->hotspot_x, image->hotspot_y);
	wl_surface_attach(cursor, wl_cursor_image_get_buffer(image), 0, 0);
	wl_surface_damage(cursor, 0, 0, image->width, image->height);
	wl_surface_commit(cursor);
}

static void
pointer_leave(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *surface)
{
	(void)data; (void)p; (void)serial; (void)surface;
	if (focus) {
		focus->pointer = -1;
		focus->dirty = true;
		focus = NULL;
	}
}

static void
click(int button)
{
	if (!focus)
		return;
	int i = hit_test(focus, focus->pointer);
	if (i >= 0)
		action(focus->hits[i], button);
}

static void
button(void *data, struct wl_pointer *p, uint32_t serial, uint32_t time,
       uint32_t code, uint32_t state)
{
	(void)data; (void)p; (void)serial; (void)time;
	if (state == WL_POINTER_BUTTON_STATE_PRESSED && (code == BTN_LEFT || code == BTN_RIGHT))
		click(code == BTN_LEFT ? 1 : 3);
}

static void
axis(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t value)
{
	static uint32_t last;
	static double sum;
	(void)data; (void)p;
	if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL)
		return;
	if (time - last > 250 || (value < 0) != (sum < 0))
		sum = 0;
	last = time;
	sum += wl_fixed_to_double(value);
	if (sum >= 10 || sum <= -10) {
		click(sum < 0 ? 4 : 5);
		sum = 0;
	}
}

static void
capabilities(void *data, struct wl_seat *s, uint32_t caps)
{
	static const struct wl_pointer_listener listener = {
		.enter = pointer_enter, .leave = pointer_leave, .motion = motion, .button = button, .axis = axis,
	};
	(void)data;
	if (!pointer && (caps & WL_SEAT_CAPABILITY_POINTER)) {
		pointer = wl_seat_get_pointer(s);
		wl_pointer_add_listener(pointer, &listener, NULL);
	} else if (pointer && !(caps & WL_SEAT_CAPABILITY_POINTER)) {
		pointer_leave(NULL, pointer, 0, NULL);
		wl_pointer_destroy(pointer);
		pointer = NULL;
	}
}

static void
output_done(void *data, struct wl_output *object)
{
	struct output *out = data;
	(void)object;
	int pixels = out->rotated ? out->mode_height : out->mode_width;
	out->logical_width = pixels / out->scale;
}

static void
output_geometry(void *data, struct wl_output *object, int32_t x, int32_t y,
                int32_t width, int32_t height, int32_t subpixel,
                const char *make, const char *model, int32_t transform)
{
	struct output *out = data;
	(void)x; (void)y; (void)width; (void)height; (void)subpixel; (void)make; (void)model;
	out->rotated = transform == WL_OUTPUT_TRANSFORM_90 || transform == WL_OUTPUT_TRANSFORM_270 ||
	               transform == WL_OUTPUT_TRANSFORM_FLIPPED_90 || transform == WL_OUTPUT_TRANSFORM_FLIPPED_270;
	if (wl_output_get_version(object) < WL_OUTPUT_DONE_SINCE_VERSION)
		output_done(out, object);
}

static void
output_mode(void *data, struct wl_output *object, uint32_t flags,
            int32_t width, int32_t height, int32_t refresh)
{
	struct output *out = data;
	(void)refresh;
	if (!(flags & WL_OUTPUT_MODE_CURRENT) || width <= 0 || height <= 0)
		return;
	out->mode_width = width;
	out->mode_height = height;
	if (wl_output_get_version(object) < WL_OUTPUT_DONE_SINCE_VERSION)
		output_done(out, object);
}

static void
output_scale(void *data, struct wl_output *object, int32_t scale)
{
	struct output *out = data;
	(void)object;
	out->scale = scale > 0 ? scale : 1;
}

static void
global(void *data, struct wl_registry *r, uint32_t name, const char *interface, uint32_t version)
{
	static const struct wl_seat_listener listener = { .capabilities = capabilities };
	static const struct wl_output_listener output_listener = {
		.geometry = output_geometry, .mode = output_mode, .done = output_done, .scale = output_scale,
	};
	(void)data;
#define BIND(type) wl_registry_bind(r, name, &type##_interface, 1)
	if (!strcmp(interface, "wl_compositor"))
		compositor = BIND(wl_compositor);
	else if (!strcmp(interface, "wl_shm"))
		shm = BIND(wl_shm);
	else if (!strcmp(interface, "zwlr_layer_shell_v1") && version >= 3)
		shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, 3);
	else if (!strcmp(interface, "swc_panel_manager"))
		manager = BIND(swc_panel_manager);
	else if (!strcmp(interface, "wl_seat") && !seat) {
		seat = BIND(wl_seat);
		wl_seat_add_listener(seat, &listener, NULL);
	} else if (!strcmp(interface, "swc_screen") && !use_layer) {
		struct bar *b = calloc(1, sizeof *b);
		if (!b)
			fail("out of memory");
		b->screen = wl_registry_bind(r, name, &swc_screen_interface, SWC_SCREEN_VERSION_BASE);
		b->pointer = -1;
		b->name = name;
		wl_list_insert(&bars, &b->link);
	} else if (!strcmp(interface, "wl_output")) {
		struct output *out = calloc(1, sizeof *out);
		if (!out)
			fail("out of memory");
		out->object = wl_registry_bind(r, name, &wl_output_interface, version >= 2 ? 2 : 1);
		out->name = name;
		out->scale = 1;
		wl_output_add_listener(out->object, &output_listener, out);
		wl_list_insert(&outputs, &out->link);
		if (use_layer)
			add_layer_bar(out);
	} else if (!strcmp(interface, "ext_workspace_manager_v1") && enabled(Spaces))
		workspace_bind(r, name);
#undef BIND
}

static void
remove_global(void *data, struct wl_registry *r, uint32_t name)
{
	struct bar *b, *next;
	struct output *out, *tmp;
	(void)data; (void)r;
	wl_list_for_each_safe(b, next, &bars, link)
		if (b->name == name)
			destroy_bar(b);
	wl_list_for_each_safe(out, tmp, &outputs, link) {
		if (out->name != name)
			continue;
		wl_list_for_each(b, &bars, link)
			if (b->output == out) {
				b->output = NULL;
				b->dirty = true;
			}
		wl_output_destroy(out->object);
		wl_list_remove(&out->link);
		free(out);
	}
}

static void
startup_done(void *data, struct wl_callback *callback, uint32_t serial)
{
	struct wl_callback **startup = data;
	(void)serial;
	wl_callback_destroy(callback);
	*startup = NULL;
	if (!compositor || !shm)
		fail("failed to initialize Wayland");
	if (shell && (!manager || wl_list_empty(&bars))) {
		struct bar *b, *next;
		struct output *out;
		wl_list_for_each_safe(b, next, &bars, link)
			destroy_bar(b);
		use_layer = true;
		wl_list_for_each(out, &outputs, link)
			add_layer_bar(out);
	}
	if (!use_layer && !manager)
		fail("requires swc_panel or layer-shell v3");
	if (!font_open())
		fail("could not open font");
}

/* Wake poll even when stdin is always readable. A full pipe already
 * guarantees a wakeup, so keep termination independent of pipe space. */
static volatile sig_atomic_t wake_fd, quit;

static void
on_signal(int signo)
{
	int saved = errno;
	unsigned char byte = signo;
	if (signo == SIGINT || signo == SIGTERM)
		quit = 1;
	if (write(wake_fd, &byte, 1) < 0 && errno != EAGAIN)
		quit = 1;
	errno = saved;
}

static int
signal_fd(void)
{
	int fds[2];
	const int signals[] = { SIGUSR1, SIGHUP, SIGINT, SIGTERM };
	struct sigaction action = { .sa_handler = on_signal, .sa_flags = SA_RESTART };
	sigemptyset(&action.sa_mask);
	for (size_t i = 0; i < LEN(signals); ++i)
		sigaddset(&action.sa_mask, signals[i]);
	if (sigprocmask(SIG_BLOCK, &action.sa_mask, NULL) < 0)
		fail("failed to block signals");
	if (pipe2(fds, O_NONBLOCK | O_CLOEXEC) < 0)
		fail("signal pipe failed");
	wake_fd = fds[1];
	for (size_t i = 0; i < LEN(signals); ++i)
		if (sigaction(signals[i], &action, NULL) < 0)
			fail("sigaction failed");
	if (sigprocmask(SIG_UNBLOCK, &action.sa_mask, NULL) < 0)
		fail("failed to unblock signals");
	signal(SIGCHLD, SIG_IGN);
	return fds[0];
}

/* Keep following the path even if a FIFO opened without a writer never sends HUP. */
static void
refresh_columns(struct stream *columns, const char *path, struct stat *opened)
{
	if (columns->fd >= 0) {
		struct stat entry;
		if (!stat(path, &entry) && entry.st_dev == opened->st_dev && entry.st_ino == opened->st_ino)
			return;
		close(columns->fd);
		*columns = (struct stream){ .fd = -1 };
	}
	int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	if (fstat(fd, opened) < 0 || !S_ISFIFO(opened->st_mode)) {
		close(fd);
		return;
	}
	columns->fd = fd;
}

static bool
run(int signals)
{
	static const struct wl_callback_listener startup_listener = { .done = startup_done };
	struct wl_callback *startup = wl_display_sync(display);
	if (!startup)
		fail("failed to initialize Wayland");
	wl_callback_add_listener(startup, &startup_listener, &startup);
	struct stream columns = { .fd = -1 }, input = { .fd = cfg.stdin_status ? 0 : -1 };
	struct stat columns_inode;
	const char *fifo = enabled(Columns) ? getenv("MARE_COLUMNS") : NULL;
	if (fifo && !*fifo)
		fifo = NULL;
	int64_t next_columns = 0, next = 0;
	time_t clock_slot = 0;
	bool clock_started = false, clock_enabled = enabled(Clock);
	bool monitor = enabled(Network) || enabled(Battery);
	int wayland = wl_display_get_fd(display);
	while (!quit) {
		if (wl_display_dispatch_pending(display) < 0)
			break;
		struct bar *b;
		int timeout = -1;
		bool dirty = false;
		if (clock_enabled) {
			struct timespec wall;
			if (clock_gettime(CLOCK_REALTIME, &wall) < 0)
				fail("clock_gettime failed");
			time_t slot = wall.tv_sec / cfg.tick;
			if (!clock_started || slot != clock_slot) {
				dirty = update_clock(wall.tv_sec);
				clock_slot = slot;
				clock_started = true;
			}
			timeout = (cfg.tick - wall.tv_sec % cfg.tick) * 1000 - wall.tv_nsec / 1000000;
		}
		struct timespec elapsed;
		if (clock_gettime(CLOCK_MONOTONIC, &elapsed) < 0)
			fail("clock_gettime failed");
		int64_t now = (int64_t)elapsed.tv_sec * 1000 + elapsed.tv_nsec / 1000000;
		if (fifo && now >= next_columns) {
			refresh_columns(&columns, fifo, &columns_inode);
			next_columns = now + 1000;
		}
		if (monitor && now >= next) {
			dirty |= update_system();
			next = now + cfg.interval * 1000;
		}
		if (monitor && (timeout < 0 || next - now < timeout))
			timeout = next - now;
		if (fifo && (timeout < 0 || next_columns - now < timeout))
			timeout = next_columns - now;
		if (dirty)
			invalidate();
		if (!startup) {
			wl_list_for_each(b, &bars, link) {
				if (use_layer) {
					if (!hidden && !b->layer && !b->closed)
						map_layer(b);
					if (b->width_from_output) {
						int width = b->output->logical_width - 2 * cfg.margin;
						if (width > 0)
							resize(b, width > MaxBarWidth ? MaxBarWidth : width);
					}
				} else if (!b->panel)
					dock(b);
				redraw(b);
			}
		}
		struct pollfd fds[] = {
			{ wayland, POLLIN, 0 }, { signals, POLLIN, 0 },
			{ columns.fd, POLLIN, 0 }, { input.fd, POLLIN, 0 },
		};
		if (wl_display_prepare_read(display) < 0)
			continue;
		if (wl_display_flush(display) < 0) {
			if (errno != EAGAIN) {
				wl_display_cancel_read(display);
				break;
			}
			fds[0].events |= POLLOUT;
		}
		if (poll(fds, LEN(fds), timeout) < 0) {
			int error = errno;
			wl_display_cancel_read(display);
			if (error == EINTR)
				continue;
			fail("poll failed");
		}
		if (fds[0].revents & POLLIN) {
			if (wl_display_read_events(display) < 0)
				break;
		} else {
			wl_display_cancel_read(display);
		}
		if (quit)
			break;
		if (fds[0].revents & (POLLHUP | POLLERR | POLLNVAL))
			break;
		if (fds[1].revents) {
			unsigned char bytes[64];
			ssize_t n = read(signals, bytes, sizeof bytes);
			for (ssize_t i = 0; i < n; ++i) {
				if (bytes[i] == SIGUSR1)
					toggle();
				else if (bytes[i] == SIGHUP)
					next = 0;
			}
		}
		if (fds[2].revents && read_stream(&columns, ColumnsPipe))
			invalidate();
		if (fds[3].revents && read_stream(&input, Input))
			invalidate();
	}
	if (startup)
		wl_callback_destroy(startup);
	if (columns.fd >= 0)
		close(columns.fd);
	if (input.fd >= 0)
		close(input.fd);
	return quit != 0;
}

static int
number(const char *s, int min, int max, int base)
{
	char *end;
	long n = strtol(s, &end, base);
	if (end == s || *end || n < min || n > max ||
	    (base == 16 && (strlen(s) != 6 || strspn(s, "0123456789abcdefABCDEF") != 6)))
		fail("invalid value, see marebar -h");
	return n;
}

int
main(int argc, char **argv)
{
	setlocale(LC_TIME, "");
	static const struct wl_registry_listener listener = { .global = global, .global_remove = remove_global };
	enum { Padding = 256, SpacePadding, Spacing, Underline, Active, Inactive,
	       Muted, Selected, Hover, AltTime, Tick, Interval, MenuCommand,
	       TerminalCommand, NetworkCommand, StatusCommand, Check };
	static const struct option options[] = {
		{ "padding", required_argument, NULL, Padding },
		{ "workspace-padding", required_argument, NULL, SpacePadding },
		{ "spacing", required_argument, NULL, Spacing },
		{ "underline", required_argument, NULL, Underline },
		{ "active-label", required_argument, NULL, Active },
		{ "inactive-label", required_argument, NULL, Inactive },
		{ "muted", required_argument, NULL, Muted },
		{ "selected", required_argument, NULL, Selected },
		{ "hover", required_argument, NULL, Hover },
		{ "alt-time", required_argument, NULL, AltTime },
		{ "tick", required_argument, NULL, Tick },
		{ "interval", required_argument, NULL, Interval },
		{ "menu-command", required_argument, NULL, MenuCommand },
		{ "terminal-command", required_argument, NULL, TerminalCommand },
		{ "network-command", required_argument, NULL, NetworkCommand },
		{ "status-command", required_argument, NULL, StatusCommand },
		{ "check", no_argument, NULL, Check },
		{0}
	};
	int c, tick = 0;
	bool check = false;
	while ((c = getopt_long(argc, argv, "hvtbnsCH:m:g:f:B:F:A:l:c:r:L:T:", options, NULL)) != -1) {
		switch (c) {
		case 'v':
			puts("marebar " VERSION);
			return 0;
		case 'h':
			puts("marebar [-h|-v] [-t|-b] [-n] [-s] [-C] [-H height] [-m margin] [-g gap]\n"
			     "         [-f font] [-B RRGGBB] [-F RRGGBB] [-A RRGGBB]\n"
			     "         [-l left] [-c center] [-r right] [-L label] [-T format]\n"
			     "         [--padding px] [--workspace-padding px] [--spacing px] [--underline px]\n"
			     "         [--active-label text] [--inactive-label text]\n"
			     "         [--muted RRGGBB] [--selected RRGGBB] [--hover RRGGBB]\n"
			     "         [--alt-time format] [--tick seconds] [--interval seconds] [--check]\n"
			     "         [--menu-command cmd] [--terminal-command cmd]\n"
			     "         [--network-command cmd] [--status-command cmd]\n"
			     "Modules: menu,workspaces,columns,status,network,battery,clock\n"
			     "-t top, -b bottom, -n do not reserve space, -s read status from stdin\n"
			     "-C center all modules in a capsule, --check validate options without Wayland");
			return 0;
		case Padding: cfg.padding = number(optarg, 0, 1024, 10); break;
		case SpacePadding: cfg.space_padding = number(optarg, 0, 1024, 10); break;
		case Spacing: cfg.spacing = number(optarg, 0, 1024, 10); break;
		case Underline: cfg.underline = number(optarg, 0, 512, 10); break;
		case Active: cfg.workspace_active = optarg; break;
		case Inactive: cfg.workspace_inactive = optarg; break;
		case Muted: cfg.muted = number(optarg, 0, 0xffffff, 16); break;
		case Selected: cfg.selected = number(optarg, 0, 0xffffff, 16); break;
		case Hover: cfg.hover = number(optarg, 0, 0xffffff, 16); break;
		case AltTime: cfg.clock[1] = optarg; cfg.tick = 1; break;
		case Tick: tick = number(optarg, 1, 60, 10); break;
		case Interval: cfg.interval = number(optarg, 1, 86400, 10); break;
		case MenuCommand: cfg.menu = optarg; break;
		case TerminalCommand: cfg.terminal = optarg; break;
		case NetworkCommand: cfg.network = optarg; break;
		case StatusCommand: cfg.custom = optarg; break;
		case Check: check = true; break;
		case 't': cfg.top = true; break;
		case 'b': cfg.top = false; break;
		case 'n': cfg.reserve = false; break;
		case 's': cfg.stdin_status = true; break;
		case 'C': cfg.capsule = true; break;
		case 'H': cfg.height = number(optarg, 4, 512, 10); break;
		case 'm': cfg.margin = number(optarg, 0, 16384, 10); break;
		case 'g': cfg.gap = number(optarg, 0, 16384, 10); break;
		case 'f': cfg.font = optarg; break;
		case 'L': cfg.title = optarg; cfg.menu_icon = NULL; break;
		case 'T': cfg.clock[0] = optarg; cfg.tick = 1; break;
		case 'B': cfg.bg = number(optarg, 0, 0xffffff, 16); break;
		case 'F': cfg.fg = number(optarg, 0, 0xffffff, 16); break;
		case 'A': cfg.accent = number(optarg, 0, 0xffffff, 16); break;
		case 'l': cfg.layout[Left] = optarg; break;
		case 'c': cfg.layout[Center] = optarg; break;
		case 'r': cfg.layout[Right] = optarg; break;
		default: return EXIT_FAILURE;
		}
	}
	if (tick)
		cfg.tick = tick;
	if (!cfg.font)
		fail("font must be a string");
	if (!cfg.clock[0] || !*cfg.clock[0] || !cfg.clock[1] || !*cfg.clock[1])
		fail("clock formats must be non-empty strings");
	if (optind != argc || !parse_layout())
		fail("invalid or duplicate argument or module, see marebar -h");
	if (cfg.height < 4 || cfg.height > 512 || cfg.interval < 1 || cfg.interval > 86400 ||
	    cfg.tick < 1 || cfg.tick > 60 || cfg.margin < 0 || cfg.margin > 16384 ||
	    cfg.gap < 0 || cfg.gap > 16384 || cfg.padding < 0 || cfg.padding > 1024 ||
	    cfg.space_padding < 0 || cfg.space_padding > 1024 ||
	    cfg.spacing < 0 || cfg.spacing > 1024 || cfg.underline < 0 ||
	    cfg.underline > cfg.height - (cfg.capsule ? 2 * (cfg.height / 8) : 0))
		fail("invalid geometry or interval");
	if (cfg.stdin_status && fcntl(STDIN_FILENO, F_GETFD) < 0)
		fail("-s requires an open standard input");
	if (check)
		return EXIT_SUCCESS;
	int signals = signal_fd();
	display = wl_display_connect(NULL);
	if (!display)
		fail("could not connect to Wayland");
	struct wl_registry *registry = wl_display_get_registry(display);
	if (!registry)
		fail("failed to initialize Wayland");
	wl_registry_add_listener(registry, &listener, NULL);
	bool clean = run(signals);
	signal(SIGCHLD, SIG_DFL);
	if (!clean)
		fprintf(stderr, "marebar: Wayland connection lost\n");
	struct bar *b, *next;
	struct output *out, *tmp;
	wl_list_for_each_safe(b, next, &bars, link)
		destroy_bar(b);
	workspace_finish();
	wl_list_for_each_safe(out, tmp, &outputs, link)
		remove_global(NULL, registry, out->name);
	if (pointer)
		wl_pointer_destroy(pointer);
	if (seat)
		wl_seat_destroy(seat);
	if (cursor)
		wl_surface_destroy(cursor);
	if (theme)
		wl_cursor_theme_destroy(theme);
	if (manager)
		swc_panel_manager_destroy(manager);
	if (shell)
		zwlr_layer_shell_v1_destroy(shell);
	if (shm)
		wl_shm_destroy(shm);
	if (compositor)
		wl_compositor_destroy(compositor);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
	font_close();
	return clean ? EXIT_SUCCESS : EXIT_FAILURE;
}
