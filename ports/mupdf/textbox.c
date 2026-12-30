/* textbox.h says what this is. */
#include "textbox.h"

#include <SDL.h>
#include <string.h>

/* A character as it is set out: its glyph, how far along its line, its width, its line, and whether it runs right to left
   (an odd level). One more than there are characters: the end, where the caret may stand. */
struct cell { fz_font *font; int gid, line; float x, w; unsigned char level; };

struct textbox
{
	fz_font *font;
	int fixed;
	uint32_t *rune, *was;         /* the text; and as it was before the last step (NULL: none) */
	int n, was_n;
	int caret, mark;              /* what is between them is selected */
	int step;                     /* what the last change was, so that letters typed one after another are one step */
	struct cell *cell;
	int *starts, *order;          /* the lines' first characters; and a line's in the order they are seen */
	int lines, top, shown;
	int stale;
	float width, size, goal;      /* goal: how far along the caret keeps to going up and down (-1: where it is) */
};

enum { STEP_NONE, STEP_TYPE, STEP_DELETE, STEP_OTHER };

#define LEADING 1.35f

static int is_space(uint32_t c) { return c == ' ' || c == '\t' || c == '\n'; }
static int is_word(uint32_t c) { return c > 127 || SDL_isalnum((int)c); }

/* UTF-8 to at most `most` characters of `to` (may be NULL, to count): line ends as \n, other controls as spaces. */
static int decode(uint32_t *to, int most, const char *s, int *cut)
{
	int n = 0, c;
	while (*s)
	{
		s += fz_chartorune(&c, s);
		if (c == '\r')
		{
			if (*s == '\n')
				continue;
			c = '\n';
		}
		if ((c < 32 && c != '\n' && c != '\t') || c == 127)
			c = ' ';
		if (n == most)
		{
			if (cut)
				*cut = 1;
			break;
		}
		if (to)
			to[n] = (uint32_t)c;
		n++;
	}
	return n;
}

textbox *tb_new(fz_context *ctx, fz_font *font, const char *utf8, int fixed, int *cut)
{
	textbox *tb = fz_malloc_struct(ctx, textbox);
	*cut = 0;
	fz_try(ctx)
	{
		tb->rune = fz_malloc(ctx, (TEXTBOX_MOST + 1) * sizeof *tb->rune);
		tb->cell = fz_malloc(ctx, (TEXTBOX_MOST + 1) * sizeof *tb->cell);
		tb->starts = fz_malloc(ctx, (TEXTBOX_MOST + 2) * sizeof *tb->starts);
		tb->order = fz_malloc(ctx, (TEXTBOX_MOST + 1) * sizeof *tb->order);
	}
	fz_catch(ctx)
	{
		tb_drop(ctx, tb);
		fz_rethrow(ctx);
	}
	tb->font = font;
	tb->fixed = fixed;
	tb->n = decode(tb->rune, TEXTBOX_MOST, utf8, cut);
	tb->caret = tb->mark = fixed ? 0 : tb->n;
	tb->goal = -1;
	tb->stale = tb->shown = 1;
	return tb;
}

void tb_drop(fz_context *ctx, textbox *tb)
{
	if (!tb)
		return;
	fz_free(ctx, tb->rune);
	fz_free(ctx, tb->was);
	fz_free(ctx, tb->cell);
	fz_free(ctx, tb->starts);
	fz_free(ctx, tb->order);
	fz_free(ctx, tb);
}

static char *encode(fz_context *ctx, const uint32_t *rune, int n)
{
	char *s = fz_malloc(ctx, (size_t)n * 4 + 1), *p = s;
	for (int i = 0; i < n; i++)
		p += fz_runetochar(p, (int)rune[i]);
	*p = 0;
	return s;
}

char *tb_text(fz_context *ctx, textbox *tb) { return encode(ctx, tb->rune, tb->n); }

/* ---- Setting out ---- */

static void on_fragment(const uint32_t *at, size_t len, int level, int script, void *arg)
{
	textbox *tb = arg;
	for (size_t i = 0; i < len; i++)
		tb->cell[(at - tb->rune) + i].level = (unsigned char)level;
}

/* The characters a to b, one line, given their places: in the order they are seen (each run of an odd level turned round,
   from the highest level down), from the left, or against the right for a paragraph that runs so. */
static void place(textbox *tb, int a, int b, int rtl)
{
	int most = 0, n = b - a;
	float x = 0, seen = 0;
	for (int i = 0; i < n; i++)
	{
		tb->order[i] = a + i;
		most = fz_maxi(most, tb->cell[a + i].level);
	}
	for (; most > 0; most--)
		for (int i = 0; i < n; i++)
		{
			int j = i;
			while (j < n && tb->cell[tb->order[j]].level >= most)
				j++;
			for (int p = i, q = j - 1; p < q; p++, q--)
			{
				int t = tb->order[p];
				tb->order[p] = tb->order[q];
				tb->order[q] = t;
			}
			i = fz_maxi(i, j - 1);
		}
	if (rtl)
	{
		for (int i = 0; i < n; i++)
			seen += tb->cell[a + i].w;
		x = fz_max(0, tb->width - seen);
	}
	for (int i = 0; i < n; i++)
	{
		struct cell *c = &tb->cell[tb->order[i]];
		c->x = x;
		x += c->w;
	}
}

int tb_layout(fz_context *ctx, textbox *tb, float width, float size)
{
	int far = 0;
	if (!tb->stale && tb->width == width && tb->size == size)
		return tb->lines;
	tb->width = width;
	tb->size = size;
	tb->lines = 0;
	for (int i = 0; i < tb->n; i++)
	{
		struct cell *c = &tb->cell[i];
		uint32_t r = tb->rune[i];
		c->level = 0;
		c->font = tb->font;
		c->gid = r == '\n' ? 0 : fz_encode_character_with_fallback(ctx, tb->font, r == '\t' ? ' ' : (int)r, 0, FZ_LANG_UNSET, &c->font);
		c->w = r == '\n' ? 0 : fz_advance_glyph(ctx, c->font, c->gid, 0) * size * (r == '\t' ? 4 : 1);
		far |= r >= 0x590;
	}
	for (int a = 0, b; a < tb->n; a = b)
	{
		/* A paragraph: to its line end. */
		fz_bidi_direction dir = FZ_BIDI_NEUTRAL;
		for (b = a; b < tb->n && tb->rune[b] != '\n'; b++) {}
		if (far && b > a)
			fz_bidi_fragment_text(ctx, tb->rune + a, b - a, &dir, on_fragment, tb, 0);
		if (b < tb->n)
			b++;
		for (int i = a; i < b;)
		{
			/* A line of it: as many words as fit, or as many letters of one too long. */
			float x = 0;
			int end = i, space = i;
			while (end < b && (end == i || is_space(tb->rune[end]) || x + tb->cell[end].w <= width))
			{
				x += tb->cell[end].w;
				if (is_space(tb->rune[end++]))
					space = end;
			}
			if (end < b && space > i)
				end = space;
			for (int j = i; j < end; j++)
				tb->cell[j].line = tb->lines;
			place(tb, i, end, dir == FZ_BIDI_RTL);
			tb->starts[tb->lines++] = i;
			i = end;
		}
	}
	/* The end: after the last character, or on a line of its own. */
	{
		struct cell *end = &tb->cell[tb->n];
		memset(end, 0, sizeof *end);
		if (tb->n == 0 || tb->rune[tb->n - 1] == '\n')
			tb->starts[tb->lines++] = tb->n;
		else
			end->x = end[-1].level & 1 ? end[-1].x : end[-1].x + end[-1].w;
		end->line = tb->lines - 1;
	}
	tb->starts[tb->lines] = tb->n + 1;
	tb->stale = 0;
	return tb->lines;
}

static float caret_x(textbox *tb, int i)
{
	struct cell *c = &tb->cell[i];
	return i < tb->n && (c->level & 1) ? c->x + c->w : c->x;
}

/* The place in the text nearest to x along a line. */
static int place_at(textbox *tb, int line, float x)
{
	int a, b, best;
	float least = 1e30f;
	if (line < 0)
		return 0;
	if (line >= tb->lines)
		return tb->n;
	a = tb->starts[line];
	b = tb->starts[line + 1];
	best = a;
	/* (The next line's first place is not on this one.) */
	for (int i = a; i < b; i++)
	{
		float d = fz_abs(caret_x(tb, i) - x);
		if (d < least)
		{
			least = d;
			best = i;
		}
	}
	return best;
}

/* The caret's line brought into view (`shown` lines are). */
static void follow(textbox *tb)
{
	int line = tb->cell[tb->caret].line;
	if (line < tb->top)
		tb->top = line;
	if (line >= tb->top + tb->shown)
		tb->top = line - tb->shown + 1;
}

/* ---- Changing ---- */

/* About to change: the text kept as it is, unless this goes on with what the last change did. */
static void keep(fz_context *ctx, textbox *tb, int step)
{
	if (step != tb->step || step == STEP_OTHER)
	{
		uint32_t *was = fz_malloc(ctx, (TEXTBOX_MOST + 1) * sizeof *was);
		memcpy(was, tb->rune, (size_t)tb->n * sizeof *was);
		fz_free(ctx, tb->was);
		tb->was = was;
		tb->was_n = tb->n;
	}
	tb->step = step;
}

static void swap(textbox *tb)
{
	uint32_t *rune = tb->rune;
	int n = tb->n;
	if (!tb->was)
		return;
	tb->rune = tb->was;
	tb->n = tb->was_n;
	tb->was = rune;
	tb->was_n = n;
	tb->caret = tb->mark = tb->n;
	tb->step = STEP_NONE;
	tb->stale = 1;
}

/* What is from a to b goes, and the caret stands there. */
static void cut_out(textbox *tb, int a, int b)
{
	memmove(tb->rune + a, tb->rune + b, (size_t)(tb->n - b) * sizeof *tb->rune);
	tb->n -= b - a;
	tb->caret = tb->mark = a;
	tb->goal = -1;
	tb->stale = 1;
}

static int low(textbox *tb) { return fz_mini(tb->caret, tb->mark); }
static int high(textbox *tb) { return fz_maxi(tb->caret, tb->mark); }

void tb_insert(fz_context *ctx, textbox *tb, const char *utf8)
{
	int n = decode(NULL, TEXTBOX_MOST, utf8, NULL);
	if (tb->fixed || n == 0)
		return;
	keep(ctx, tb, n == 1 && tb->caret == tb->mark ? STEP_TYPE : STEP_OTHER);
	cut_out(tb, low(tb), high(tb));
	n = fz_mini(n, TEXTBOX_MOST - tb->n);
	memmove(tb->rune + tb->caret + n, tb->rune + tb->caret, (size_t)(tb->n - tb->caret) * sizeof *tb->rune);
	decode(tb->rune + tb->caret, n, utf8, NULL);
	tb->n += n;
	tb->caret = tb->mark = tb->caret + n;
}

static int word_back(textbox *tb, int i)
{
	while (i > 0 && !is_word(tb->rune[i - 1])) i--;
	while (i > 0 && is_word(tb->rune[i - 1])) i--;
	return i;
}

static int word_on(textbox *tb, int i)
{
	while (i < tb->n && is_word(tb->rune[i])) i++;
	while (i < tb->n && !is_word(tb->rune[i])) i++;
	return i;
}

static void copy(fz_context *ctx, textbox *tb)
{
	if (tb->caret != tb->mark)
	{
		char *s = encode(ctx, tb->rune + low(tb), high(tb) - low(tb));
		SDL_SetClipboardText(s);
		fz_free(ctx, s);
	}
}

void tb_key(fz_context *ctx, textbox *tb, int key, int mods)
{
	int shift = mods & 1, ctrl = mods & 4, to = -1, i = tb->caret, line;
	int some = tb->caret != tb->mark;
	float goal = -1;
	tb_layout(ctx, tb, tb->width, tb->size);
	line = tb->cell[i].line;
	/* (The older keys for the clipboard.) */
	if (key == SDLK_INSERT && (shift || ctrl))
		key = ctrl ? SDLK_c : SDLK_v, ctrl = 4;
	else if (key == SDLK_DELETE && shift)
		key = SDLK_x, ctrl = 4;
	switch (key)
	{
	case SDLK_LEFT: to = ctrl ? word_back(tb, i) : some && !shift ? low(tb) : fz_maxi(0, i - 1); break;
	case SDLK_RIGHT: to = ctrl ? word_on(tb, i) : some && !shift ? high(tb) : fz_mini(tb->n, i + 1); break;
	case SDLK_UP: case SDLK_DOWN: case SDLK_PAGEUP: case SDLK_PAGEDOWN:
	{
		int by = key == SDLK_UP ? -1 : key == SDLK_DOWN ? 1 : key == SDLK_PAGEUP ? -tb->shown : tb->shown;
		goal = tb->goal >= 0 ? tb->goal : caret_x(tb, i);
		to = place_at(tb, line + by, goal);
		break;
	}
	case SDLK_HOME: to = ctrl ? 0 : tb->starts[line]; break;
	case SDLK_END: to = ctrl ? tb->n : tb->starts[line + 1] - 1; break;
	case SDLK_a:
		if (ctrl)
		{
			tb->mark = 0;
			tb->caret = tb->n;
		}
		break;
	case SDLK_c: if (ctrl) copy(ctx, tb); break;
	}
	if (to >= 0)
	{
		tb->caret = to;
		if (!shift)
			tb->mark = to;
		tb->goal = goal;
		tb->step = STEP_NONE;
	}
	else if (!tb->fixed)
		switch (key)
		{
		case SDLK_RETURN: case SDLK_KP_ENTER: tb_insert(ctx, tb, "\n"); break;
		case SDLK_BACKSPACE:
		case SDLK_DELETE:
			if (!some)
				to = key == SDLK_DELETE ? (ctrl ? word_on(tb, i) : fz_mini(tb->n, i + 1)) : ctrl ? word_back(tb, i) : fz_maxi(0, i - 1);
			else
				to = tb->mark;
			if (to != i)
			{
				keep(ctx, tb, some ? STEP_OTHER : STEP_DELETE);
				cut_out(tb, fz_mini(i, to), fz_maxi(i, to));
			}
			break;
		case SDLK_x:
			if (ctrl && some)
			{
				copy(ctx, tb);
				keep(ctx, tb, STEP_OTHER);
				cut_out(tb, low(tb), high(tb));
			}
			break;
		case SDLK_v:
			if (ctrl)
			{
				char *s = SDL_GetClipboardText();
				if (s)
					tb_insert(ctx, tb, s);
				SDL_free(s);
			}
			break;
		case SDLK_z: case SDLK_y: if (ctrl) swap(tb); break;
		}
	tb_layout(ctx, tb, tb->width, tb->size);
	follow(tb);
}

void tb_press(textbox *tb, float x, float y, int clicks, int extend)
{
	int i = place_at(tb, tb->top + (int)SDL_floorf(fz_clamp(y / (tb->size * LEADING), -1, 1000)), x);
	tb->step = STEP_NONE;
	tb->goal = -1;
	tb->caret = i;
	if (!extend)
		tb->mark = i;
	if (clicks == 2)
	{
		while (tb->mark > 0 && is_word(tb->rune[tb->mark - 1])) tb->mark--;
		while (tb->caret < tb->n && is_word(tb->rune[tb->caret])) tb->caret++;
	}
	follow(tb);
}

void tb_scroll(textbox *tb, int lines) { tb->top = fz_clampi(tb->top + lines, 0, fz_maxi(0, tb->lines - tb->shown)); }

/* ---- Drawing ---- */

void tb_fill(fz_context *ctx, fz_pixmap *to, fz_irect r, int rgb)
{
	int stride = fz_pixmap_stride(ctx, to);
	r = fz_intersect_irect(r, fz_pixmap_bbox(ctx, to));
	for (int y = r.y0; y < r.y1; y++)
	{
		unsigned char *d = fz_pixmap_samples(ctx, to) + (size_t)y * stride + r.x0 * 3;
		for (int x = r.x0; x < r.x1; x++, d += 3)
		{
			d[0] = rgb >> 16;
			d[1] = rgb >> 8 & 255;
			d[2] = rgb & 255;
		}
	}
}

void tb_draw(fz_context *ctx, textbox *tb, fz_pixmap *to, fz_irect area)
{
	float ink[3] = { 0, 0, 0 }, lead = tb->size * LEADING;
	int thick = fz_maxi(1, (int)(tb->size / 13 + 0.5f)), last;
	fz_text *text = NULL;
	fz_device *dev = NULL;
	tb_layout(ctx, tb, tb->width, tb->size);
	tb->shown = fz_maxi(1, (int)((area.y1 - area.y0) / lead + 0.01f));
	if (tb->lines <= tb->shown)
		tb->top = 0;
	last = fz_mini(tb->lines, tb->top + tb->shown);
	fz_var(text);
	fz_var(dev);
	fz_try(ctx)
	{
		text = fz_new_text(ctx);
		for (int l = tb->top; l < last; l++)
		{
			float y = area.y0 + (l - tb->top) * lead;
			for (int i = tb->starts[l]; i < tb->starts[l + 1] && i < tb->n; i++)
			{
				struct cell *c = &tb->cell[i];
				float x = area.x0 + c->x;
				if (i >= low(tb) && i < high(tb))
					tb_fill(ctx, to, fz_make_irect((int)x, (int)y, (int)(x + fz_max(c->w, tb->rune[i] == '\n' ? tb->size / 3 : 0)) + 1, (int)(y + lead)), 0xa8c8f0);
				if (!is_space(tb->rune[i]))
					fz_show_glyph(ctx, text, c->font, fz_make_matrix(tb->size, 0, 0, -tb->size, x, y + tb->size), c->gid, (int)tb->rune[i], 0, c->level, FZ_BIDI_LTR, FZ_LANG_UNSET);
			}
		}
		dev = fz_new_draw_device(ctx, fz_identity, to);
		fz_fill_text(ctx, dev, text, fz_identity, fz_device_rgb(ctx), ink, 1, fz_default_color_params);
		fz_close_device(ctx, dev);
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_text(ctx, text);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
	if (!tb->fixed && tb->cell[tb->caret].line >= tb->top && tb->cell[tb->caret].line < last)
	{
		int x = area.x0 + (int)caret_x(tb, tb->caret), y = area.y0 + (int)((tb->cell[tb->caret].line - tb->top) * lead);
		tb_fill(ctx, to, fz_make_irect(x, y, x + thick, y + (int)lead), 0xc00000);
	}
	/* More than is shown: a thin bar at the right says where in it this is. */
	if (tb->lines > tb->shown)
	{
		int all = area.y1 - area.y0, x = area.x1 + 2 * thick, h = fz_maxi(8 * thick, all * tb->shown / tb->lines);
		int y = area.y0 + (int)((float)(all - h) * tb->top / (tb->lines - tb->shown));
		tb_fill(ctx, to, fz_make_irect(x, y, x + 3 * thick, y + h), 0x8c8c70);
	}
}
