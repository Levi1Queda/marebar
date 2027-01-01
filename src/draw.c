#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bar.h"

static FT_Library library;
static FT_Face face;

struct glyph {
	FcChar32 character;
	FT_Bitmap bitmap;
	size_t bytes;
	int advance, left, top;
	bool valid, rendered;
};

enum { GlyphCacheBytes = 512 * 1024 };
static struct glyph glyphs[256];
static size_t glyph_cache_bytes;

static void
evict_glyph(struct glyph *glyph)
{
	free(glyph->bitmap.buffer);
	glyph_cache_bytes -= glyph->bytes;
	*glyph = (struct glyph){0};
}

static const struct glyph *
load_glyph(FcChar32 ch, bool render, struct glyph *temporary)
{
	struct glyph *glyph = &glyphs[ch % LEN(glyphs)];
	if (glyph->valid && glyph->character == ch) {
		if (!render || glyph->rendered)
			return glyph;
	} else
		evict_glyph(glyph);

	if (FT_Load_Char(face, ch, render ? FT_LOAD_RENDER : FT_LOAD_DEFAULT))
		return NULL;
	FT_GlyphSlot slot = face->glyph;
	if (!glyph->valid) {
		glyph->character = ch;
		glyph->advance = slot->advance.x >> 6;
		glyph->valid = true;
	}
	if (!render)
		return glyph;

	glyph->left = slot->bitmap_left;
	glyph->top = slot->bitmap_top;
	const FT_Bitmap *bitmap = &slot->bitmap;
	if (!bitmap->buffer || !bitmap->width || !bitmap->rows ||
	    (bitmap->pixel_mode != FT_PIXEL_MODE_MONO && bitmap->pixel_mode != FT_PIXEL_MODE_GRAY)) {
		glyph->rendered = true;
		return glyph;
	}
	uint64_t pitch = bitmap->pitch < 0 ? -(int64_t)bitmap->pitch : bitmap->pitch;
	uint64_t bytes = pitch * bitmap->rows;
	if (bytes <= GlyphCacheBytes - glyph_cache_bytes) {
		unsigned char *copy = malloc((size_t)bytes);
		if (copy) {
			memcpy(copy, bitmap->buffer, (size_t)bytes);
			glyph->bitmap = *bitmap;
			glyph->bitmap.buffer = copy;
			glyph->bytes = bytes;
			glyph->rendered = true;
			glyph_cache_bytes += bytes;
			return glyph;
		}
	}
	/* The uncached bitmap is valid until the next glyph load. */
	*temporary = *glyph;
	temporary->bitmap = *bitmap;
	return temporary;
}

static bool
font_size(unsigned pixels)
{
	if (!FT_Set_Pixel_Sizes(face, 0, pixels))
		return true;
	if (FT_IS_SCALABLE(face) || !face->num_fixed_sizes)
		return false;

	int closest = 0;
	FT_Pos distance = 0;
	for (int i = 0; i < face->num_fixed_sizes; ++i) {
		FT_Pos delta = face->available_sizes[i].y_ppem - (FT_Pos)pixels * 64;
		if (delta < 0)
			delta = -delta;
		if (i == 0 || delta < distance) {
			distance = delta;
			closest = i;
		}
	}
	return !FT_Select_Size(face, closest);
}

bool
font_open(void)
{
	FcResult result;
	FcPattern *pattern = FcNameParse((const FcChar8 *)cfg.font);
	if (!pattern)
		return false;
	FcConfigSubstitute(NULL, pattern, FcMatchPattern);
	FcDefaultSubstitute(pattern);
	FcPattern *match = FcFontMatch(NULL, pattern, &result);
	FcPatternDestroy(pattern);
	if (!match)
		return false;
	FcChar8 *path;
	int index = 0;
	double size = 13;
	FcPatternGetInteger(match, FC_INDEX, 0, &index);
	FcPatternGetDouble(match, FC_PIXEL_SIZE, 0, &size);
	bool ok = size >= 1 && size <= 256 &&
	          FcPatternGetString(match, FC_FILE, 0, &path) == FcResultMatch &&
	          !FT_Init_FreeType(&library) &&
	          !FT_New_Face(library, (const char *)path, index, &face) &&
	          font_size((unsigned)(size + 0.5));
	FcPatternDestroy(match);
	return ok;
}

void
font_close(void)
{
	for (size_t i = 0; i < LEN(glyphs); ++i)
		evict_glyph(&glyphs[i]);
	if (face)
		FT_Done_Face(face);
	face = NULL;
	if (library)
		FT_Done_FreeType(library);
	library = NULL;
	FcFini();
}

static uint32_t
blend(uint32_t bg, uint32_t fg, unsigned alpha)
{
	uint32_t rb = 0xff00ff, g = 0x00ff00;
	unsigned a = alpha + (alpha >> 7);
	return 0xff000000 |
	       ((((bg & rb) * (256 - a) + (fg & rb) * a) >> 8) & rb) |
	       ((((bg & g) * (256 - a) + (fg & g) * a) >> 8) & g);
}

static FcChar32
next_character(const char **text, int *length)
{
	FcChar32 ch;
	int n = FcUtf8ToUcs4((const FcChar8 *)*text, &ch, *length);
	if (n <= 0) {
		n = 1;
		ch = 0xfffd;
	}
	*text += n;
	*length -= n;
	return ch;
}

static int
text_width(const char *str)
{
	int width = 0, len = strlen(str);
	while (len && width < MaxBarWidth) {
		const struct glyph *glyph = load_glyph(next_character(&str, &len), false, NULL);
		if (glyph)
			width += glyph->advance;
	}
	return width;
}

/* A null buffer tests whether any glyph coverage fits in the clip. */
static bool
paint_text(const char *str, uint32_t *pixels, int stride, int x, int left, int right, uint32_t fg)
{
	if (left >= right)
		return false;
	int len = strlen(str);
	int baseline = (cfg.height + (int)((face->size->metrics.ascender +
	                                    face->size->metrics.descender) >> 6)) / 2;
	bool painted = false;
	while (len) {
		struct glyph temporary;
		const struct glyph *glyph = load_glyph(next_character(&str, &len), true, &temporary);
		if (!glyph)
			continue;
		/* A trailing combining mark can have ink left of the pen and no advance. */
		if (x >= right && glyph->advance)
			break;
		const FT_Bitmap *b = &glyph->bitmap;
		if (b->buffer) {
			bool mono = b->pixel_mode == FT_PIXEL_MODE_MONO;
			const unsigned char *top = b->buffer;
			if (b->pitch < 0)
				top -= (ptrdiff_t)(b->rows - 1) * b->pitch;
			for (unsigned i = 0; i < b->rows; ++i) {
				int y = baseline - glyph->top + (int)i;
				if (y < 1 || y >= cfg.height - 1)
					continue;
				const unsigned char *row = top + (ptrdiff_t)i * b->pitch;
				for (unsigned j = 0; j < b->width; ++j) {
					int p = x + glyph->left + (int)j;
					if (p < left || p >= right)
						continue;
					unsigned alpha = mono ? 255u * ((row[j / 8] >> (7 - j % 8)) & 1u) : row[j];
					if (!alpha)
						continue;
					if (!pixels)
						return true;
					uint32_t *dst = pixels + y * stride + p;
					*dst = blend(*dst, fg, alpha);
					painted = true;
				}
			}
		}
		x += glyph->advance;
	}
	return painted;
}

struct item {
	struct hit hit;
	const char *label;
	int pad, gap;
	bool active, shortened;
};

struct row {
	struct item items[MaxItems];
	int count, width;
};

static void
fit_status(struct row *r, int width)
{
	for (int i = 0; i < r->count; ++i) {
		struct item *it = &r->items[i];
		if (it->hit.module != Status)
			continue;
		int excess = r->width - width;
		if (excess <= 0)
			return;
		int remaining = it->hit.width - excess;
		if (remaining > 2 * it->pad &&
		    paint_text(it->label, NULL, 0, it->pad, 0, remaining - it->pad, 0)) {
			it->hit.width = remaining;
			it->shortened = true;
			r->width = width;
			return;
		}
		r->width -= it->hit.width + it->gap;
		--r->count;
		memmove(it, it + 1, (r->count - i) * sizeof *it);
		if (i == 0 && r->count) {
			r->width -= it->gap;
			it->gap = 0;
		}
		return;
	}
}

/* A small pixel drawing can replace the menu label without a second font. */
static int
icon(uint32_t *pixels, int stride, int left, int right)
{
	int width = 0, height = 0;
	while (cfg.menu_icon[height]) {
		int n = strlen(cfg.menu_icon[height++]);
		if (n > width)
			width = n;
	}
	if (!pixels)
		return width;
	int top = (cfg.height - height) / 2;
	for (int y = 0; y < height; ++y) {
		if (top + y < 0 || top + y >= cfg.height)
			continue;
		const char *line = cfg.menu_icon[y];
		for (int x = 0; left + x < right && line[x]; ++x) {
			if (line[x] == ' ')
				continue;
			uint32_t color = line[x] == '+' ? cfg.accent : line[x] == '.' ? cfg.muted : cfg.fg;
			pixels[(top + y) * stride + left + x] = 0xff000000 | color;
		}
	}
	return width;
}

static void
add(struct row *r, enum module mod, const char *label, uint32_t id, bool active)
{
	bool graphic = mod == Menu && cfg.menu_icon;
	if ((!graphic && (!label || !*label)) || r->count == MaxItems)
		return;
	int pad = mod == Spaces ? cfg.space_padding : cfg.padding;
	int w = (graphic ? icon(NULL, 0, 0, 0) : text_width(label)) + pad * 2;
	if (w <= 0)
		return;
	int gap = r->count && r->items[r->count - 1].hit.module != mod ? cfg.spacing : 0;
	r->items[r->count++] = (struct item){
		.hit = { 0, w, mod, id }, .label = label, .pad = pad, .gap = gap, .active = active,
	};
	r->width += gap + w;
}

static void
build_row(struct row *r, enum zone zone, struct output *out, const char *columns)
{
	struct space *s;
	for (int i = 0; layout[zone][i] != Modules; ++i) {
		enum module m = layout[zone][i];
		switch (m) {
		case Menu: add(r, m, cfg.title, 0, false); break;
		case Spaces: {
			/* Every other module occurs at most once across all zones. */
			int remaining = MaxItems - (Modules - 1);
			wl_list_for_each(s, &spaces, link) {
				if (!remaining)
					break;
				const struct space_state *state = &s->current;
				if (out && out->group && state->group == out->group && !state->hidden && *state->name) {
					const char *label = state->active ? cfg.workspace_active : cfg.workspace_inactive;
					if (label && !*label)
						continue;
					add(r, m, label ? label : state->name, s->id, state->active);
					--remaining;
				}
			}
			break;
		}
		case Columns: add(r, m, columns, 0, false); break;
		case Network: add(r, m, status.network, 0, status.offline); break;
		case Battery: add(r, m, status.battery, 0, status.low); break;
		case Clock: add(r, m, status.clock, 0, false); break;
		case Status: add(r, m, status.text, 0, false); break;
		default: break;
		}
	}
}

int
hit_test(const struct bar *bar, int x)
{
	for (int i = 0; i < bar->count; ++i)
		if (x >= bar->hits[i].x && x < bar->hits[i].x + bar->hits[i].width)
			return i;
	return -1;
}

static void
paint(struct bar *bar, uint32_t *pixels, struct row *r, int start, int end)
{
	int x = start;
	int inset = cfg.capsule ? cfg.height / 8 : 0;
	for (int i = 0; i < r->count && x < end && bar->count < MaxItems; ++i) {
		struct item *it = &r->items[i];
		enum module m = it->hit.module;
		bool underline = m == Spaces && it->active && cfg.underline;
		uint32_t bg = it->active && !underline ? cfg.accent : cfg.bg;
		uint32_t fg = it->active ? cfg.selected : m == Spaces ? cfg.muted : cfg.fg;
		int left = x == start ? x : x + it->gap;
		if (left >= end)
			break;
		int stop = left + it->hit.width;
		if (stop > end)
			stop = end;
		x = left;
		if (!it->active && bar->pointer >= x && bar->pointer < stop && m != Battery) {
			bg = cfg.hover;
			fg = cfg.fg;
		}
		it->hit.x = x;
		it->hit.width = stop - x;
		bar->hits[bar->count++] = it->hit;
		for (int y = inset; (bg != cfg.bg || underline) && y < cfg.height - inset; ++y) {
			uint32_t *row = pixels + y * bar->width;
			uint32_t color = underline && y >= cfg.height - inset - cfg.underline ? cfg.accent : bg;
			for (int j = x; j < stop; ++j)
				row[j] = 0xff000000 | color;
		}
		if (m == Menu && cfg.menu_icon)
			icon(pixels, bar->width, x + it->pad, stop);
		else
			paint_text(it->label, pixels, bar->width, x + it->pad, x,
			           it->shortened ? stop - it->pad : stop, fg);
		x = stop;
	}
}

static void
draw_capsule(struct bar *bar, uint32_t *pixels, struct row *row)
{
	if (!row->count)
		return;

	int radius = cfg.height / 2;
	if (radius > bar->width / 4)
		radius = bar->width / 4;
	fit_status(row, bar->width - 2 * radius);
	if (!row->count)
		return;
	int width = row->width + 2 * radius;
	if (width > bar->width)
		width = bar->width;
	int left = (bar->width - width) / 2, right = left + width;
	uint32_t bg = 0xff000000 | cfg.bg;
	for (int y = 0; y < cfg.height; ++y) {
		uint32_t *line = pixels + y * bar->width;
		for (int x = left; x < right; ++x)
			line[x] = bg;
	}
	paint(bar, pixels, row, left + radius, right - radius);

	/* Sample the corners on a quarter-pixel grid and write premultiplied ARGB. */
	for (int y = 0; y < radius; ++y) {
		int top = y * bar->width, bottom = (cfg.height - 1 - y) * bar->width;
		for (int x = 0; x < radius; ++x) {
			unsigned coverage = 0;
			for (int dy = 1; dy < 4; dy += 2) {
				for (int dx = 1; dx < 4; dx += 2) {
					int u = 4 * (radius - x) - dx, v = 4 * (radius - y) - dy;
					coverage += u * u + v * v <= 16 * radius * radius;
				}
			}
			uint32_t color = ((255 * coverage / 4) << 24) |
			                 (blend(0, cfg.bg, 255 * coverage / 4) & 0xffffff);
			pixels[top + left + x] = pixels[top + right - 1 - x] = color;
			pixels[bottom + left + x] = pixels[bottom + right - 1 - x] = color;
		}
	}
}

void
draw(struct bar *bar, uint32_t *pixels)
{
	struct row rows[Zones] = {0};
	char columns[32] = {0};
	if (status.total)
		snprintf(columns, sizeof columns, "%d/%d", status.current, status.total);
	bar->count = 0;
	if (cfg.capsule) {
		memset(pixels, 0, (size_t)bar->width * cfg.height * sizeof *pixels);
		for (int i = 0; i < Zones; ++i)
			build_row(&rows[Center], i, bar->output, columns);
		draw_capsule(bar, pixels, &rows[Center]);
		return;
	}
	for (int i = 0; i < bar->width * cfg.height; ++i)
		pixels[i] = 0xff000000 | cfg.bg;
	for (int i = 0; i < Zones; ++i)
		build_row(&rows[i], i, bar->output, columns);
	/* Give status only the space left by the other modules in all zones. */
	int total = rows[Left].width + rows[Center].width + rows[Right].width;
	for (int i = 0; i < Zones; ++i)
		fit_status(&rows[i], bar->width - total + rows[i].width);
	int w = bar->width, l = rows[Left].width, r = rows[Right].width;
	if (l + r > w) {
		if (l > w / 2 && r > w / 2)
			l = w / 2;
		else if (l > w / 2)
			l = w - r;
		r = w - l;
	}
	int c = rows[Center].width;
	if (c > w - l - r)
		c = w - l - r;
	int x = (w - c) / 2;
	if (x < l)
		x = l;
	if (x + c > w - r)
		x = w - r - c;
	paint(bar, pixels, &rows[Left], 0, l);
	paint(bar, pixels, &rows[Center], x, x + c);
	paint(bar, pixels, &rows[Right], w - r, w);
}
