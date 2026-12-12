/*
 * `mutool view`: OSSys's front end for MuPDF's viewer core (platform/x11/pdfapp.c, MuPDF's own,
 * unchanged), drawing through SDL 2 (toolchains/ports/sdl2: a pixel surface in a canvas window of
 * the desktop, raw input), so no X server is needed. Written for OSSys; it is compiled into mutool
 * (patches/mutool-view.patch adds the command), which as a whole is AGPL-3.0-or-later, MuPDF's licence.
 *
 * pdfapp.c keeps the document, the page and the view (resolution, rotation, panning, search,
 * selection, links) and calls the win* functions below for what a window system does. This file
 * gives it a window, shows its pixmap, turns SDL's events into its keys and mouse buttons (as X's
 * numbers: 1 select, 2 middle, 3 right, 4/5 the wheel, 6/7 the wheel sideways; modifiers 1 Shift,
 * 4 Ctrl, 8 Alt), and draws the line along the top (search, messages, the page number) with
 * MuPDF's own Helvetica.
 *
 * The window is made before the document is opened, but the desktop shows it only with its first
 * frame (SDL's ossys driver opens the canvas at the first present), so it appears with the page
 * drawn, at the page's size (at most nine tenths of the desktop: pdfapp's shrinkwrap).
 *
 * On a dense screen (more than one of the screen's pixels to each of the desktop's: a high-density
 * display, the browser's zoom or the desktop's own Zoom) the window is a high-density one
 * (SDL_WINDOW_ALLOW_HIGHDPI): it is as big on the desktop as it would be otherwise, but holds that
 * many more pixels, and the page is drawn at that many times the resolution, so its text is as
 * sharp as the screen. pdfapp works in the window's pixels throughout; SDL's sizes and the
 * pointer, which are in the desktop's pixels (points), are turned into them here, and the
 * resolution shown in the title (and given with -r) is per desktop pixel, so 96 dpi is the page at
 * its real size on any screen. The density is the screen's when the window is made.
 *
 * The page fits the window: once the user has given the window a size of their own, the page is drawn
 * as wide as the window (Fit width, the page scrolling up and down) or whole within it (Fit page),
 * and again whenever the window's size, the page or its rotation changes, so a larger window is a
 * larger page and not a page with grey round it. Zoom in, Zoom out and Actual size (+, - and z, and
 * the wheel with Ctrl) choose a size that then stays whatever the window's; W and Z, or Zoom on the
 * menu, fit it again. Until the window is resized it is the page's size, as pdfapp makes it.
 *
 * While the whole document cannot be seen (more than one page, or the one page taller than the
 * window) a scroll bar at the window's right stands for the whole of it, first page to last: the
 * thumb is where the window is in the document (the pages before this one and how far down this
 * one it is) and as long as the share of it the window shows. Dragging the thumb, or pressing in
 * the trough, turns to the page that place falls in and scrolls within it. pdfapp is told the
 * window is narrower by the bar (its width, 14 of the desktop's pixels, is taken from the page
 * area, so a fit leaves nothing under it, and a window still the page's size grows by it). Within
 * the page a drag scrolls at once; to another page, only the thumb and the page number follow the
 * pointer until it rests (60 ms, or 200 ms while it keeps moving), so pages are not drawn for
 * every movement.
 *
 * With no file it is an empty window titled "PDF" saying what to drop on it. A file dropped on the
 * window (SDL_DROPFILE: the desktop's item-drop, from a Filer viewer) is opened in it in place of
 * what it showed, and so is a path typed into Open on the window's menu (the menu button; SDL's
 * SDL_ossys.h shows the desktop's menu). A file that cannot be opened so leaves the window empty,
 * saying why along the top. Print on the menu hands the document to lpr, which has the browser
 * print it (a document that is not a PDF is made one first by `mutool convert`).
 */
#include "pdfapp.h"

#include <SDL.h>
#include <SDL_ossys.h>

#include <errno.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static pdfapp_t app;
static SDL_Window *window;
static SDL_Cursor *cursors[4];
static fz_font *ui_font;

static int closing, dirty, dirty_search, just_copied;
static int asked_w = -1, asked_h = -1;   /* the size pdfapp last asked for */
static int resize_w = -1, resize_h = -1; /* a size the window was given, not yet told to pdfapp */
static int mouse_x, mouse_y;

static char message[1024];
static Uint32 message_until;      /* when the message (or the page number) is taken away; 0 none */
static int showing_page;
static Uint32 advance_at;
static int advance_scheduled;
static char *password;
static int password_given;
static int have_doc;              /* a document is open (else the window is empty, waiting for one) */
static int opening;               /* opening one from a drop or the menu: an error is not the end of the program */
static char *wanted;              /* a file to open, dropped or typed (SDL_malloc'd) */
static int menu_x = -1, menu_y;   /* where the menu button went down (the right one: up there without a drag shows the menu) */
/* How the page is sized: as chosen (zoom), or to the window. What it was last fitted for is kept, so it is
   fitted once for each size of window, page and rotation. */
static enum { FIT_NONE, FIT_WIDTH, FIT_PAGE } fit = FIT_WIDTH;
static int fit_w, fit_h, fit_page, fit_rotate;
static float density = 1;         /* the window's pixels to each of the desktop's (SDL's points) */

/* The desktop's pixels as the window's, and the other way. */
static int px(float points) { return (int)(points * density + 0.5f); }
static int pt(int pixels) { return (int)(pixels / density + 0.5f); }

/* The scroll bar: its width while shown (else 0; pdfapp's window, app.winw, is the window less it), the
   buttons that went down on it (their release is the bar's, not pdfapp's), and a drag of its thumb: the
   thumb's length and top, where the pointer holds it, the share of a page the window showed when it
   began, the page it began on, and the place in the document it stands for (pages, from 0). A page to
   turn to is turned to at turn_at. */
static int bar, bar_buttons, bar_redraw;
static int dragging, drag_len, drag_top, drag_grab, drag_from;
static double drag_vis, drag_pos;
static int turn_pending;
static Uint32 turn_at, turn_since;

static void say(int ms, const char *text)
{
	fz_strlcpy(message, text, sizeof message);
	message_until = SDL_GetTicks() + ms;
	if (!message_until)
		message_until = 1;
	dirty = 1;
}

void winwarn(pdfapp_t *a, char *s) { say(4000, s); }

void winerror(pdfapp_t *a, char *s)
{
	/* (pdfapp calls this from its handlers; a file opened from the window is given up, not the program.) */
	if (opening)
		fz_throw(a->ctx, FZ_ERROR_GENERIC, "%s", s);
	fprintf(stderr, "mupdf: %s\n", s);
	exit(1);
}

void winalert(pdfapp_t *a, pdf_alert_event *alert)
{
	char text[1024];
	fz_snprintf(text, sizeof text, "%s: %s", alert->title ? alert->title : "Alert", alert->message ? alert->message : "");
	say(6000, text);
}

void winprint(pdfapp_t *a) { say(3000, "Printing is not available."); }

char *winpassword(pdfapp_t *a, char *filename)
{
	/* Only the one given with -p, once: there is no box to type one into. */
	if (opening)
		return NULL;
	if (password_given++ || !password)
	{
		fprintf(stderr, "mupdf: %s needs a password (give it with -p)\n", filename);
		return NULL;
	}
	return password;
}

char *wintextinput(pdfapp_t *a, char *inittext, int retry) { return NULL; }
int winchoiceinput(pdfapp_t *a, int nopts, const char *opts[], int *nvals, const char *vals[]) { return 0; }
int winsavequery(pdfapp_t *a) { return DISCARD; }
int wingetsavepath(pdfapp_t *a, char *buf, int len) { return 0; }
int winquery(pdfapp_t *a, const char *query) { return QUERY_NO; }
int wingetcertpath(pdfapp_t *a, char *buf, int len) { return 0; }
void winclose(pdfapp_t *a) { closing = 1; }
void winrepaint(pdfapp_t *a) { dirty = 1; }
void winrepaintsearch(pdfapp_t *a) { dirty_search = 1; }
void winreloadpage(pdfapp_t *a) { pdfapp_reloadpage(a); }

void winreplacefile(pdfapp_t *a, char *source, char *target)
{
	if (rename(source, target) != 0)
		pdfapp_warn(a, "cannot replace %s: %s", target, strerror(errno));
}

void wincopyfile(pdfapp_t *a, char *source, char *target)
{
	FILE *in = fopen(source, "rb"), *out = in ? fopen(target, "wb") : NULL;
	char buf[65536];
	size_t n;
	if (in && out)
		while ((n = fread(buf, 1, sizeof buf, in)) > 0)
			fwrite(buf, 1, n, out);
	if (!in || !out)
		pdfapp_warn(a, "cannot copy to %s: %s", target, strerror(errno));
	if (out)
		fclose(out);
	if (in)
		fclose(in);
}

void wincursor(pdfapp_t *a, int curs)
{
	if (curs >= 0 && curs < 4 && cursors[curs])
		SDL_SetCursor(cursors[curs]);
}

void wintitle(pdfapp_t *a, char *title)
{
	/* pdfapp's "(N dpi)" is per pixel of the window: shown per pixel of the desktop. */
	char shown[512];
	char *at = strrchr(title, '(');
	float dpi;
	if (density != 1 && at && sscanf(at, "(%g dpi)", &dpi) == 1)
	{
		snprintf(shown, sizeof shown, "%.*s(%g dpi)", (int)(at - title), title, dpi / density);
		title = shown;
	}
	SDL_SetWindowTitle(window, title);
}

void winhelp(pdfapp_t *a) { fprintf(stderr, "%s\n%s", pdfapp_version(a), pdfapp_usage(a)); }

void winresize(pdfapp_t *a, int w, int h)
{
	if (w < 1 || h < 1)
		return;
	/* (The page's size, asked for by a window shrink-wrapped to it: and the scroll bar's beside it, if the
	   document is more than this one page or the page is taller than the window.) */
	bar = a->image && a->pagecount > 0 && (a->pagecount > 1 || a->imgh > h) ? px(14) : 0;
	SDL_SetWindowSize(window, pt(w + bar), pt(h));
	SDL_GetWindowSizeInPixels(window, &w, &h);
	/* (What it got: with more than one pixel to a point, the nearest whole number of points.) */
	asked_w = w;
	asked_h = h;
	/* Told to pdfapp before the next frame, which places the page in the window anew. */
	resize_w = w;
	resize_h = h;
}

void winfullscreen(pdfapp_t *a, int state)
{
	SDL_SetWindowFullscreen(window, state ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

int winisresolutionacceptable(pdfapp_t *a, fz_matrix ctm)
{
	/* The pixmap's bytes must stay well inside an int. */
	fz_irect r = fz_round_rect(fz_transform_rect(a->page_bbox, ctm));
	int w = r.x1 - r.x0, h = r.y1 - r.y0;
	return h <= 0 || w < (INT_MAX / 4) / h;
}

void winadvancetimer(pdfapp_t *a, float duration)
{
	advance_at = SDL_GetTicks() + (Uint32)(duration * 1000);
	advance_scheduled = 1;
}

void winopenuri(pdfapp_t *a, char *uri)
{
	/* A link out of the document: the desktop's web browser has it (/bin/browse). */
	char *argv[] = { "/bin/browse", uri, NULL };
	pid_t pid;
	if (posix_spawn(&pid, argv[0], NULL, NULL, argv, environ) != 0)
		pdfapp_warn(a, "cannot open %s", uri);
	else
		waitpid(pid, NULL, WNOHANG);
}

/* Text in a band the width of the window from y, h high, drawn by MuPDF in its Helvetica, `size` points
   high, on grey `bg` (0 to 255) in grey `fg`; at the left, or centred. */
static void draw_text(SDL_Surface *to, const char *s, int y, int h, float size, int centred, int bg, int fg)
{
	fz_context *ctx = app.ctx;
	fz_text *text = NULL;
	fz_pixmap *pix = NULL;
	fz_device *dev = NULL;
	float ink[3] = { fg / 255.0f, fg / 255.0f, fg / 255.0f };
	int w = to->w;
	float x = 8 * density;

	fz_var(text);
	fz_var(pix);
	fz_var(dev);
	fz_try(ctx)
	{
		if (!ui_font)
			ui_font = fz_new_base14_font(ctx, "Helvetica");
		pix = fz_new_pixmap(ctx, fz_device_rgb(ctx), w, h, NULL, 0);
		fz_clear_pixmap_with_value(ctx, pix, bg);
		text = fz_new_text(ctx);
		if (centred)
		{
			fz_matrix probe = fz_make_matrix(size, 0, 0, -size, 0, 0);
			fz_show_string(ctx, text, ui_font, probe, s, 0, 0, FZ_BIDI_LTR, FZ_LANG_UNSET);
			fz_rect r = fz_bound_text(ctx, text, NULL, fz_identity);
			x = (w - (r.x1 - r.x0)) / 2 - r.x0;
			fz_drop_text(ctx, text);
			text = NULL;
			text = fz_new_text(ctx);
		}
		fz_show_string(ctx, text, ui_font, fz_make_matrix(size, 0, 0, -size, x, h / 2 + size * 0.35f), s, 0, 0, FZ_BIDI_LTR, FZ_LANG_UNSET);
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		fz_fill_text(ctx, dev, text, fz_identity, fz_device_rgb(ctx), ink, 1, fz_default_color_params);
		fz_close_device(ctx, dev);
		SDL_Surface *line = SDL_CreateRGBSurfaceWithFormatFrom(fz_pixmap_samples(ctx, pix), w, h, 24,
			(int)fz_pixmap_stride(ctx, pix), SDL_PIXELFORMAT_RGB24);
		if (line)
		{
			SDL_Rect at = { 0, y, w, h };
			SDL_BlitSurface(line, NULL, to, &at);
			SDL_FreeSurface(line);
		}
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_text(ctx, text);
		fz_drop_pixmap(ctx, pix);
	}
	fz_catch(ctx)
		fz_report_error(ctx);
}

/* The line along the top (search, messages, the page number). */
static void draw_line(SDL_Surface *to, const char *s) { draw_text(to, s, 0, px(24), 13 * density, 0, 0xff, 0); }

void windrawstring(pdfapp_t *a, int x, int y, char *s)
{
	SDL_Surface *to = SDL_GetWindowSurface(window);
	if (to)
		draw_line(to, s);
}

static void draw_status(SDL_Surface *to)
{
	char line[sizeof app.search + 64];
	if (app.issearching)
		fz_snprintf(line, sizeof line, "%s: %s", app.searchdir < 0 ? "Search back" : "Search", app.search);
	else if (dragging)
		fz_snprintf(line, sizeof line, "Page %d of %d", fz_clampi((int)drag_pos + 1, 1, app.pagecount), app.pagecount);
	else if (message_until && message[0])
		fz_strlcpy(line, message, sizeof line);
	else if (showing_page)
		fz_snprintf(line, sizeof line, "Page %d of %d", app.pageno, app.pagecount);
	else
		return;
	draw_line(to, line);
}

/* Where the window is in the document, in pages from the start of the first, and the share of a page it
   shows (a whole one when the page fits in it). */
static double view_vis(void) { return app.imgh > app.winh ? (double)app.winh / app.imgh : 1; }
static double view_pos(void) { return app.pageno - 1 + (app.imgh > app.winh ? (double)-app.pany / app.imgh : 0); }

/* The thumb's length for that share, and its top for a place: the trough is the whole document, the thumb
   at the top for the first page's top and at the bottom for the last page's end. */
static int thumb_len(double vis)
{
	int l = (int)(app.winh * vis / fz_maxi(app.pagecount, 1) + 0.5);
	return fz_clampi(l, fz_mini(px(20), app.winh), app.winh);
}

static int thumb_top(double pos, double vis, int len)
{
	double range = app.pagecount - vis;
	if (range <= 0 || app.winh <= len)
		return 0;
	return fz_clampi((int)((app.winh - len) * pos / range + 0.5), 0, app.winh - len);
}

static void draw_bar(SDL_Surface *to)
{
	if (!bar)
		return;
	double vis = view_vis();
	int len = dragging ? drag_len : thumb_len(vis);
	int top = dragging ? drag_top : thumb_top(view_pos(), vis, len);
	SDL_Rect trough = { app.winw, 0, bar, to->h }, edge = { app.winw, 0, fz_maxi(1, px(1)), to->h };
	SDL_Rect thumb = { app.winw + px(3), top + px(2), bar - px(5), len - px(4) };
	SDL_FillRect(to, &trough, SDL_MapRGB(to->format, 0xe4, 0xe4, 0xe4));
	SDL_FillRect(to, &edge, SDL_MapRGB(to->format, 0xb4, 0xb4, 0xb4));
	SDL_FillRect(to, &thumb, SDL_MapRGB(to->format, 0x8c, 0x8c, 0x8c));
}

/* Only the bar shown anew (and the line along the top, which gives the page a drag is at): no page drawn. */
static void show_bar(void)
{
	SDL_Surface *to = SDL_GetWindowSurface(window);
	if (!to || !bar)
		return;
	SDL_Rect rects[2] = { { app.winw, 0, bar, to->h }, { 0, 0, to->w, fz_mini(px(24), to->h) } };
	draw_status(to);
	draw_bar(to);
	SDL_UpdateWindowSurfaceRects(window, rects, 2);
}

static void show(int whole)
{
	SDL_Surface *to = SDL_GetWindowSurface(window);
	if (!to)
		return;
	if (whole && !have_doc)
	{
		/* Empty: what to do, in the middle. */
		SDL_FillRect(to, NULL, SDL_MapRGB(to->format, 0xdd, 0xdd, 0xdd));
		draw_text(to, "Drop a PDF, EPUB, XPS or CBZ file here", to->h / 2 - px(30), px(36), 18 * density, 1, 0xdd, 0x20);
		draw_text(to, "or type its path in Open on the menu", to->h / 2 + px(6), px(28), 13 * density, 1, 0xdd, 0x60);
	}
	else if (whole)
	{
		SDL_FillRect(to, NULL, app.invert ? SDL_MapRGB(to->format, 0, 0, 0) : SDL_MapRGB(to->format, 0x70, 0x70, 0x70));
		if (app.image)
		{
			fz_context *ctx = app.ctx;
			int w = fz_pixmap_width(ctx, app.image), h = fz_pixmap_height(ctx, app.image);
			int n = fz_pixmap_components(ctx, app.image), stride = (int)fz_pixmap_stride(ctx, app.image);
			unsigned char *samples = fz_pixmap_samples(ctx, app.image), *rgba = NULL;
			SDL_Surface *page = NULL;

			/* The selection being made (or just copied) and the search hits are shown inverted. */
			if (app.iscopying || just_copied)
			{
				pdfapp_invert(&app, app.selr);
				just_copied = 1;
			}
			pdfapp_inverthit(&app);

			if (n == 4)
				page = SDL_CreateRGBSurfaceWithFormatFrom(samples, w, h, 32, stride, SDL_PIXELFORMAT_RGBA32);
			else if (n == 2 && (rgba = malloc((size_t)w * h * 4)) != NULL)
			{
				/* Grey and alpha (the grey view, 'c'). */
				for (int y = 0; y < h; y++)
					for (int x = 0; x < w; x++)
					{
						unsigned char *s = samples + (size_t)y * stride + x * 2, *d = rgba + ((size_t)y * w + x) * 4;
						d[0] = d[1] = d[2] = s[0];
						d[3] = s[1];
					}
				page = SDL_CreateRGBSurfaceWithFormatFrom(rgba, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
			}
			if (page)
			{
				SDL_Rect at = { app.panx, app.pany, w, h };
				SDL_SetSurfaceBlendMode(page, SDL_BLENDMODE_NONE);
				SDL_BlitSurface(page, NULL, to, &at);
				SDL_FreeSurface(page);
			}
			free(rgba);

			pdfapp_inverthit(&app);
			if (just_copied)
				pdfapp_invert(&app, app.selr);
		}
	}
	draw_status(to);
	draw_bar(to);
	SDL_UpdateWindowSurface(window);
}

void windocopy(pdfapp_t *a)
{
	static unsigned short ucs[1 << 16];
	static char utf8[(1 << 16) * 3 + 1];
	char *p = utf8;
	if (!have_doc)
		return;
	pdfapp_oncopy(a, ucs, (int)(sizeof ucs / sizeof ucs[0]));
	for (unsigned short *c = ucs; *c; c++)
		p += fz_runetochar(p, *c);
	*p = 0;
	if (utf8[0])
		SDL_SetClipboardText(utf8);
}

/* The page made to fit the window, if it is to and was not for this window, page and rotation. Not while the
   window is still the page's own size (shrink-wrapped: pdfapp sizes the window by the page then). */
static void fit_page_to_window(void)
{
	if (!have_doc || fit == FIT_NONE || app.shrinkwrap || !app.image || app.imgw < 1 || app.imgh < 1)
		return;
	if (fit_w == app.winw && fit_h == app.winh && fit_page == app.pageno && fit_rotate == app.rotate)
		return;
	fit_w = app.winw;
	fit_h = app.winh;
	fit_page = app.pageno;
	fit_rotate = app.rotate;
	if (fit == FIT_WIDTH ? app.imgw == app.winw : (app.imgw == app.winw && app.imgh <= app.winh) || (app.imgh == app.winh && app.imgw <= app.winw))
		return;
	if (fit == FIT_WIDTH)
		pdfapp_autozoom_horizontal(&app);
	else
		pdfapp_autozoom(&app);
}

/* Fit width or Fit page chosen: the window keeps its size from now on, and the page follows it. */
static void set_fit(int how)
{
	fit = how;
	fit_w = fit_h = -1;
	app.shrinkwrap = 0;
}

/* The bar is wanted while the whole document cannot be seen. (A single page drawn as wide as the window that
   fits only without the bar keeps it: else the page, wider without it, would no longer fit, and so on.) */
static int needs_bar(void)
{
	if (!have_doc || !app.image || app.pagecount < 1)
		return 0;
	if (app.pagecount > 1 || app.imgh > app.winh)
		return 1;
	return bar && fit == FIT_WIDTH && !app.shrinkwrap && (long long)app.imgh * (app.winw + bar) > (long long)app.winh * app.winw;
}

/* The bar shown or taken away: the page area is the window less it, and a window still the page's own
   size grows or shrinks by it. */
static void update_bar(void)
{
	int want = needs_bar() ? px(14) : 0, full = app.winw + bar, h = app.winh;
	if (want == bar)
		return;
	dirty = 1;
	if (!have_doc)
	{
		app.winw = full;
		bar = 0;
		return;
	}
	if (app.shrinkwrap)
	{
		SDL_SetWindowSize(window, pt(app.winw + want), pt(app.winh));
		SDL_GetWindowSizeInPixels(window, &full, &h);
		asked_w = full;
		asked_h = h;
	}
	bar = want;
	pdfapp_onresize(&app, full - bar, h);
	fit_page_to_window();
}

/* Scrolled within the page shown to a place in the document (as far as the page goes). */
static void pan_to(double pos)
{
	if (app.imgh <= app.winh)
		return;
	int y = fz_clampi(-(int)((pos - (app.pageno - 1)) * app.imgh + 0.5), app.winh - app.imgh, 0);
	if (y != app.pany)
	{
		app.pany = y;
		dirty = 1;
	}
}

/* The page a drag stands at turned to (drawn), and scrolled to its place on it. */
static void turn_to_drag(void)
{
	turn_pending = 0;
	int page = fz_clampi((int)drag_pos + 1, 1, app.pagecount);
	if (page != app.pageno)
	{
		app.pageno = page;
		app.pany = 0;
		pdfapp_reloadpage(&app);
	}
	pan_to(drag_pos);
}

/* The thumb dragged to y (the pointer's): within the page shown it scrolls now; to another page, only the
   bar and the page number follow until the pointer rests. */
static void bar_drag(int y)
{
	Uint32 now = SDL_GetTicks();
	double range = app.pagecount - drag_vis;
	drag_top = fz_clampi(y - drag_grab, 0, fz_maxi(0, app.winh - drag_len));
	drag_pos = range > 0 && app.winh > drag_len ? range * drag_top / (app.winh - drag_len) : 0;
	if (fz_clampi((int)drag_pos + 1, 1, app.pagecount) == app.pageno)
	{
		turn_pending = 0;
		pan_to(drag_pos);
	}
	else
	{
		if (!turn_pending)
			turn_since = now;
		turn_pending = 1;
		turn_at = now + 60;
		if (SDL_TICKS_PASSED(turn_at, turn_since + 200))
			turn_at = turn_since + 200;
	}
	bar_redraw = 1;
}

/* A press on the bar: on the thumb it takes hold of it where it is; in the trough the thumb's middle goes to the pointer. */
static void bar_press(int y)
{
	advance_scheduled = 0;
	if (just_copied)
	{
		just_copied = 0;
		dirty = 1;
	}
	drag_vis = view_vis();
	drag_len = thumb_len(drag_vis);
	int top = thumb_top(view_pos(), drag_vis, drag_len);
	drag_grab = y >= top && y < top + drag_len ? y - top : drag_len / 2;
	drag_from = app.pageno;
	dragging = 1;
	bar_drag(y);
}

/* Let go: the page it stands at is shown, and the page it began on is kept in pdfapp's history (t goes back to it). */
static void bar_release(void)
{
	if (!dragging)
		return;
	turn_to_drag();
	dragging = 0;
	if (app.pageno != drag_from)
	{
		if (app.histlen + 1 == (int)nelem(app.hist))
		{
			memmove(app.hist, app.hist + 1, sizeof(int) * (nelem(app.hist) - 1));
			app.histlen--;
		}
		app.hist[app.histlen++] = drag_from;
		showing_page = 1;
		message[0] = 0;
		message_until = SDL_GetTicks() + 1500;
	}
	dirty = 1;
}

static int modifiers(void)
{
	SDL_Keymod m = SDL_GetModState();
	return (m & KMOD_SHIFT ? 1 : 0) | (m & KMOD_CTRL ? 4 : 0) | (m & KMOD_ALT ? 8 : 0);
}

static void on_key(int c, int mods)
{
	if (!have_doc)
	{
		/* Nothing to page through: q still quits. */
		if (c == 'q')
			closing = 1;
		return;
	}
	advance_scheduled = 0;
	if (just_copied)
	{
		just_copied = 0;
		dirty = 1;
	}
	/* P shows the page number for two seconds. */
	if (!app.issearching && c == 'P')
	{
		showing_page = 1;
		message[0] = 0;
		message_until = SDL_GetTicks() + 2000;
		dirty = 1;
		return;
	}
	/* A size chosen stays; W and Z fit the page to the window from now on (pdfapp fits it this once). */
	if (!app.issearching && (c == '+' || c == '-' || c == 'z' || c == 'H'))
		fit = FIT_NONE;
	if (!app.issearching && (c == 'W' || c == 'Z'))
		set_fit(c == 'W' ? FIT_WIDTH : FIT_PAGE);
	pdfapp_onkey(&app, c, mods);
	if (app.issearching)
	{
		showing_page = 0;
		message_until = 0;
	}
}

static void on_mouse(int x, int y, int button, int mods, int state)
{
	if (!have_doc)
		return;
	if (state != 0)
		advance_scheduled = 0;
	if (state != 0 && just_copied)
	{
		just_copied = 0;
		dirty = 1;
	}
	pdfapp_onmouse(&app, x, y, button, mods, state);
}

/* Print: the document handed to lpr, which has the page print it with the browser's own print. A PDF
   goes as it is; anything else (XPS, EPUB, CBZ...) is made a PDF in /tmp by mutool convert first, which
   lpr removes. Neither is waited for: lpr says what went wrong on standard error. */
static void print_document(void)
{
	const char *path = app.docpath;
	const char *base = strrchr(path, '/');
	size_t n = strlen(path);
	base = base ? base + 1 : path;
	pid_t pid;
	int r;
	if (n >= 4 && !strcasecmp(path + n - 4, ".pdf"))
	{
		char *argv[] = { "lpr", "-J", (char *)base, (char *)path, NULL };
		r = posix_spawnp(&pid, "lpr", NULL, NULL, argv, environ);
	}
	else
	{
		char *argv[] = { "/bin/sh", "-c", "t=$(mktemp /tmp/PDF-print.XXXXXX) && mutool convert -F pdf -o \"$t\" \"$1\" && exec lpr -r -J \"$2\" \"$t\"; rm -f \"$t\"; exit 1",
			"sh", (char *)path, (char *)base, NULL };
		r = posix_spawn(&pid, argv[0], NULL, NULL, argv, environ);
	}
	say(3000, r == 0 ? "Sent to the browser's printer" : "Cannot print: lpr could not be started");
}

/* The window's menu: Open, with a field for a path (the desktop has no file chooser: a file is
   dropped on the window, or its path typed here), Print, and Quit. */
enum { MENU_OPEN, MENU_OPEN_PATH, MENU_ZOOM, MENU_ZOOM_IN, MENU_ZOOM_OUT, MENU_ACTUAL, MENU_FIT_WIDTH, MENU_FIT_PAGE, MENU_PRINT, MENU_QUIT };

static void show_menu(void)
{
	static char dir[PATH_MAX];
	while (waitpid(-1, NULL, WNOHANG) > 0) {} /* (lpr, or a link's browse, done since) */
	const char *slash = have_doc && app.docpath ? strrchr(app.docpath, '/') : NULL;
	if (slash && slash != app.docpath)
		fz_strlcpy(dir, app.docpath, fz_mini(sizeof dir, (int)(slash - app.docpath) + 2));
	else
		fz_strlcpy(dir, "/home/", sizeof dir);
	SDL_OSSYS_MenuEntry entries[] = {
		[MENU_OPEN] = { "Open", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_OPEN_PATH] = { "", MENU_OPEN, dir, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_ZOOM] = { "Zoom", -1, NULL, have_doc ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_ZOOM_IN] = { "Zoom in", MENU_ZOOM, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_ZOOM_OUT] = { "Zoom out", MENU_ZOOM, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_ACTUAL] = { "Actual size", MENU_ZOOM, NULL, SDL_FALSE, SDL_FALSE, SDL_TRUE },
		[MENU_FIT_WIDTH] = { "Fit width", MENU_ZOOM, NULL, SDL_FALSE, fit == FIT_WIDTH ? SDL_TRUE : SDL_FALSE, SDL_FALSE },
		[MENU_FIT_PAGE] = { "Fit page", MENU_ZOOM, NULL, SDL_FALSE, fit == FIT_PAGE ? SDL_TRUE : SDL_FALSE, SDL_FALSE },
		[MENU_PRINT] = { "Print", -1, NULL, have_doc ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_QUIT] = { "Quit", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
	};
	if (SDL_OSSYS_ShowMenu("PDF", entries, SDL_arraysize(entries)) != 0)
		say(3000, SDL_GetError());
}

static void want(char *path)
{
	if (wanted)
		SDL_free(path); /* (several dropped together: the first is opened) */
	else
		wanted = path;
}

/* A notch of the wheel. pdfapp scrolls 20 of the window's pixels a notch, or turns the page at its end:
   with more pixels to the desktop's it scrolls as many times more, so a notch goes as far on the
   screen, but never past the end of the page in one notch, nor turns two. (With Ctrl it zooms: once.) */
static void wheel(int button)
{
	int steps = (modifiers() & 4) ? 1 : (int)(density + 0.5f);
	if (modifiers() & 4)
		fit = FIT_NONE;
	for (int i = 0; i < steps; i++)
	{
		int page = app.pageno, x = app.panx, y = app.pany;
		on_mouse(mouse_x, mouse_y, button, modifiers(), 1);
		if (app.pageno != page || abs(app.panx - x) + abs(app.pany - y) < 20)
			break;
	}
}

static void on_event(const SDL_Event *e)
{
	int c = 0;
	if (e->type == SDL_OSSYS_MenuEventType())
	{
		char *text = e->user.data1;
		if (e->user.code == MENU_OPEN_PATH && text && text[0])
			want(text);
		else
			SDL_free(text);
		if (e->user.code == MENU_QUIT)
			closing = 1;
		if (e->user.code == MENU_PRINT && have_doc)
			print_document();
		if (have_doc)
			switch (e->user.code)
			{
			case MENU_ZOOM_IN: on_key('+', 0); break;
			case MENU_ZOOM_OUT: on_key('-', 0); break;
			case MENU_ACTUAL: on_key('z', 0); break;
			case MENU_FIT_WIDTH: on_key('W', 0); break;
			case MENU_FIT_PAGE: on_key('Z', 0); break;
			}
		return;
	}
	switch (e->type)
	{
	case SDL_DROPFILE:
		want(e->drop.file);
		break;
	case SDL_QUIT:
		closing = 1;
		break;
	case SDL_WINDOWEVENT:
		if (e->window.event == SDL_WINDOWEVENT_CLOSE)
			closing = 1;
		else if (e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e->window.event == SDL_WINDOWEVENT_RESIZED)
		{
			/* (The event gives points: pdfapp wants the window's pixels.) */
			SDL_GetWindowSizeInPixels(window, &resize_w, &resize_h);
			/* Resized by the user: no longer shrink-wrapped to the page. */
			if (app.image && (resize_w != asked_w || resize_h != asked_h))
				app.shrinkwrap = 0;
		}
		else if (e->window.event == SDL_WINDOWEVENT_EXPOSED)
			dirty = 1;
		break;
	case SDL_KEYDOWN:
	{
		SDL_Keycode k = e->key.keysym.sym;
		int mods = modifiers();
		if ((mods & 4) && k == SDLK_c)
		{
			windocopy(&app);
			break;
		}
		switch (k)
		{
		case SDLK_ESCAPE: c = '\033'; break;
		case SDLK_RETURN: case SDLK_KP_ENTER: c = '\r'; break;
		case SDLK_BACKSPACE: c = '\b'; break;
		}
		if (!app.issearching)
			switch (k)
			{
			case SDLK_UP: c = 'k'; break;
			case SDLK_DOWN: c = 'j'; break;
			case SDLK_LEFT: c = 'h'; break;
			case SDLK_RIGHT: c = 'l'; break;
			case SDLK_PAGEUP: case SDLK_AC_BACK: c = ','; break;
			case SDLK_PAGEDOWN: case SDLK_AC_FORWARD: c = '.'; break;
			case SDLK_HOME: c = 'g'; break;  /* 'g' with no number: the first page */
			case SDLK_END: c = 'G'; break;
			case SDLK_F1: winhelp(&app); break;
			}
		/* With Ctrl, + and - and the letters do not come as text: zoom keys are taken from here. */
		if (!c && (mods & 4) && (k == SDLK_PLUS || k == SDLK_EQUALS || k == SDLK_KP_PLUS))
			c = '+';
		if (!c && (mods & 4) && (k == SDLK_MINUS || k == SDLK_KP_MINUS))
			c = '-';
		if (c)
		{
			on_key(c, mods);
			on_mouse(mouse_x, mouse_y, 0, 0, 0);
		}
		break;
	}
	case SDL_TEXTINPUT:
	{
		/* Typed characters, one byte at a time (pdfapp's search text is UTF-8; its commands are ASCII). */
		int mods = modifiers() & ~1;
		for (const unsigned char *s = (const unsigned char *)e->text.text; *s; s++)
			if (app.issearching || *s < 128)
				on_key(*s, mods);
		on_mouse(mouse_x, mouse_y, 0, 0, 0);
		break;
	}
	case SDL_MOUSEMOTION:
		mouse_x = px(e->motion.x);
		mouse_y = px(e->motion.y);
		if (dragging)
			bar_drag(mouse_y);
		else
			on_mouse(mouse_x, mouse_y, 0, modifiers(), 0);
		break;
	case SDL_MOUSEBUTTONDOWN:
	case SDL_MOUSEBUTTONUP:
		mouse_x = px(e->button.x);
		mouse_y = px(e->button.y);
		if (e->button.button <= 3)
		{
			/* A press on the bar, and its release, are the bar's: pdfapp (selection, links) never sees them. */
			int b = 1 << e->button.button;
			if (e->type == SDL_MOUSEBUTTONDOWN && bar && have_doc && mouse_x >= app.winw)
			{
				bar_buttons |= b;
				if (e->button.button == 1)
					bar_press(mouse_y);
			}
			else if (e->type == SDL_MOUSEBUTTONUP && (bar_buttons & b))
			{
				bar_buttons &= ~b;
				if (e->button.button == 1)
					bar_release();
			}
			else
				on_mouse(mouse_x, mouse_y, e->button.button, modifiers(), e->type == SDL_MOUSEBUTTONDOWN ? 1 : -1);
		}
		/* The menu: the middle button, or the right one let go where it went down (dragged, it selects text to copy). */
		if (e->button.button == 2 && e->type == SDL_MOUSEBUTTONDOWN)
			show_menu();
		else if (e->button.button == 3 && e->type == SDL_MOUSEBUTTONDOWN)
		{
			menu_x = mouse_x;
			menu_y = mouse_y;
		}
		else if (e->button.button == 3 && menu_x >= 0)
		{
			if (abs(mouse_x - menu_x) < px(4) && abs(mouse_y - menu_y) < px(4))
				show_menu();
			menu_x = -1;
		}
		break;
	case SDL_MOUSEWHEEL:
	{
		int dy = e->wheel.y, dx = e->wheel.x;
		if (e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
		{
			dy = -dy;
			dx = -dx;
		}
		for (int i = 0; i < abs(dy) && i < 10; i++)
			wheel(dy > 0 ? 4 : 5);
		for (int i = 0; i < abs(dx) && i < 10; i++)
			wheel(dx > 0 ? 7 : 6);
		break;
	}
	}
}

/* MuPDF's warnings go to the line along the top, not to the program's output (which would bring up a console). */
static void on_warning(void *user, const char *text) { say(4000, text); }

/* Its errors to standard error as MuPDF's own default does, but not while a file is opened from the
   window: the line along the top says what failed. */
static void on_error(void *user, const char *text)
{
	if (!opening)
		fprintf(stderr, "error: %s\n", text);
}

/* A file dropped on the window, or typed into Open: in place of what was shown. */
static void open_file(const char *path)
{
	fz_context *ctx = app.ctx;
	char name[PATH_MAX];
	fz_strlcpy(name, path, sizeof name);
	if (have_doc)
		pdfapp_close(&app);
	have_doc = 0;
	app.pageno = 1;
	app.resolution = app.default_resolution;
	app.issearching = app.iscopying = app.ispanning = 0;
	app.search[0] = 0;
	app.hit_count = 0;
	just_copied = showing_page = advance_scheduled = dragging = turn_pending = 0;
	message_until = 0;
	opening = 1;
	fz_try(ctx)
	{
		pdfapp_open(&app, name, 0);
		have_doc = 1;
	}
	fz_always(ctx)
		opening = 0;
	fz_catch(ctx)
	{
		char text[PATH_MAX + 64];
		fz_ignore_error(ctx);
		pdfapp_close(&app);
		SDL_SetWindowTitle(window, "PDF");
		fz_snprintf(text, sizeof text, "Cannot open %s", fz_basename(name));
		say(6000, text);
	}
	dirty = 1;
}

static void usage(void)
{
	fprintf(stderr,
		"usage: mutool view [options] [file [page]]\n"
		"\t(with no file: an empty window, to drop a file on)\n"
		"\t-p -\tpassword\n"
		"\t-r -\tresolution (dots to an inch of the desktop; 96 when not given)\n"
		"\t-A -\tanti-aliasing quality in bits (0 off, 8 best)\n"
		"\t-C -\tRRGGBB: tint colour, in hexadecimal\n"
		"\t-I\tinvert colours\n"
		"\t-W -\tpage width for EPUB layout\n"
		"\t-H -\tpage height for EPUB layout\n"
		"\t-S -\tfont size for EPUB layout\n"
		"\t-U -\tuser style sheet for EPUB layout\n"
		"\t-X\tdisable document styles for EPUB layout\n"
		"\t-c -\tICC output profile\n"
		"\t-f\tstart full screen\n"
		"Keys: F1 lists them (on standard error).\n");
	exit(1);
}

int muview_main(int argc, char **argv)
{
	int c, resolution = 96, pageno = 1;
	char *profile = NULL, *filename = NULL;
	fz_context *ctx = fz_new_context(NULL, NULL, FZ_STORE_DEFAULT);
	if (!ctx)
	{
		fprintf(stderr, "mupdf: cannot make a context\n");
		return 1;
	}
	pdfapp_init(ctx, &app);
	while ((c = fz_getopt(argc, argv, "Ip:r:A:C:W:H:S:U:Xc:f")) != -1)
		switch (c)
		{
		case 'C': app.tint = 1; app.tint_white = (int)strtol(fz_optarg, NULL, 16); break;
		case 'p': password = fz_optarg; break;
		case 'r': resolution = atoi(fz_optarg); break;
		case 'I': app.invert = 1; break;
		case 'A': fz_set_aa_level(ctx, atoi(fz_optarg)); break;
		case 'c': profile = fz_optarg; break;
		case 'W': app.layout_w = fz_atof(fz_optarg); break;
		case 'H': app.layout_h = fz_atof(fz_optarg); break;
		case 'S': app.layout_em = fz_atof(fz_optarg); break;
		case 'U': app.user_css = fz_optarg; break;
		case 'X': app.publisher_css = 0; break;
		case 'f': app.fullscreen = 1; break;
		default: usage();
		}
	if (argc - fz_optind >= 1)
		filename = argv[fz_optind++];
	if (filename && argc - fz_optind == 1)
		pageno = atoi(argv[fz_optind++]);
	if (resolution < MINRES)
		resolution = MINRES;
	if (resolution > MAXRES)
		resolution = MAXRES;

	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_VIDEO) != 0)
	{
		fprintf(stderr, "mupdf: %s\n", SDL_GetError());
		return 1;
	}
	/* With no file, an empty window of its own size, to drop one on. */
	app.winw = filename ? 640 : 600;
	app.winh = filename ? 480 : 400;
	window = SDL_CreateWindow(filename ? "MuPDF" : "PDF", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, app.winw, app.winh, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
	if (!window)
	{
		fprintf(stderr, "mupdf: %s\n", SDL_GetError());
		return 1;
	}
	/* Its pixels to a point (1 but on a dense screen): pdfapp has the window, the screen and the resolution in pixels. */
	{
		int w, h;
		SDL_GetWindowSizeInPixels(window, &w, &h);
		if (w > app.winw)
		{
			density = (float)w / app.winw;
			app.winw = w;
			app.winh = h;
			resolution = fz_mini(MAXRES, (int)(resolution * density + 0.5f));
		}
	}
	SDL_DisplayMode desktop;
	if (SDL_GetDesktopDisplayMode(0, &desktop) == 0 && desktop.w > 0 && desktop.h > 0)
	{
		app.scrw = px(desktop.w);
		app.scrh = px(desktop.h);
	}
	SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
	cursors[ARROW] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
	cursors[HAND] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
	cursors[WAIT] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
	cursors[CARET] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_IBEAM);
	fz_set_warning_callback(ctx, on_warning, NULL);
	fz_set_error_callback(ctx, on_error, NULL);

	fz_try(ctx)
	{
		app.transitions_enabled = 1;
		app.default_resolution = resolution;
		app.resolution = resolution;
		app.pageno = pageno;
		if (profile)
			pdfapp_load_profile(&app, profile);
		if (filename)
		{
			pdfapp_open(&app, filename, 0);
			have_doc = 1;
		}
		else
			dirty = 1;
		if (app.fullscreen)
			winfullscreen(&app, 1);

		while (!closing)
		{
			SDL_Event e;
			Uint32 now = SDL_GetTicks();
			int timeout = -1, got;
			if (dirty || dirty_search || resize_w >= 0)
				timeout = 0;
			else
			{
				if (message_until)
					timeout = SDL_TICKS_PASSED(now, message_until) ? 0 : (int)(message_until - now);
				if (advance_scheduled)
				{
					int t = SDL_TICKS_PASSED(now, advance_at) ? 0 : (int)(advance_at - now);
					if (timeout < 0 || t < timeout)
						timeout = t;
				}
				if (turn_pending || bar_redraw)
				{
					int t = bar_redraw || SDL_TICKS_PASSED(now, turn_at) ? 0 : (int)(turn_at - now);
					if (timeout < 0 || t < timeout)
						timeout = t;
				}
			}
			got = timeout < 0 ? SDL_WaitEvent(&e) : SDL_WaitEventTimeout(&e, timeout);
			if (got)
				do
					on_event(&e);
				while (!closing && SDL_PollEvent(&e));
			if (closing)
				break;
			if (wanted)
			{
				char *path = wanted;
				wanted = NULL;
				open_file(path);
				SDL_free(path);
			}

			now = SDL_GetTicks();
			if (message_until && SDL_TICKS_PASSED(now, message_until))
			{
				message_until = 0;
				showing_page = 0;
				dirty = 1;
			}
			if (advance_scheduled && SDL_TICKS_PASSED(now, advance_at))
			{
				advance_scheduled = 0;
				on_key(' ', 0);
			}
			if (turn_pending && have_doc && SDL_TICKS_PASSED(now, turn_at))
				turn_to_drag();
			if (resize_w >= 0)
			{
				if (have_doc)
					pdfapp_onresize(&app, resize_w - bar, resize_h);
				else if (resize_w - bar != app.winw || resize_h != app.winh)
				{
					app.winw = resize_w - bar;
					app.winh = resize_h;
					dirty = 1;
				}
				resize_w = resize_h = -1;
			}
			fit_page_to_window();
			update_bar();
			if (dirty)
			{
				show(1);
				dirty = dirty_search = bar_redraw = 0;
				if (have_doc)
					pdfapp_postblit(&app);
			}
			else if (dirty_search)
			{
				dirty_search = bar_redraw = 0;
				show(0);
			}
			else if (bar_redraw)
			{
				bar_redraw = 0;
				show_bar();
			}
		}
		pdfapp_close(&app);
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		SDL_Quit();
		fz_drop_context(ctx);
		return 1;
	}
	if (ui_font)
		fz_drop_font(ctx, ui_font);
	SDL_DestroyWindow(window);
	SDL_Quit();
	fz_drop_context(ctx);
	return 0;
}
