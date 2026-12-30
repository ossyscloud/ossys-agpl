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
 *
 * Annotations (a PDF only; MuPDF's own pdf_annot functions do the work). What a drag with select does is
 * settled where it goes down. On text (on a line, or as good as) it selects as it goes, as the text is
 * read, and when it is let go makes a Highlight annotation of it, a quad for each line, and opens a box
 * beside it for a comment. On a note (a Text annotation, a sticky note) it moves the note. Anywhere else
 * it is pdfapp's, which moves the page: pdfapp is told of no press on text or a note, so a link under one
 * is followed when the button is let go where it went down. With Shift held it only selects, and the text
 * goes to the clipboard; so does a rectangle dragged with the menu button (pdfapp's). A second click on the
 * page adds a note there, and a click on a note, or on a highlight with a comment (which has a small mark
 * at its end), opens its text in the box. A finger moved at once scrolls the page, and one held still
 * first is a drag with select (the desktop's gestures), so it highlights.
 *
 * The box is drawn here, in the window (textbox.c is its text): the desktop's own forms have no field of
 * several lines, cannot be put beside a place on the page, and their events do not reach a program of
 * SDL's. A press elsewhere, another page, a save or closing the window keeps what was typed; Escape does
 * not. A new note is made only when its box closes with something in it.
 *
 * Every change is one step of MuPDF's journal, so Undo and Redo (Ctrl-Z, Ctrl-Y) take it back and put
 * it back; the journal is begun at the first change, and ends with a save, as the document is then
 * opened again. A new annotation has no author and no date. An annotation's text and author come from outside:
 * they are only ever drawn as text. A PDF's own JavaScript is never run (muview_no_js).
 *
 * Save (Ctrl-S) writes them into the file itself: where MuPDF can, as an incremental save, appended
 * to the file as it was (nothing of the original is rewritten, so a signature in it still covers
 * what it covered); else (a file MuPDF had to repair) the whole file written anew beside it and
 * renamed over it. Save as copies the file as it was to a new one beside the name given, appends
 * to that, and renames it. The document is then opened again from what was written. The title has
 * a star after the name while there is something not saved; closing the window, Quit or opening
 * another file then asks first, with a menu (Save, Discard, Cancel: an SDL program has no boxes on
 * the desktop). For a file that cannot be written the first annotation says so, and Save there, and
 * Ctrl-S, are Save as with a field for the name. A PDF whose permissions forbid annotation is not
 * annotated: a drag across its text only selects it, and says why, once.
 */
#include "pdfapp.h"
#include "textbox.h"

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

static int closing, dirty, dirty_search;
static int asked_w = -1, asked_h = -1;   /* the size pdfapp last asked for */
static int resize_w = -1, resize_h = -1; /* a size the window was given, not yet told to pdfapp */
static int mouse_x, mouse_y;

static char message[1024];
static Uint32 message_until;      /* when the message (or the page number) is taken away; 0 none */
static int showing_page;
static Uint32 advance_at;
static int advance_scheduled;
static char *password, *spent;    /* -p's, until it has been tried; and then, until it is wiped */
static int have_doc;              /* a document is open (else the window is empty, waiting for one) */
static int opening;               /* opening one from a drop or the menu: an error is not the end of the program */
static char *wanted;              /* a file to open, dropped or typed (SDL_malloc'd) */
static int menu_x = -1, menu_y;   /* where the menu button went down (the right one: up there without a drag shows the menu) */
/* How the page is sized: as chosen (zoom), or to the window. What it was last fitted for is kept, so it is
   fitted once for each size of window, page and rotation. */
static enum { FIT_NONE, FIT_WIDTH, FIT_PAGE } fit = FIT_WIDTH;
static int fit_w, fit_h, fit_page, fit_rotate;
static float density = 1;         /* the window's pixels to each of the desktop's (SDL's points) */

/* Annotations. The document can take them (else annot_why says why not), though its file may not be writable (then they
   are saved as another); some were made, changed or removed since it was opened or saved. */
static int annot_ok, unwritable, changed;
static const char *annot_why = "";
static int told;                  /* why it is not annotated, or not saved, was said */
/* The text last selected, on which page: a quad for each line of it (in the page's own units, so it stays where it is through
   a zoom), the places it was selected between, and the text. */
static int have_sel, sel_page, sel_n;
static fz_quad sel_quads[1024];
static fz_point sel_a, sel_b;
static char *sel_text;
/* The colours to highlight in, and to make notes of: the one last chosen on the menu, for as long as the program runs. */
static const struct { const char *name; float rgb[3]; } colours[] = {
	{ "Yellow", { 1, 1, 0 } }, { "Green", { 0.6f, 1, 0.5f } }, { "Blue", { 0.55f, 0.85f, 1 } }, { "Pink", { 1, 0.65f, 0.85f } }, { "Orange", { 1, 0.75f, 0.3f } },
};
static int colour;
/* The highlights of the page that have a comment (the top right of each), where a mark is drawn. */
static fz_point marks[256];
static int marks_n, marks_stale;
/* Select held down: what the drag is for, settled where it went down (pdfapp's, to move the page, or its presentation; text;
   a note; the box), whether it moved, and what a click needs to know when it is let go. */
static enum { GRAB_NONE, GRAB_PAGE, GRAB_TEXT, GRAB_NOTE, GRAB_BOX, GRAB_DEAD } grab;
static int moved, press_x, press_y, press_page, press_clicks, press_shift, press_closed, press_link;
static int clicked;               /* the last click did nothing, so the next may be the second of two */
static fz_point press_at;
static int shift_held;            /* Shift, as its own key events say, in their order among the mouse's */
static Uint32 scroll_at;          /* selecting past the window's edge scrolls the page then */
/* The menu last shown, and for the window's own: the page it was shown on, whether its place is on the page, that place,
   and the annotation there (its number among the page's, or -1). */
static enum { MENU_WINDOW, MENU_ASK, MENU_SIGNATURE, MENU_BOX } menu_shown;
static int menu_page, menu_on_page, menu_annot;
static fz_point menu_point;
/* The window is to close (asked first if something is not saved); what the question was about, and the file
   to open once it is answered. */
static int close_wanted;
static enum { THEN_NOTHING, THEN_CLOSE, THEN_OPEN } then;
static char *held;
/* The password asked for of a document that needs one: a line typed over the empty window (pw_key), shown as dots. It is
   kept nowhere else, and wiped as soon as it has been tried; what a document opened again after a save is read with is the
   key MuPDF made of it (keep_key). */
static struct
{
	int on;                     /* asked for now */
	int ready, tried, wrong;    /* typed, to be handed to pdfapp; the one tried was not it */
	int first;                  /* the program was started for this document: with no password it ends */
	int n;
	char typed[256], path[PATH_MAX];
} pw;
static pdf_crypt *kept_key;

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

/* What pdfapp calls where MuPDF's own viewer turns a PDF's JavaScript on (the recipe compiles pdfapp.c with
   -Dpdf_enable_js=muview_no_js): nothing, so no script of a document's is ever run here. */
void muview_no_js(fz_context *ctx, pdf_document *doc) {}

/* The page's own units to the pixmap's pixels, as pdfapp has it. */
static fz_matrix view_ctm(void) { return fz_transform_page(app.page_bbox, app.resolution, app.rotate); }

void winerror(pdfapp_t *a, char *s)
{
	/* (pdfapp calls this from its handlers; a file opened from the window is given up, not the program.) */
	if (opening || pw.on)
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

static void wipe(void *p, size_t n)
{
	for (volatile char *c = p; n; n--)
		*c++ = 0;
}

/* What MuPDF's own functions left of the password on the stack below here. */
static __attribute__((noinline)) void wipe_stack(void)
{
	char below[48 << 10];
	wipe(below, sizeof below);
}

/* A password for pdfapp, which is opening a document: the one typed or -p's, once; else NULL, which has pdfapp give the
   document up, and it is asked for in the window (the program's own loop, so nothing waits in here). */
char *winpassword(pdfapp_t *a, char *filename)
{
	char *given = pw.ready ? pw.typed : password;
	if (given)
	{
		if (!pw.ready)
			spent = password, password = NULL;
		pw.ready = 0;
		pw.tried = 1;
		return given;
	}
	pw.on = 1;
	pw.wrong = pw.tried;
	if (filename != pw.path)
		fz_strlcpy(pw.path, filename, sizeof pw.path);
	return NULL;
}

/* What pdfapp asks of a document it opened (the recipe compiles pdfapp.c with -Dfz_needs_password=muview_needs_password):
   whether it needs a password. Not one opened again that has the encryption it had: it is read with the key kept. */
int muview_needs_password(fz_context *ctx, fz_document *doc)
{
	pdf_document *pdf = pdf_specifics(ctx, doc);
	pdf_crypt *key = kept_key;
	kept_key = NULL;
	if (key && pdf && pdf->crypt && !memcmp(pdf_crypt_owner_password(ctx, key), pdf_crypt_owner_password(ctx, pdf->crypt), 32)
		&& !memcmp(pdf_crypt_user_password(ctx, key), pdf_crypt_user_password(ctx, pdf->crypt), 32))
	{
		pdf_drop_crypt(ctx, pdf->crypt);
		pdf->crypt = key;
		return 0;
	}
	pdf_drop_crypt(ctx, key);
	return fz_needs_password(ctx, doc);
}

char *wintextinput(pdfapp_t *a, char *inittext, int retry) { return NULL; }
int winchoiceinput(pdfapp_t *a, int nopts, const char *opts[], int *nvals, const char *vals[]) { return 0; }
int winsavequery(pdfapp_t *a) { return DISCARD; }
int wingetsavepath(pdfapp_t *a, char *buf, int len) { return 0; }
int winquery(pdfapp_t *a, const char *query) { return QUERY_NO; }
int wingetcertpath(pdfapp_t *a, char *buf, int len) { return 0; }
void winclose(pdfapp_t *a) { close_wanted = 1; }
void winrepaint(pdfapp_t *a) { dirty = 1; }
void winrepaintsearch(pdfapp_t *a) { dirty_search = 1; }
void winreloadpage(pdfapp_t *a) { pdfapp_reloadpage(a); }

void winreplacefile(pdfapp_t *a, char *source, char *target)
{
	if (rename(source, target) != 0)
		pdfapp_warn(a, "cannot replace %s: %s", target, strerror(errno));
}

/* 0, or -1 with errno. */
static int copy_file(const char *source, const char *target)
{
	FILE *in = fopen(source, "rb"), *out = in ? fopen(target, "wb") : NULL;
	char buf[65536];
	size_t n;
	int bad = !in || !out, err = errno;
	while (!bad && (n = fread(buf, 1, sizeof buf, in)) > 0)
		if (fwrite(buf, 1, n, out) != n)
			bad = 1, err = errno;
	if (!bad && ferror(in))
		bad = 1, err = errno;
	if (out && fclose(out) != 0 && !bad)
		bad = 1, err = errno;
	if (in)
		fclose(in);
	errno = err;
	return bad ? -1 : 0;
}

void wincopyfile(pdfapp_t *a, char *source, char *target)
{
	if (copy_file(source, target) != 0)
		pdfapp_warn(a, "cannot copy to %s: %s", target, strerror(errno));
}

static int pointer_over(void);

void wincursor(pdfapp_t *a, int curs)
{
	if (curs == ARROW)
		curs = pointer_over();
	if (curs >= 0 && curs < 4 && cursors[curs])
		SDL_SetCursor(cursors[curs]);
}

static char title_given[512];       /* as pdfapp last gave it */

static void wintitle_again(void)
{
	pdfapp_t *a = &app;
	char *title = title_given;
	/* A star after the name while annotations are not saved. */
	char shown[512], starred[512];
	size_t name = changed && a->doctitle ? strlen(a->doctitle) : 0;
	if (name && !strncmp(title, a->doctitle, name))
	{
		snprintf(starred, sizeof starred, "%.*s *%s", (int)name, title, title + name);
		title = starred;
	}
	/* pdfapp's "(N dpi)" is per pixel of the window: shown per pixel of the desktop. */
	char *at = strrchr(title, '(');
	float dpi;
	if (density != 1 && at && sscanf(at, "(%g dpi)", &dpi) == 1)
	{
		snprintf(shown, sizeof shown, "%.*s(%g dpi)", (int)(at - title), title, dpi / density);
		title = shown;
	}
	SDL_SetWindowTitle(window, title);
}

void wintitle(pdfapp_t *a, char *title)
{
	/* (Called whenever the page is drawn: its annotations may be others.) */
	marks_stale = 1;
	fz_strlcpy(title_given, title, sizeof title_given);
	wintitle_again();
}

void winhelp(pdfapp_t *a)
{
	fprintf(stderr, "%s\n%s"
		"Select, dragged over text\t-- highlight it, and type a comment if you like\n"
		"Select, dragged elsewhere\t-- move the page; a note, the note\n"
		"Select, clicked twice\t-- add a note there\n"
		"Select on a note, or on a highlight with a comment\t-- its text (Escape: as it was)\n"
		"Shift and select, or the menu button, dragged\t-- select text (and copy it)\n"
		"Ctrl-H\t\t-- highlight the text selected\n"
		"Ctrl-Z, Ctrl-Y\t-- undo, redo\n"
		"Ctrl-S\t\t-- save the annotations into the PDF\n"
		"The menu button\t-- the menu\n",
		pdfapp_version(a), pdfapp_usage(a));
}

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

static fz_font *the_font(void)
{
	if (!ui_font)
		ui_font = fz_new_base14_font(app.ctx, "Helvetica");
	return ui_font;
}

/* One line of text in the middle of a band `h` high at the top of an RGB pixmap, from x (under 0: ending that far from the
   right) and not past `to`; how wide it is. */
static void clip_to(fz_context *ctx, fz_device *dev, float x, float y)
{
	fz_path *path = fz_new_path(ctx);
	fz_try(ctx)
	{
		fz_rectto(ctx, path, 0, 0, x, y);
		fz_clip_path(ctx, dev, path, 0, fz_identity, fz_infinite_rect);
	}
	fz_always(ctx)
		fz_drop_path(ctx, path);
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static int words(fz_context *ctx, fz_pixmap *pix, const char *s, int x, int h, int to, int rgb)
{
	float size = 13 * density, ink[3] = { (rgb >> 16) / 255.0f, (rgb >> 8 & 255) / 255.0f, (rgb & 255) / 255.0f }, wide = 0;
	fz_font *font = the_font();
	fz_text *text = fz_new_text(ctx);
	fz_device *dev = NULL;
	fz_var(dev);
	fz_try(ctx)
	{
		wide = fz_measure_string(ctx, font, fz_scale(size, size), s, 0, 0, FZ_BIDI_LTR, FZ_LANG_UNSET).e;
		if (x < 0)
			x += fz_pixmap_width(ctx, pix) - (int)wide;
		fz_show_string(ctx, text, font, fz_make_matrix(size, 0, 0, -size, x, h / 2 + size * 0.35f), s, 0, 0, FZ_BIDI_LTR, FZ_LANG_UNSET);
		dev = fz_new_draw_device(ctx, fz_identity, pix);
		clip_to(ctx, dev, to, h);
		fz_fill_text(ctx, dev, text, fz_identity, fz_device_rgb(ctx), ink, 1, fz_default_color_params);
		fz_pop_clip(ctx, dev);
		fz_close_device(ctx, dev);
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_text(ctx, text);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
	return (int)wide;
}

static void put_pixmap(SDL_Surface *to, fz_pixmap *pix, int x, int y)
{
	fz_context *ctx = app.ctx;
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(fz_pixmap_samples(ctx, pix), fz_pixmap_width(ctx, pix), fz_pixmap_height(ctx, pix), 24,
		(int)fz_pixmap_stride(ctx, pix), SDL_PIXELFORMAT_RGB24);
	if (s)
	{
		SDL_Rect at = { x, y, s->w, s->h };
		SDL_BlitSurface(s, NULL, to, &at);
		SDL_FreeSurface(s);
	}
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
		the_font();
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
		put_pixmap(to, pix, 0, y);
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

static void draw_annotating(SDL_Surface *to);

/* The password asked for: whose, a box with a dot for each character typed (the last of them, if they do not all fit), and
   what the keys do. */
static void draw_password(SDL_Surface *to)
{
	char text[PATH_MAX + 64];
	int w = fz_mini(px(280), to->w - px(16)), h = px(30), step = px(12), r = px(3), dots = 0, most = (w - px(24)) / step;
	SDL_Rect edge = { (to->w - w) / 2, to->h / 2 - h / 2, w, h }, in = { edge.x + px(1), edge.y + px(1), w - px(2), h - px(2) };
	for (int i = 0; i < pw.n; i++)
		dots += (pw.typed[i] & 0xc0) != 0x80;
	dots = fz_mini(dots, fz_maxi(most, 0));
	SDL_FillRect(to, NULL, SDL_MapRGB(to->format, 0xdd, 0xdd, 0xdd));
	fz_snprintf(text, sizeof text, "%s needs its password", fz_basename(pw.path));
	draw_text(to, text, edge.y - px(40), px(32), 15 * density, 1, 0xdd, 0x20);
	SDL_FillRect(to, &edge, SDL_MapRGB(to->format, 0x80, 0x78, 0x50));
	SDL_FillRect(to, &in, SDL_MapRGB(to->format, 0xff, 0xfc, 0xe8));
	for (int i = 0; i < dots; i++)
		for (int y = -r; y <= r; y++)
		{
			int half = (int)SDL_sqrtf(r * r - y * y + 0.5f);
			SDL_Rect row = { edge.x + px(12) + i * step + r - half, edge.y + h / 2 + y, 2 * half + 1, 1 };
			SDL_FillRect(to, &row, SDL_MapRGB(to->format, 0x20, 0x20, 0x20));
		}
	SDL_Rect caret = { edge.x + px(12) + dots * step, edge.y + px(6), px(1), h - px(12) };
	SDL_FillRect(to, &caret, SDL_MapRGB(to->format, 0xc0, 0, 0));
	draw_text(to, pw.wrong && !pw.n ? "That is not its password: type it again" : "Return opens it, Escape closes it", edge.y + h + px(8), px(28), 13 * density, 1, 0xdd, pw.wrong && !pw.n ? 0x00 : 0x60);
}

static void show(int whole)
{
	SDL_Surface *to = SDL_GetWindowSurface(window);
	if (!to)
		return;
	if (whole && pw.on)
		draw_password(to);
	else if (whole && !have_doc)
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

			/* The rectangle being dragged with the menu button and the search hits are shown inverted. */
			int invert = app.iscopying;
			fz_rect inverted = app.selr;
			if (invert)
				pdfapp_invert(&app, inverted);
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
			if (invert)
				pdfapp_invert(&app, inverted);
			draw_annotating(to);
		}
	}
	draw_status(to);
	draw_bar(to);
	SDL_UpdateWindowSurface(window);
}

static void select_rect(fz_rect r);

/* The text selected goes to the clipboard: a rectangle dragged with the menu button, as it is let go. */
void windocopy(pdfapp_t *a)
{
	static unsigned short ucs[1 << 16];
	fz_context *ctx = a->ctx;
	if (!have_doc || !a->page_text)
		return;
	/* (The menu button let go where it went down shows the menu: nothing is selected by that.) */
	if (menu_x >= 0 && abs(mouse_x - menu_x) < px(4) && abs(mouse_y - menu_y) < px(4))
		return;
	pdfapp_oncopy(a, ucs, (int)(sizeof ucs / sizeof ucs[0]));
	if (!ucs[0])
		return;
	fz_free(ctx, sel_text);
	char *p = sel_text = fz_malloc_no_throw(ctx, sizeof ucs / sizeof ucs[0] * 3 + 1);
	if (!p)
		return;
	for (unsigned short *c = ucs; *c; c++)
		p += fz_runetochar(p, *c);
	*p = 0;
	SDL_SetClipboardText(sel_text);
	select_rect(fz_transform_rect(a->selr, fz_invert_matrix(view_ctm())));
	dirty = 1;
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
	if (have_sel)
	{
		have_sel = 0;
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

static int mods_of(int m) { return (m & KMOD_SHIFT ? 1 : 0) | (m & KMOD_CTRL ? 4 : 0) | (m & KMOD_ALT ? 8 : 0); }
static int modifiers(void) { return mods_of(SDL_GetModState()); }

static void keep_key(void);
static int open_doc(const char *path, int again);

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
	if (have_sel)
	{
		have_sel = 0;
		dirty = 1;
	}
	/* r reads the file again: not over annotations that are not saved. */
	if (!app.issearching && c == 'r' && changed)
	{
		say(4000, "The annotations are not saved: save them, or close the file, first");
		return;
	}
	if (!app.issearching && c == 'r' && have_doc)
	{
		char path[PATH_MAX];
		fz_strlcpy(path, app.docpath, sizeof path);
		keep_key();
		pdfapp_close(&app);
		open_doc(path, 1);
		return;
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
	/* (Select pressed: what was selected is let go. The menu button and the wheel leave it, for Highlight.) */
	if (state == 1 && button == 1 && have_sel)
	{
		have_sel = 0;
		dirty = 1;
	}
	pdfapp_onmouse(&app, x, y, button, mods, state);
}

static int save(const char *to);
static void ask(int what);

/* Text from outside on one line. */
static void one_line(char *to, size_t size, const char *text)
{
	fz_strlcpy(to, text ? text : "", size);
	for (char *c = to; *c; c++)
		if ((unsigned char)*c < 32)
			*c = ' ';
}

/* Print: the document handed to lpr, which has the page print it with the browser's own print. A PDF
   goes as it is; anything else (XPS, EPUB, CBZ...) is made a PDF by mutool convert first, which
   lpr removes: in /tmp/.ossys, the part of /tmp that confined programs do not have (OSSys's ADR 0178), or in /tmp when a
   confined program runs this. Neither is waited for: lpr says what went wrong on standard error. */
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
		char *argv[] = { "/bin/sh", "-c", "at=/tmp/.ossys; [ -d $at ] || mkdir -m 700 $at 2>/dev/null || at=/tmp; t=$(mktemp $at/PDF-print.XXXXXX) && mutool convert -F pdf -o \"$t\" \"$1\" && exec lpr -r -J \"$2\" \"$t\"; rm -f \"$t\"; exit 1",
			"sh", (char *)path, (char *)base, NULL };
		r = posix_spawn(&pid, argv[0], NULL, NULL, argv, environ);
	}
	say(3000, r == 0 ? "Sent to the browser's printer" : "Cannot print: lpr could not be started");
}


/*
 * Annotations.
 */

static pdf_document *the_pdf(void) { return have_doc && app.doc ? pdf_specifics(app.ctx, app.doc) : NULL; }

static int signature_agreed;      /* a save may break the document's signature: that was asked */

/* A document was opened: whether it takes annotations. */
static void opened(void)
{
	changed = have_sel = told = unwritable = signature_agreed = 0;
	grab = GRAB_NONE;
	marks_stale = 1;
	annot_ok = 0;
	if (!the_pdf())
		annot_why = "Only a PDF can be annotated";
	else if (!fz_has_permission(app.ctx, app.doc, FZ_PERMISSION_ANNOTATE))
		annot_why = "This PDF does not allow annotation";
	else
	{
		annot_ok = 1;
		unwritable = access(app.docpath, W_OK) != 0;
	}
}

/* A place in the window: whether it is on the page shown, and where on the page (in the page's units). */
static int on_page(int x, int y)
{
	return have_doc && app.image && x < app.winw && x >= app.panx && x < app.panx + app.imgw && y >= app.pany && y < app.pany + app.imgh;
}

static fz_point page_point(int x, int y)
{
	fz_irect r = fz_pixmap_bbox(app.ctx, app.image);
	fz_point p = { x - app.panx + r.x0, y - app.pany + r.y0 };
	return fz_transform_point(p, fz_invert_matrix(view_ctm()));
}

/* What went wrong (in a fz_catch), along the top. */
static void say_caught(const char *doing)
{
	char text[1024];
	fz_snprintf(text, sizeof text, "%s: %s", doing, fz_caught_message(app.ctx));
	fz_ignore_error(app.ctx);
	say(6000, text);
}

/* ---- The page's text ---- */

/* How far t is outside the range that a rectangle has along a direction, and that range. */
static float outside(fz_rect r, fz_point dir, float t, float *lo, float *hi)
{
	float x0 = r.x0 * dir.x, x1 = r.x1 * dir.x, y0 = r.y0 * dir.y, y1 = r.y1 * dir.y;
	*lo = fz_min(x0, x1) + fz_min(y0, y1);
	*hi = fz_max(x0, x1) + fz_max(y0, y1);
	return t < *lo ? *lo - t : t > *hi ? t - *hi : 0;
}

/* The line of text a place on the page belongs to: whether the place is on it (or as good as), and the point of its
   middle nearest to the place. Beside a line is nearer to it than above or below it, within its block; another block
   (another column) is as far as it is. NULL-safe; 0 where the page has no text. */
static int text_near(fz_point p, fz_point *on)
{
	float least = 1e30f;
	int is_on = 0;
	*on = p;
	if (!have_doc || !app.page_text)
		return 0;
	for (fz_stext_block *block = app.page_text->first_block; block; block = block->next)
	{
		if (block->type != FZ_STEXT_BLOCK_TEXT)
			continue;
		for (fz_stext_line *line = block->u.t.first_line; line; line = line->next)
		{
			fz_point dir = line->dir, up = { -line->dir.y, line->dir.x };
			float t = p.x * dir.x + p.y * dir.y, s = p.x * up.x + p.y * up.y;
			float lo, hi, under, over, along, across, away;
			if (!line->first_char)
				continue;
			away = outside(block->bbox, dir, t, &lo, &hi);
			across = outside(line->bbox, up, s, &under, &over);
			along = outside(line->bbox, dir, t, &lo, &hi);
			if (across + away + along * 0.02f < least)
			{
				least = across + away + along * 0.02f;
				is_on = across == 0 && along < 3;
				t = fz_clamp(t, lo + 0.1f, fz_max(lo, hi - 0.1f));
				s = (under + over) / 2;
				on->x = t * dir.x + s * up.x;
				on->y = t * dir.y + s * up.y;
			}
		}
	}
	return is_on;
}

/* What is selected: the text between two places, line by line as it is read (a drag with select). The clipboard has it when
   the drag ends (take_text). */
static void select_between(fz_point a, fz_point b)
{
	text_near(a, &a);
	text_near(b, &b);
	sel_a = a;
	sel_b = b;
	sel_page = app.pageno;
	sel_n = app.page_text ? fz_highlight_selection(app.ctx, app.page_text, a, b, sel_quads, (int)nelem(sel_quads)) : 0;
	have_sel = sel_n > 0;
	dirty = 1;
}

static void take_text(void)
{
	fz_context *ctx = app.ctx;
	fz_try(ctx)
	{
		char *s = have_sel ? fz_copy_selection(ctx, app.page_text, sel_a, sel_b, 0) : NULL;
		fz_free(ctx, sel_text);
		sel_text = s;
		if (s && s[0])
			SDL_SetClipboardText(s);
	}
	fz_catch(ctx)
		fz_ignore_error(ctx);
}

/* Or what a rectangle touches (a drag with the menu button, pdfapp's): a quad for each line that has some of it. */
static void select_rect(fz_rect r)
{
	sel_page = app.pageno;
	sel_n = 0;
	for (fz_stext_block *block = app.page_text ? app.page_text->first_block : NULL; block; block = block->next)
	{
		if (block->type != FZ_STEXT_BLOCK_TEXT)
			continue;
		for (fz_stext_line *line = block->u.t.first_line; line; line = line->next)
		{
			fz_rect q = fz_empty_rect;
			for (fz_stext_char *ch = line->first_char; ch; ch = ch->next)
			{
				fz_rect b = fz_rect_from_quad(ch->quad);
				if (b.x1 >= r.x0 && b.x0 <= r.x1 && b.y1 >= r.y0 && b.y0 <= r.y1)
					q = fz_union_rect(q, b);
			}
			if (!fz_is_empty_rect(q) && sel_n < (int)nelem(sel_quads))
				sel_quads[sel_n++] = fz_quad_from_rect(q);
		}
	}
	have_sel = sel_n > 0;
}

/* The link at a place on the page. */
static int link_at(fz_point p)
{
	for (fz_link *l = app.page_links; l; l = l->next)
		if (fz_is_point_inside_rect(p, l->rect))
			return 1;
	return 0;
}

/* ---- The page's notes and highlights ---- */

static int is_note(pdf_annot *a) { return pdf_annot_type(app.ctx, a) == PDF_ANNOT_TEXT; }
static int is_ours(pdf_annot *a) { return is_note(a) || pdf_annot_type(app.ctx, a) == PDF_ANNOT_HIGHLIGHT; }
static int has_text(pdf_annot *a) { const char *s = pdf_annot_contents(app.ctx, a); return s && s[0]; }
static int is_reply(pdf_annot *a) { return pdf_dict_get(app.ctx, pdf_annot_obj(app.ctx, a), PDF_NAME(IRT)) != NULL; }

/* The page shown, if it is a PDF's. */
static pdf_page *shown_page(void) { return the_pdf() && app.page ? pdf_page_from_fz_page(app.ctx, app.page) : NULL; }

/* The note or highlight at a place on the page (a note before a highlight, what was made later before what was earlier,
   a reply only where nothing else is), and its number among the page's annotations; NULL if none. (May throw.) */
static pdf_annot *annot_at(pdf_page *page, fz_point p, int *number)
{
	fz_context *ctx = app.ctx;
	pdf_annot *found = NULL;
	int i = 0, best = 0;
	for (pdf_annot *a = pdf_first_annot(ctx, page); a; a = pdf_next_annot(ctx, a), i++)
	{
		int hit = 0, rank;
		if (!is_ours(a) || (pdf_annot_flags(ctx, a) & (PDF_ANNOT_IS_HIDDEN | PDF_ANNOT_IS_NO_VIEW)))
			continue;
		rank = is_note(a) ? 3 : 2;
		if (is_reply(a))
			rank = 1;
		if (rank < best)
			continue;
		if (is_note(a))
			hit = fz_is_point_inside_rect(p, fz_expand_rect(pdf_bound_annot(ctx, a), 4 * density * 72 / app.resolution)); /* (small when the page is) */
		else
			for (int q = pdf_annot_quad_point_count(ctx, a) - 1; q >= 0 && !hit; q--)
				hit = fz_is_point_inside_quad(p, pdf_annot_quad_point(ctx, a, q));
		if (hit)
		{
			found = a;
			best = rank;
			*number = i;
		}
	}
	return found;
}

/* That of the page shown: its number (-1: none), whether it is a note, whether it has text, and where it is. */
struct spot { int annot, note, text, flags; fz_rect at; float rgb[3]; };
static struct spot press_spot;

static struct spot spot_at(fz_point p)
{
	fz_context *ctx = app.ctx;
	struct spot s = { -1, 0, 0, 0, { 0, 0, 0, 0 }, { 1, 1, 0 } };
	pdf_page *page = shown_page();
	fz_try(ctx)
	{
		int number;
		pdf_annot *a = page ? annot_at(page, p, &number) : NULL;
		if (a)
		{
			s.note = is_note(a);
			s.text = has_text(a);
			s.flags = pdf_annot_flags(ctx, a);
			s.at = pdf_bound_annot(ctx, a);
			int n;
			float c[4];
			pdf_annot_color(ctx, a, &n, c);
			for (int i = 0; n == 3 && i < 3; i++)
				s.rgb[i] = fz_clamp(c[i], 0, 1);
			s.annot = number;
		}
	}
	fz_catch(ctx)
	{
		fz_ignore_error(ctx);
		s.annot = -1;
	}
	return s;
}

/* Where the highlights with a comment are marked: the top right of the first line of each. Found again when the page is drawn. */
static void find_marks(void)
{
	fz_context *ctx = app.ctx;
	pdf_page *page = shown_page();
	marks_stale = marks_n = 0;
	fz_try(ctx)
		for (pdf_annot *a = page ? pdf_first_annot(ctx, page) : NULL; a && marks_n < (int)nelem(marks); a = pdf_next_annot(ctx, a))
			if (!is_note(a) && is_ours(a) && has_text(a) && pdf_annot_quad_point_count(ctx, a) > 0)
				marks[marks_n++] = pdf_annot_quad_point(ctx, a, 0).ur;
	fz_catch(ctx)
		fz_ignore_error(ctx);
}

/* ---- Changing them ---- */

enum { EDIT_HIGHLIGHT, EDIT_NOTE, EDIT_TEXT, EDIT_MOVE, EDIT_COLOUR, EDIT_REMOVE };

/* A note's top left put at a place on the page, kept within it. (A note is drawn upright and at its own size whatever the
   page's rotation, turned about the corner of its Rect: so it is looked at where it came to be, and put right.) */
static void put_note(pdf_annot *a, fz_point at)
{
	fz_context *ctx = app.ctx;
	fz_rect r = pdf_annot_rect(ctx, a), page = pdf_bound_page(ctx, pdf_annot_page(ctx, a), FZ_CROP_BOX), b;
	float w = fz_clamp(r.x1 - r.x0, 10, 100), h = fz_clamp(r.y1 - r.y0, 10, 100);
	at.x = fz_clamp(at.x, page.x0, fz_max(page.x0, page.x1 - 20));
	at.y = fz_clamp(at.y, page.y0, fz_max(page.y0, page.y1 - 20));
	r = fz_make_rect(at.x, at.y, at.x + w, at.y + h);
	pdf_set_annot_rect(ctx, a, r);
	pdf_update_annot(ctx, a);
	b = pdf_bound_annot(ctx, a);
	if (fz_abs(b.x0 - at.x) > 0.01f || fz_abs(b.y0 - at.y) > 0.01f)
		pdf_set_annot_rect(ctx, a, fz_translate_rect(r, at.x - b.x0, at.y - b.y0));
}

/* The box other readers show an annotation's text in stands to its right. */
static void put_popup(pdf_annot *a)
{
	fz_rect b = pdf_bound_annot(app.ctx, a);
	pdf_set_annot_popup(app.ctx, a, fz_make_rect(b.x1 + 4, b.y0, b.x1 + 204, b.y0 + 100));
}

/* One change to an annotation of page `pageno` (its number among them; -1: a new one), as one step that can be undone. The step's name
   has the page's number before it. `with` makes it part of the step before. The page is drawn again with what it has now, and
   the title gets its star. The number of the annotation, or -1 if it could not be done (said along the top). */
static int edit(int what, int pageno, int number, const char *text, fz_point at, int with)
{
	static const char *const names[] = { "highlight", "add note", "change text", "move note", "colour", "remove" };
	fz_context *ctx = app.ctx;
	pdf_document *pdf = the_pdf();
	pdf_page *page = NULL;
	pdf_annot *made = NULL, *a = NULL;
	int begun = 0, done = -1, steps;
	if (!annot_ok)
	{
		say(4000, have_doc ? annot_why : "No document");
		return -1;
	}
	fz_var(page);
	fz_var(made);
	fz_var(begun);
	fz_var(done);
	fz_try(ctx)
	{
		char name[64];
		int i = 0;
		pdf_enable_journal(ctx, pdf);
		page = pdf_load_page(ctx, pdf, pageno - 1);
		for (a = pdf_first_annot(ctx, page); a && (number < 0 || i < number); a = pdf_next_annot(ctx, a))
			i++;
		if (number >= 0 && (!a || !is_ours(a)))
			fz_throw(ctx, FZ_ERROR_ARGUMENT, "it is no longer there");
		fz_snprintf(name, sizeof name, "%d %s", pageno, names[what]);
		if (with)
			pdf_begin_implicit_operation(ctx, pdf);
		else
			pdf_begin_operation(ctx, pdf, name);
		begun = 1;
		switch (what)
		{
		case EDIT_HIGHLIGHT:
			a = made = pdf_create_annot(ctx, page, PDF_ANNOT_HIGHLIGHT);
			pdf_set_annot_quad_points(ctx, a, sel_n, sel_quads);
			pdf_set_annot_color(ctx, a, 3, colours[colour].rgb);
			break;
		case EDIT_NOTE:
			a = made = pdf_create_annot(ctx, page, PDF_ANNOT_TEXT);
			pdf_set_annot_color(ctx, a, 3, colours[colour].rgb);
			pdf_set_annot_rect(ctx, a, fz_make_rect(0, 0, 20, 20));
			put_note(a, at);
			put_popup(a);
			pdf_set_annot_contents(ctx, a, text);
			break;
		case EDIT_TEXT:
			pdf_set_annot_contents(ctx, a, text);
			if (text[0] && !pdf_dict_get(ctx, pdf_annot_obj(ctx, a), PDF_NAME(Popup)))
				put_popup(a);
			break;
		case EDIT_MOVE:
		{
			/* (Its popup goes with it, if what the file says is one is.) */
			fz_rect was = pdf_bound_annot(ctx, a), is;
			pdf_obj *popup = pdf_dict_get(ctx, pdf_annot_obj(ctx, a), PDF_NAME(Popup));
			put_note(a, at);
			is = pdf_bound_annot(ctx, a);
			if (pdf_name_eq(ctx, pdf_dict_get(ctx, popup, PDF_NAME(Subtype)), PDF_NAME(Popup)))
				pdf_set_annot_popup(ctx, a, fz_translate_rect(pdf_annot_popup(ctx, a), is.x0 - was.x0, is.y0 - was.y0));
			break;
		}
		case EDIT_COLOUR:
			pdf_set_annot_color(ctx, a, 3, colours[colour].rgb);
			break;
		case EDIT_REMOVE:
			/* (With the replies to it, which would otherwise stand there by themselves.) */
			for (pdf_annot *r = pdf_first_annot(ctx, page), *next; r; r = next)
			{
				next = pdf_next_annot(ctx, r);
				if (r != a && !pdf_objcmp(ctx, pdf_dict_get(ctx, pdf_annot_obj(ctx, r), PDF_NAME(IRT)), pdf_annot_obj(ctx, a)))
					pdf_delete_annot(ctx, page, r);
			}
			pdf_delete_annot(ctx, page, a);
			a = NULL;
			break;
		}
		if (a)
			pdf_update_annot(ctx, a);
		pdf_end_operation(ctx, pdf);
		begun = 0;
		done = number < 0 ? i : number;
	}
	fz_always(ctx)
	{
		pdf_drop_annot(ctx, made);
		fz_drop_page(ctx, (fz_page *)page);
	}
	fz_catch(ctx)
	{
		char doing[64];
		fz_snprintf(doing, sizeof doing, "Cannot %s", names[what]);
		say_caught(doing);
		if (begun)
		{
			fz_try(ctx)
				pdf_abandon_operation(ctx, pdf);
			fz_catch(ctx)
				fz_ignore_error(ctx);
		}
	}
	changed = pdf_undoredo_state(ctx, pdf, &steps) > 0;
	have_sel = 0;
	if (pageno == app.pageno)
		pdfapp_reloadpage(&app);
	dirty = 1;
	if (done >= 0 && unwritable && !told)
	{
		told = 1;
		say(8000, "This file cannot be written: Save as, on the menu, keeps the annotations in another");
	}
	return done;
}

/* The last change taken back, or put back: the page it was on is shown. */
static void undo(int redo)
{
	fz_context *ctx = app.ctx;
	pdf_document *pdf = the_pdf();
	int steps = 0, at = pdf ? pdf_undoredo_state(ctx, pdf, &steps) : 0;
	if (redo ? at >= steps : at <= 0)
	{
		say(3000, redo ? "Nothing to redo" : "Nothing to undo");
		return;
	}
	fz_try(ctx)
	{
		const char *name = pdf_undoredo_step(ctx, pdf, redo ? at : at - 1), *what = name ? strchr(name, ' ') : NULL;
		char text[128];
		int page = name ? atoi(name) : app.pageno;
		fz_snprintf(text, sizeof text, "%s:%s", redo ? "Redone" : "Undone", what ? what : "");
		if (redo)
			pdf_redo(ctx, pdf);
		else
			pdf_undo(ctx, pdf);
		have_sel = 0;
		if (page != app.pageno)
			pdfapp_gotopage(&app, page);
		else
			pdfapp_reloadpage(&app);
		say(3000, text);
	}
	fz_catch(ctx)
		say_caught(redo ? "Cannot redo" : "Cannot undo");
	changed = pdf_undoredo_state(ctx, pdf, &steps) > 0;
	marks_stale = dirty = 1;
	wintitle_again();
}

/* ---- The box a note's text is in ---- */

/* Shown over the page beside what it belongs to: a line with whose it is and Remove, and the text (textbox.c). The
   annotation is known by its page and its number there; a new note (-1) is made only when the box closes with something in it. */
static struct
{
	textbox *tb;                /* NULL: no box */
	int page, annot, note;
	int fresh;                  /* the highlight was made just now: its comment is part of the same step */
	int fixed;                  /* only to be read */
	fz_rect at;                 /* what it is beside, on the page */
	char *was;                  /* the text as it opened */
	char author[160];
	SDL_Rect r;                 /* where it is in the window */
	int remove_x;               /* where Remove begins in its first line */
} box;

/* Closed, with what was typed kept (else as if it had not been). */
static void box_close(int keep)
{
	fz_context *ctx = app.ctx;
	textbox *tb = box.tb;
	char *text = NULL;
	if (!tb)
		return;
	box.tb = NULL;
	dirty = 1;
	if (grab == GRAB_BOX)
		grab = GRAB_NONE;
	fz_var(text);
	fz_try(ctx)
		text = tb_text(ctx, tb);
	fz_catch(ctx)
		say_caught("Cannot keep the text");
	tb_drop(ctx, tb);
	if (keep && !box.fixed && text && strcmp(text, box.was))
	{
		if (box.annot >= 0)
			edit(EDIT_TEXT, box.page, box.annot, text, fz_make_point(0, 0), box.fresh);
		else if (text[strspn(text, " \t\n")])
			edit(EDIT_NOTE, box.page, -1, text, fz_make_point(box.at.x0, box.at.y0), 0);
	}
	fz_free(ctx, text);
	fz_free(ctx, box.was);
	box.was = NULL;
}

#define BOX_TEXT 13             /* the size of its letters, in the desktop's pixels */

/* Opened on an annotation of the page shown (its number), or for a new note at a place. */
static void box_open(int annot, fz_point at, int fresh)
{
	fz_context *ctx = app.ctx;
	textbox *tb = NULL;
	box_close(1);
	fz_var(tb);
	fz_try(ctx)
	{
		pdf_page *page = shown_page();
		pdf_annot *a = page && annot >= 0 ? pdf_first_annot(ctx, page) : NULL;
		const char *text = "", *author = "";
		int cut, flags = 0;
		for (int i = 0; a && i < annot; i++)
			a = pdf_next_annot(ctx, a);
		if (annot >= 0 && !a)
			fz_throw(ctx, FZ_ERROR_ARGUMENT, "it is no longer there");
		box.note = 1;
		box.at = fz_make_rect(at.x, at.y, at.x + 16, at.y + 16);
		if (a)
		{
			text = pdf_annot_contents(ctx, a);
			box.note = is_note(a);
			box.at = pdf_bound_annot(ctx, a);
			flags = pdf_annot_flags(ctx, a);
			if (pdf_dict_get(ctx, pdf_annot_obj(ctx, a), PDF_NAME(T)))
				author = pdf_annot_author(ctx, a);
		}
		one_line(box.author, sizeof box.author, author);
		box.fixed = !annot_ok || (flags & (PDF_ANNOT_IS_READ_ONLY | PDF_ANNOT_IS_LOCKED_CONTENTS));
		tb = tb_new(ctx, the_font(), text ? text : "", box.fixed, &cut);
		if (cut)
		{
			/* (It is not to be saved short.) */
			tb_drop(ctx, tb);
			tb = NULL;
			tb = tb_new(ctx, the_font(), text, box.fixed = 1, &cut);
			say(6000, "This text is too long to be changed here: its beginning is shown");
		}
		box.was = tb_text(ctx, tb);
		tb_layout(ctx, tb, px(220), BOX_TEXT * density);
	}
	fz_catch(ctx)
	{
		tb_drop(ctx, tb);
		say_caught("Cannot open the note");
		return;
	}
	box.tb = tb;
	box.annot = annot;
	box.page = app.pageno;
	box.fresh = fresh;
	have_sel = 0;
	dirty = 1;
}

/* A rectangle of the page as the window's pixels (kept to numbers that are safe to draw with, whatever a PDF says). */
static SDL_Rect in_window(fz_rect r)
{
	fz_irect b = fz_pixmap_bbox(app.ctx, app.image);
	r = fz_transform_rect(r, view_ctm());
	float x0 = fz_clamp(r.x0 - b.x0 + app.panx, -30000, 30000), y0 = fz_clamp(r.y0 - b.y0 + app.pany, -30000, 30000);
	float x1 = fz_clamp(r.x1 - b.x0 + app.panx, -30000, 30000), y1 = fz_clamp(r.y1 - b.y0 + app.pany, -30000, 30000);
	if (!(x0 <= x1 && y0 <= y1))
		x0 = x1 = y0 = y1 = 0;
	SDL_Rect to = { (int)x0, (int)y0, (int)(x1 - x0), (int)(y1 - y0) };
	return to;
}

static void draw_box(SDL_Surface *to)
{
	fz_context *ctx = app.ctx;
	fz_pixmap *pix = NULL;
	int pad = px(8), head = px(26), edge = fz_maxi(1, px(1)), lead = (int)(BOX_TEXT * 1.35f * density + 1);
	int w = fz_mini(px(250), app.winw - px(8)), h, lines;
	SDL_Rect by = in_window(box.at);
	if (w < px(60) || box.page != app.pageno)
		return;
	fz_var(pix);
	fz_try(ctx)
	{
		lines = tb_layout(ctx, box.tb, w - 2 * pad - px(6), BOX_TEXT * density);
		lines = fz_clampi(lines, 3, fz_clampi((app.winh - head - 2 * pad) / lead, 1, 12));
		h = head + 2 * pad + lines * lead;
		/* Under what it belongs to, or over it, and always on the window. */
		box.r.x = fz_clampi(by.x, px(4), fz_maxi(px(4), app.winw - w - px(4)));
		box.r.y = by.y + by.h + px(6);
		if (box.r.y + h > app.winh && by.y - h - px(6) >= 0)
			box.r.y = by.y - h - px(6);
		box.r.y = fz_clampi(box.r.y, 0, fz_maxi(0, app.winh - h));
		box.r.w = w;
		box.r.h = h;
		pix = fz_new_pixmap(ctx, fz_device_rgb(ctx), w, h, NULL, 0);
		tb_fill(ctx, pix, fz_make_irect(0, 0, w, h), 0x807850);
		tb_fill(ctx, pix, fz_make_irect(edge, edge, w - edge, head), 0xf0e4a8);
		tb_fill(ctx, pix, fz_make_irect(edge, head, w - edge, h - edge), 0xfffce8);
		box.remove_x = w;
		if (!box.fixed && box.annot >= 0)
			box.remove_x = w - pad - words(ctx, pix, "Remove", -pad, head, w, 0x7a1010);
		words(ctx, pix, box.author[0] ? box.author : box.note ? "Note" : "Comment", pad, head, box.remove_x - pad, 0x403c20);
		tb_draw(ctx, box.tb, pix, fz_make_irect(pad, head + pad, w - pad - px(6), head + pad + lines * lead));
		put_pixmap(to, pix, box.r.x, box.r.y);
	}
	fz_always(ctx)
		fz_drop_pixmap(ctx, pix);
	fz_catch(ctx)
		fz_ignore_error(ctx);
}

static int in_box(int x, int y)
{
	return box.tb && x >= box.r.x && x < box.r.x + box.r.w && y >= box.r.y && y < box.r.y + box.r.h;
}

static void box_remove(void)
{
	int annot = box.annot, page = box.page;
	box_close(0);
	if (annot >= 0)
		edit(EDIT_REMOVE, page, annot, NULL, fz_make_point(0, 0), 0);
}

/* A press in the box (or, held, the pointer moved): Remove, or the caret, or text selected. */
static void box_press(int clicks, int extend)
{
	int x = mouse_x - box.r.x, y = mouse_y - box.r.y, head = px(26);
	if (!extend && y < head)
	{
		grab = GRAB_DEAD;
		if (x >= box.remove_x)
			box_remove();
		return;
	}
	tb_press(box.tb, x - px(8), y - head - px(8), clicks, extend);
	dirty = 1;
}

/* A key while the box is open: all are its own but those that save, and Escape. */
static void box_key(SDL_Keycode k, int mods)
{
	fz_context *ctx = app.ctx;
	if (k == SDLK_ESCAPE)
		box_close(0);
	else if ((mods & 4) && (k == SDLK_s || k == SDLK_RETURN || k == SDLK_KP_ENTER))
	{
		box_close(1);
		if (k == SDLK_s)
			save(NULL);
	}
	else
	{
		fz_try(ctx)
			tb_key(ctx, box.tb, k, mods);
		fz_catch(ctx)
			say_caught("Cannot change the text");
		dirty = 1;
	}
}

static void box_type(const char *text)
{
	fz_context *ctx = app.ctx;
	fz_try(ctx)
	{
		tb_insert(ctx, box.tb, text);
		tb_key(ctx, box.tb, 0, 0); /* (the caret brought into view) */
	}
	fz_catch(ctx)
		say_caught("Cannot change the text");
	dirty = 1;
}

/* ---- What select does on the page ---- */

/* Highlight: a Highlight annotation of the text selected, with the box for its comment open. */
static void highlight(void)
{
	int made;
	if (annot_ok && !(have_sel && sel_page == app.pageno))
	{
		say(4000, "Drag across the text to highlight it");
		return;
	}
	made = edit(EDIT_HIGHLIGHT, app.pageno, -1, NULL, fz_make_point(0, 0), 0);
	if (made >= 0)
		box_open(made, fz_make_point(0, 0), 1);
}

static void new_note(fz_point at)
{
	if (annot_ok)
		box_open(-1, at, 0);
	else
		say(4000, annot_why);
}

/* The pointer over the page where pdfapp has the plain one: a hand over what opens, the text's over text. */
static int pointer_over(void)
{
	struct spot s;
	fz_point p, on;
	if (in_box(mouse_x, mouse_y))
		return mouse_y - box.r.y >= px(26) ? CARET : mouse_x - box.r.x >= box.remove_x ? HAND : ARROW;
	if (!on_page(mouse_x, mouse_y) || app.ispanning || app.iscopying)
		return ARROW;
	p = page_point(mouse_x, mouse_y);
	s = spot_at(p);
	return s.annot >= 0 && (s.note || s.text) ? HAND : text_near(p, &on) ? CARET : ARROW;
}

/* Select went down on the page: what a drag from here will do is settled now, and what a click does when it is let go. */
static void page_press(int clicks, int shift)
{
	int closed = box.tb != NULL;
	fz_point on;
	box_close(1);
	press_x = mouse_x;
	press_y = mouse_y;
	press_clicks = clicks;
	press_shift = shift;
	press_closed = closed;
	moved = 0;
	press_page = app.pageno;
	press_link = 0;
	press_spot.annot = -1;
	if (have_sel)
		have_sel = 0, dirty = 1;
	grab = GRAB_PAGE;
	if (on_page(mouse_x, mouse_y) && !app.presentation_mode)
	{
		press_at = page_point(mouse_x, mouse_y);
		press_spot = spot_at(press_at);
		press_link = link_at(press_at);
		if (press_spot.note && press_spot.annot >= 0 && !shift)
			grab = GRAB_NOTE;
		else if (text_near(press_at, &on) || shift)
			grab = GRAB_TEXT;
		else if (closed && press_link)
			grab = GRAB_DEAD;
	}
	if (grab == GRAB_PAGE)
		on_mouse(mouse_x, mouse_y, 1, modifiers() & ~1, 1);
}

/* The pointer moved with select held on the page. */
static void page_drag(void)
{
	if (!moved && abs(mouse_x - press_x) < px(4) && abs(mouse_y - press_y) < px(4))
	{
		if (grab == GRAB_PAGE)
			on_mouse(mouse_x, mouse_y, 0, modifiers(), 0);
		return;
	}
	if (!moved && grab == GRAB_NOTE && (!annot_ok || (press_spot.flags & (PDF_ANNOT_IS_LOCKED | PDF_ANNOT_IS_READ_ONLY))))
	{
		say(4000, annot_ok ? "This note is locked" : annot_why);
		grab = GRAB_DEAD;
	}
	moved = 1;
	if (grab == GRAB_PAGE)
		on_mouse(mouse_x, mouse_y, 0, modifiers(), 0);
	else if (grab == GRAB_TEXT)
		select_between(press_at, page_point(mouse_x, mouse_y));
	dirty = 1;
}

/* Where a note being dragged would be let go: its top left. */
static fz_point note_to(void)
{
	fz_point p = page_point(mouse_x, mouse_y);
	return fz_make_point(press_spot.at.x0 + p.x - press_at.x, press_spot.at.y0 + p.y - press_at.y);
}

/* Select let go. */
static void page_release(void)
{
	int was = grab;
	grab = GRAB_NONE;
	if (was == GRAB_PAGE)
		on_mouse(mouse_x, mouse_y, 1, modifiers() & ~1, -1);
	if (was == GRAB_DEAD || was == GRAB_NONE || app.presentation_mode)
		return;
	if (moved)
	{
		clicked = 0;
		if (was == GRAB_NOTE)
			edit(EDIT_MOVE, app.pageno, press_spot.annot, NULL, note_to(), 0);
		else if (was == GRAB_TEXT && (press_shift || !annot_ok))
		{
			take_text();
			if (!press_shift && !told)
			{
				char text[256];
				told = 1;
				fz_snprintf(text, sizeof text, "%s: the text is selected, and copied", annot_why);
				say(6000, text);
			}
		}
		else if (was == GRAB_TEXT && have_sel)
			highlight();
		return;
	}
	/* A click. The second of two counts as one only if the first did nothing. */
	int second = press_clicks == 2 && clicked;
	clicked = 0;
	if (press_shift || app.pageno != press_page || !on_page(press_x, press_y))
		return;
	if (press_spot.annot >= 0 && (press_spot.note || press_spot.text || second))
		box_open(press_spot.annot, press_at, 0);
	else if (press_link)
	{
		/* (pdfapp follows it at the press. Where that was held back, for a drag from there might have been a highlight, it has it now.) */
		if (was == GRAB_TEXT && !press_closed)
		{
			on_mouse(press_x, press_y, 1, 0, 1);
			on_mouse(press_x, press_y, 1, 0, -1);
		}
	}
	else if (second)
		new_note(press_at);
	else
		clicked = press_clicks == 1;
}

/* A part of the window coloured: by a colour as a highlighter's pen (what is dark stays dark), or (rgb NULL) inverted. */
static void tint(SDL_Surface *to, SDL_Rect r, const float *rgb)
{
	SDL_Rect page = { fz_maxi(0, app.panx), fz_maxi(0, app.pany), 0, 0 };
	page.w = fz_mini(app.winw, app.panx + app.imgw) - page.x;
	page.h = fz_mini(app.winh, app.pany + app.imgh) - page.y;
	if (to->format->BytesPerPixel != 4 || !SDL_IntersectRect(&r, &page, &r))
		return;
	int shift[3] = { to->format->Rshift, to->format->Gshift, to->format->Bshift };
	int by[3] = { 0, 0, 0 };
	for (int i = 0; rgb && i < 3; i++)
		by[i] = (int)(rgb[i] * 256);
	for (int y = r.y; y < r.y + r.h; y++)
	{
		Uint32 *d = (Uint32 *)((Uint8 *)to->pixels + (size_t)y * to->pitch) + r.x;
		for (int x = 0; x < r.w; x++, d++)
		{
			Uint32 made = 0;
			for (int i = 0; i < 3; i++)
			{
				Uint32 v = *d >> shift[i] & 255;
				made |= (rgb ? v * by[i] >> 8 : 255 - v) << shift[i];
			}
			*d = made;
		}
	}
}

/* Over the page: the text selected (in the highlight's colour while the drag will make one), the marks of highlights that
   have a comment, a note on its way, and the box. */
static void draw_annotating(SDL_Surface *to)
{
	const float *pen = grab == GRAB_TEXT && annot_ok && !press_shift ? colours[colour].rgb : NULL;
	if (have_sel && sel_page != app.pageno)
		have_sel = 0;
	for (int i = 0; have_sel && i < sel_n; i++)
		tint(to, in_window(fz_rect_from_quad(sel_quads[i])), pen);
	if (marks_stale)
		find_marks();
	for (int i = 0; i < marks_n; i++)
	{
		/* A small balloon. */
		SDL_Rect at = in_window(fz_make_rect(marks[i].x, marks[i].y, marks[i].x, marks[i].y));
		SDL_Rect edge = { at.x - px(5), at.y - px(6), px(11), px(9) }, tail = { at.x - px(3), at.y + px(3), px(3), px(3) };
		SDL_Rect in = { edge.x + px(1), edge.y + px(1), edge.w - px(2), edge.h - px(2) };
		if (at.x < 0 || at.x >= app.winw)
			continue;
		SDL_FillRect(to, &edge, SDL_MapRGB(to->format, 0x60, 0x50, 0x10));
		SDL_FillRect(to, &tail, SDL_MapRGB(to->format, 0x60, 0x50, 0x10));
		SDL_FillRect(to, &in, SDL_MapRGB(to->format, 0xff, 0xf0, 0xa0));
	}
	/* A note being dragged, or one the box is open for that is not made yet. */
	if ((grab == GRAB_NOTE && moved) || (box.tb && box.annot < 0 && box.page == app.pageno))
	{
		fz_point p = grab == GRAB_NOTE ? note_to() : fz_make_point(box.at.x0, box.at.y0);
		SDL_Rect r = in_window(fz_make_rect(p.x, p.y, p.x + 16, p.y + 16)), in = { r.x + px(1), r.y + px(1), r.w - px(2), r.h - px(2) };
		const float *rgb = grab == GRAB_NOTE ? press_spot.rgb : colours[colour].rgb;
		SDL_FillRect(to, &r, SDL_MapRGB(to->format, 0, 0, 0));
		SDL_FillRect(to, &in, SDL_MapRGB(to->format, (Uint8)(rgb[0] * 255), (Uint8)(rgb[1] * 255), (Uint8)(rgb[2] * 255)));
	}
	if (box.tb)
		draw_box(to);
}

/* Whether a save would break a signature in the document. An incremental one changes nothing a signature covers; but a
   document can be certified so that only less than annotating may follow (DocMDP: 1 nothing, 2 filling in forms, which is
   what it is when it does not say; 3 annotating too), and a file MuPDF repaired is written anew. */
static int breaks_signature(pdf_document *pdf, int incremental)
{
	fz_context *ctx = app.ctx;
	int breaks = 0;
	fz_try(ctx)
	{
		pdf_obj *root = pdf_dict_get(ctx, pdf_trailer(ctx, pdf), PDF_NAME(Root));
		pdf_obj *certified = pdf_dict_getp(ctx, root, "Perms/DocMDP/Reference");
		for (int i = 0; i < pdf_array_len(ctx, certified); i++)
		{
			pdf_obj *allowed = pdf_dict_getp(ctx, pdf_array_get(ctx, certified, i), "TransformParams/P");
			breaks |= !allowed || pdf_to_int(ctx, allowed) < 3;
		}
		if (!incremental && (certified || (pdf_to_int(ctx, pdf_dict_getp(ctx, root, "AcroForm/SigFlags")) & 1)))
			breaks = 1;
	}
	fz_catch(ctx)
		fz_ignore_error(ctx);
	return breaks;
}

/* A save that would is asked about first; what was to follow it (the window closing, another file) waits. */
static char *signature_to;
static int signature_then;

static void ask_signature(const char *to)
{
	static const SDL_OSSYS_MenuEntry entries[] = {
		{ "Save anyway", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		{ "Cancel", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
	};
	SDL_free(signature_to);
	signature_to = to ? SDL_strdup(to) : NULL;
	menu_shown = MENU_SIGNATURE;
	say(12000, "This PDF is signed: saving the annotations into it makes its signature invalid");
	if (SDL_OSSYS_ShowMenu("Signed", entries, SDL_arraysize(entries)) != 0)
		say(4000, SDL_GetError());
}

/* The key the document is read with, taken from it as it is closed, to open it again with (muview_needs_password). */
static void keep_key(void)
{
	pdf_document *pdf = the_pdf();
	pdf_drop_crypt(app.ctx, kept_key);
	kept_key = pdf ? pdf->crypt : NULL;
	if (pdf)
		pdf->crypt = NULL;
}

/* Save (to NULL: the file itself) or Save as. An incremental save where MuPDF can make one: into the file
   itself it is appended there; to another name the file as it was is copied beside that name, appended to,
   and renamed. Where it cannot (a file MuPDF repaired), the whole document is written beside the name and
   renamed. Then the document is opened again from what was written, at the same page. 1 if it was saved. */
static int save(const char *to)
{
	box_close(1);
	if (!to && changed && unwritable)
	{
		ask(THEN_NOTHING);
		return 0;
	}
	fz_context *ctx = app.ctx;
	pdf_document *pdf = the_pdf();
	pdf_write_options opts = pdf_default_write_options;
	char path[PATH_MAX], part[PATH_MAX + 8];
	int same, in_place, ok = 0;
	if (!pdf)
	{
		say(4000, have_doc ? "Only a PDF can be saved" : "No document");
		return 0;
	}
	fz_strlcpy(path, to ? to : app.docpath, sizeof path);
	same = !strcmp(path, app.docpath);
	if (same && !changed)
	{
		say(3000, "Nothing to save");
		return 1;
	}
	opts.do_incremental = pdf_can_be_saved_incrementally(ctx, pdf);
	if (changed && !signature_agreed && breaks_signature(pdf, opts.do_incremental))
	{
		ask_signature(to);
		return 0;
	}
	in_place = same && opts.do_incremental;
	fz_snprintf(part, sizeof part, "%s.part", path);
	opening = 1; /* (errors are said along the top, not printed) */
	fz_try(ctx)
	{
		if (in_place)
			pdf_save_document(ctx, pdf, path, &opts);
		else
		{
			if ((opts.do_incremental || !changed) && copy_file(app.docpath, part) != 0)
				fz_throw(ctx, FZ_ERROR_SYSTEM, "%s", strerror(errno));
			if (changed)
				pdf_save_document(ctx, pdf, part, &opts);
			if (rename(part, path) != 0)
				fz_throw(ctx, FZ_ERROR_SYSTEM, "%s", strerror(errno));
		}
		ok = 1;
	}
	fz_catch(ctx)
	{
		say_caught("Cannot save");
		if (!in_place)
			remove(part);
	}
	if (ok)
	{
		keep_key();
		pdfapp_close(&app);
		have_doc = changed = 0;
		if (open_doc(path, 1))
			say(3000, "Saved");
	}
	opening = 0;
	dirty = 1;
	return ok;
}

/* Something is not saved and the window is to close, or another file to open: asked with a menu, Save,
   Discard or Cancel (dismissed, it is Cancel). For a file that cannot be written Save is Save as, with a field for the
   name; and that is asked for Save alone too. */
enum { ASK_SAVE, ASK_SAVE_PATH, ASK_DISCARD, ASK_CANCEL };

static void ask(int what)
{
	static char path[PATH_MAX];
	const char *base = strrchr(app.docpath, '/');
	/* (Offered in the home directory: where it is now cannot be written, as like as not.) */
	const char *home = getenv("HOME");
	fz_snprintf(path, sizeof path, "%s/%s", home && home[0] ? home : "/home", base ? base + 1 : app.docpath);
	SDL_OSSYS_MenuEntry entries[] = {
		[ASK_SAVE] = { unwritable ? "Save as" : "Save", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[ASK_SAVE_PATH] = { "", ASK_SAVE, path, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[ASK_DISCARD] = { "Discard", -1, NULL, what == THEN_NOTHING ? SDL_TRUE : SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[ASK_CANCEL] = { "Cancel", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
	};
	int n = SDL_arraysize(entries);
	if (!unwritable)
	{
		/* (No field: Save is chosen itself. What follows it moves up.) */
		memmove(entries + ASK_SAVE_PATH, entries + ASK_DISCARD, 2 * sizeof entries[0]);
		n--;
	}
	then = what;
	menu_shown = MENU_ASK;
	say(8000, unwritable ? "This file cannot be written: Save as another, or Cancel" : "The annotations are not saved: Save, Discard or Cancel");
	if (SDL_OSSYS_ShowMenu("Not saved", entries, n) != 0)
		say(4000, SDL_GetError());
}

static void want(char *path);

/* What was to be done once the document was saved, or not wanted. */
static void follow_answer(int what)
{
	if (what == THEN_CLOSE)
		closing = 1;
	else if (what == THEN_OPEN && held)
	{
		want(held);
		held = NULL;
	}
	SDL_free(held);
	held = NULL;
}

/* The question's answer. */
static void answered(int answer, const char *path)
{
	int what = then;
	then = THEN_NOTHING;
	message_until = 1;
	signature_then = what;
	if (!unwritable && answer > ASK_SAVE)
		answer++;
	if (answer == ASK_SAVE || (answer == ASK_SAVE_PATH && path && path[0]) ? !save(answer == ASK_SAVE ? NULL : path) : answer != ASK_DISCARD)
		what = THEN_NOTHING;
	else
		changed = 0;
	if (menu_shown == MENU_SIGNATURE)
		return; /* (a second question: what this one was about waits for that) */
	signature_then = THEN_NOTHING;
	follow_answer(what);
}

/* Whether to break the signature. */
static void answered_signature(int answer)
{
	int what = signature_then;
	signature_then = THEN_NOTHING;
	message_until = 1;
	signature_agreed = answer == 0;
	if (!signature_agreed || !save(signature_to))
		what = THEN_NOTHING;
	follow_answer(what);
}

/* The window's menu: Open, with a field for a path (the desktop has no file chooser: a file is
   dropped on the window, or its path typed here), Save and Save as (a field for a path), Undo and Redo, Highlight, Add note
   (over a note or a highlight: its text, which opens in the box) and Remove, Colour (what is highlighted from now on, and
   what the menu is over), Zoom, Print, and Quit. Shown for a place in the window, where the menu button went down. */
enum { MENU_OPEN, MENU_OPEN_PATH, MENU_SAVE, MENU_SAVE_AS, MENU_SAVE_PATH, MENU_UNDO, MENU_REDO, MENU_HIGHLIGHT, MENU_NOTE, MENU_REMOVE,
	MENU_COLOUR, MENU_COLOURS, MENU_ZOOM = MENU_COLOURS + nelem(colours), MENU_ZOOM_IN, MENU_ZOOM_OUT, MENU_ACTUAL, MENU_FIT_WIDTH, MENU_FIT_PAGE, MENU_PRINT, MENU_QUIT };

static void show_menu(int x, int y)
{
	static char dir[PATH_MAX], path[PATH_MAX];
	const char *note = "Add note", *remove = "Remove";
	int is_pdf = the_pdf() != NULL, at = 0, steps = 0;
	while (waitpid(-1, NULL, WNOHANG) > 0) {} /* (lpr, or a link's browse, done since) */
	box_close(1);
	menu_shown = MENU_WINDOW;
	menu_page = app.pageno;
	menu_annot = -1;
	menu_on_page = annot_ok && on_page(x, y);
	fz_strlcpy(path, have_doc && app.docpath ? app.docpath : "", sizeof path);
	if (is_pdf)
		at = pdf_undoredo_state(app.ctx, the_pdf(), &steps);
	if (menu_on_page)
	{
		menu_point = page_point(x, y);
		struct spot s = spot_at(menu_point);
		menu_annot = s.annot;
		if (s.annot >= 0)
		{
			note = s.note ? "Edit note" : s.text ? "Edit comment" : "Add comment";
			remove = s.note ? "Remove note" : "Remove highlight";
			if (s.flags & (PDF_ANNOT_IS_LOCKED | PDF_ANNOT_IS_READ_ONLY))
				menu_annot = -2; /* (locked: its text may be read) */
		}
	}
	const char *slash = have_doc && app.docpath ? strrchr(app.docpath, '/') : NULL;
	if (slash && slash != app.docpath)
		fz_strlcpy(dir, app.docpath, fz_mini(sizeof dir, (int)(slash - app.docpath) + 2));
	else
		fz_strlcpy(dir, "/home/", sizeof dir);
	SDL_OSSYS_MenuEntry entries[] = {
		[MENU_OPEN] = { "Open", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_OPEN_PATH] = { "", MENU_OPEN, dir, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_SAVE] = { "Save", -1, NULL, changed ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_SAVE_AS] = { "Save as", -1, NULL, is_pdf ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_TRUE },
		[MENU_SAVE_PATH] = { "", MENU_SAVE_AS, path, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_UNDO] = { "Undo", -1, NULL, at > 0 ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_REDO] = { "Redo", -1, NULL, at < steps ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_TRUE },
		[MENU_HIGHLIGHT] = { "Highlight", -1, NULL, annot_ok && have_sel && sel_page == app.pageno ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_NOTE] = { note, -1, NULL, menu_on_page ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_REMOVE] = { remove, -1, NULL, menu_annot >= 0 ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_COLOUR] = { "Colour", -1, NULL, annot_ok ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_TRUE },
		[MENU_ZOOM] = { "Zoom", -1, NULL, have_doc ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_ZOOM_IN] = { "Zoom in", MENU_ZOOM, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_ZOOM_OUT] = { "Zoom out", MENU_ZOOM, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[MENU_ACTUAL] = { "Actual size", MENU_ZOOM, NULL, SDL_FALSE, SDL_FALSE, SDL_TRUE },
		[MENU_FIT_WIDTH] = { "Fit width", MENU_ZOOM, NULL, SDL_FALSE, fit == FIT_WIDTH ? SDL_TRUE : SDL_FALSE, SDL_FALSE },
		[MENU_FIT_PAGE] = { "Fit page", MENU_ZOOM, NULL, SDL_FALSE, fit == FIT_PAGE ? SDL_TRUE : SDL_FALSE, SDL_FALSE },
		[MENU_PRINT] = { "Print", -1, NULL, have_doc ? SDL_FALSE : SDL_TRUE, SDL_FALSE, SDL_FALSE },
		[MENU_QUIT] = { "Quit", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
	};
	for (int i = 0; i < (int)nelem(colours); i++)
		entries[MENU_COLOURS + i] = (SDL_OSSYS_MenuEntry){ colours[i].name, MENU_COLOUR, NULL, SDL_FALSE, i == colour ? SDL_TRUE : SDL_FALSE, SDL_FALSE };
	if (SDL_OSSYS_ShowMenu("PDF", entries, SDL_arraysize(entries)) != 0)
		say(3000, SDL_GetError());
}

/* The menu in the box: the clipboard (a finger has no keys for it), and Remove. */
enum { BOX_CUT, BOX_COPY, BOX_PASTE, BOX_ALL, BOX_REMOVE };

static void show_box_menu(void)
{
	SDL_bool fixed = box.fixed ? SDL_TRUE : SDL_FALSE;
	SDL_OSSYS_MenuEntry entries[] = {
		[BOX_CUT] = { "Cut", -1, NULL, fixed, SDL_FALSE, SDL_FALSE },
		[BOX_COPY] = { "Copy", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_FALSE },
		[BOX_PASTE] = { "Paste", -1, NULL, fixed, SDL_FALSE, SDL_FALSE },
		[BOX_ALL] = { "Select all", -1, NULL, SDL_FALSE, SDL_FALSE, SDL_TRUE },
		[BOX_REMOVE] = { box.note ? "Remove note" : "Remove highlight", -1, NULL, fixed || box.annot < 0 ? SDL_TRUE : SDL_FALSE, SDL_FALSE, SDL_FALSE },
	};
	menu_shown = MENU_BOX;
	if (SDL_OSSYS_ShowMenu(box.note ? "Note" : "Comment", entries, SDL_arraysize(entries)) != 0)
		say(3000, SDL_GetError());
}

static void box_menu(int chosen)
{
	static const SDL_Keycode keys[] = { SDLK_x, SDLK_c, SDLK_v, SDLK_a };
	if (!box.tb)
		return;
	if (chosen == BOX_REMOVE)
		box_remove();
	else if (chosen >= 0 && chosen < (int)nelem(keys))
		box_key(keys[chosen], 4);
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
	if (in_box(mouse_x, mouse_y) && (button == 4 || button == 5))
	{
		tb_scroll(box.tb, button == 4 ? -2 : 2);
		dirty = 1;
		return;
	}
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

/* A small part of a notch, as a finger or a touchpad gives them: the page goes as far as the finger (a notch is 100 of the
   desktop's pixels). At its end, a notch more turns the page: once, until the finger has rested. */
static void fine_wheel(float dx, float dy)
{
	static float beyond;
	static Uint32 last, turned;
	Uint32 now = SDL_GetTicks();
	int x = app.panx, y = app.pany, step = (int)SDL_roundf(dy * 100 * density);
	if (now - last > 400)
		beyond = turned = 0;
	last = now;
	if (!have_doc)
		return;
	if (in_box(mouse_x, mouse_y))
	{
		beyond += dy;
		if (fz_abs(beyond) >= 0.2f)
		{
			tb_scroll(box.tb, beyond > 0 ? -1 : 1);
			beyond = 0;
			dirty = 1;
		}
		return;
	}
	if (app.imgw > app.winw)
		app.panx = fz_clampi(x - (int)SDL_roundf(dx * 100 * density), app.winw - app.imgw, 0);
	if (app.imgh > app.winh)
		app.pany = fz_clampi(y + step, app.winh - app.imgh, 0);
	if (app.pany != y || step == 0 || beyond * dy < 0)
		beyond = 0;
	else
		beyond += dy;
	if (app.panx != x || app.pany != y)
		dirty = 1;
	if (fz_abs(beyond) >= 1 && !turned)
	{
		turned = 1;
		wheel(beyond > 0 ? 4 : 5);
		beyond = 0;
	}
}

/* ---- A password asked for ---- */

/* It has been tried, or is not wanted: nothing of it is kept. */
static void pw_tried(void)
{
	wipe(pw.typed, sizeof pw.typed);
	pw.n = pw.ready = 0;
	if (spent)
		wipe(spent, strlen(spent));
	spent = NULL;
	wipe_stack();
}

/* Typed or pasted: what is on one line. */
static void pw_type(const char *text)
{
	for (; *text && *text != '\n' && *text != '\r'; text++)
		if (pw.n < (int)sizeof pw.typed - 1)
			pw.typed[pw.n++] = *text;
	pw.typed[pw.n] = 0;
	dirty = 1;
}

static void pw_key(SDL_Keycode k, int mods)
{
	if (k == SDLK_RETURN || k == SDLK_KP_ENTER)
	{
		pw.ready = 1;
		if (open_doc(pw.path, 0))
			pw.first = 0;
	}
	else if (k == SDLK_ESCAPE)
	{
		pw_tried();
		pw.on = 0;
		closing = pw.first;
	}
	else if (k == SDLK_BACKSPACE)
	{
		/* (A character, or with Ctrl all of it.) */
		do
			if (pw.n)
				pw.n--;
		while (pw.n && ((mods & 4) || (pw.typed[pw.n] & 0xc0) == 0x80));
		wipe(pw.typed + pw.n, sizeof pw.typed - pw.n);
	}
	else if (k == SDLK_v && (mods & 4))
	{
		char *text = SDL_GetClipboardText();
		if (text)
		{
			pw_type(text);
			wipe(text, strlen(text));
		}
		SDL_free(text);
	}
	dirty = 1;
}

/* The wait for an event while some of a password has been typed. It is not in mutool.freeze, so that the program is not
   frozen for a suspended session with it: it is started again instead, and asks again. */
static __attribute__((noinline)) int pw_wait(SDL_Event *e, int timeout)
{
	int got = SDL_WaitEventTimeout(e, timeout);
	__asm__ volatile ("" : : "r" (e) : "memory"); /* (so that the call above is not the function's last, and it stays) */
	return got;
}

static void on_event(const SDL_Event *e)
{
	int c = 0;
	if (e->type == SDL_OSSYS_MenuEventType())
	{
		char *text = e->user.data1;
		if (menu_shown == MENU_ASK)
		{
			menu_shown = MENU_WINDOW;
			answered(e->user.code, text);
			SDL_free(text);
			return;
		}
		if (menu_shown == MENU_SIGNATURE)
		{
			SDL_free(text);
			menu_shown = MENU_WINDOW;
			answered_signature(e->user.code);
			return;
		}
		if (menu_shown == MENU_BOX)
		{
			SDL_free(text);
			box_menu(e->user.code);
			return;
		}
		if (e->user.code == MENU_OPEN_PATH && text && text[0])
		{
			want(text);
			text = NULL;
		}
		if (e->user.code == MENU_QUIT)
			close_wanted = 1;
		if (e->user.code == MENU_PRINT && have_doc)
			print_document();
		if (have_doc)
			switch (e->user.code)
			{
			case MENU_SAVE: save(NULL); break;
			case MENU_SAVE_PATH:
				if (text && text[0])
					save(text);
				break;
			case MENU_HIGHLIGHT: highlight(); break;
			case MENU_UNDO: undo(0); break;
			case MENU_REDO: undo(1); break;
			case MENU_NOTE:
				if (menu_page != app.pageno || !menu_on_page)
					break;
				if (menu_annot == -2)
					menu_annot = spot_at(menu_point).annot;
				if (menu_annot >= 0)
					box_open(menu_annot, menu_point, 0);
				else
					new_note(menu_point);
				break;
			case MENU_REMOVE: edit(EDIT_REMOVE, menu_page, menu_annot, NULL, menu_point, 0); break;
			case MENU_ZOOM_IN: on_key('+', 0); break;
			case MENU_ZOOM_OUT: on_key('-', 0); break;
			case MENU_ACTUAL: on_key('z', 0); break;
			case MENU_FIT_WIDTH: on_key('W', 0); break;
			case MENU_FIT_PAGE: on_key('Z', 0); break;
			default:
				if (e->user.code >= MENU_COLOURS && e->user.code < MENU_ZOOM)
				{
					colour = e->user.code - MENU_COLOURS;
					if (menu_annot >= 0)
						edit(EDIT_COLOUR, menu_page, menu_annot, NULL, menu_point, 0);
				}
			}
		SDL_free(text);
		return;
	}
	switch (e->type)
	{
	case SDL_DROPFILE:
		want(e->drop.file);
		break;
	case SDL_QUIT:
		/* (The session is ending, and SDL has agreed to it already: nothing can be asked.) */
		closing = 1;
		break;
	case SDL_WINDOWEVENT:
		if (e->window.event == SDL_WINDOWEVENT_CLOSE)
			close_wanted = 1;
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
		else if (e->window.event == SDL_WINDOWEVENT_FOCUS_LOST)
			shift_held = 0;
		break;
	case SDL_KEYUP:
		if (e->key.keysym.sym == SDLK_LSHIFT || e->key.keysym.sym == SDLK_RSHIFT)
			shift_held = 0;
		break;
	case SDL_KEYDOWN:
	{
		SDL_Keycode k = e->key.keysym.sym;
		/* (The modifiers as the key went down: by now, with several events waiting, Ctrl may be up again.) */
		int mods = mods_of(e->key.keysym.mod);
		/* (Shift as the events have it: with several waiting, SDL's own state may already have it up again when select goes down.) */
		if (k == SDLK_LSHIFT || k == SDLK_RSHIFT)
			shift_held = 1;
		if (pw.on)
		{
			pw_key(k, mods);
			break;
		}
		if (box.tb)
		{
			box_key(k, mods);
			break;
		}
		if ((mods & 4) && k == SDLK_c)
		{
			if (have_sel && sel_text)
				SDL_SetClipboardText(sel_text);
			break;
		}
		if ((mods & 4) && have_doc && !app.issearching && (k == SDLK_h || k == SDLK_s || k == SDLK_z || k == SDLK_y))
		{
			if (k == SDLK_h)
				highlight();
			else if (k == SDLK_s)
				save(NULL);
			else
				undo(k == SDLK_y || (mods & 1));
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
		if (pw.on)
		{
			pw_type(e->text.text);
			break;
		}
		if (box.tb)
		{
			box_type(e->text.text);
			break;
		}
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
		else if (grab == GRAB_BOX && box.tb)
			box_press(1, 1);
		else if (grab != GRAB_NONE)
			page_drag();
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
			int b = 1 << e->button.button, button = e->button.button, down = e->type == SDL_MOUSEBUTTONDOWN;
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
			{
				/* (The menu button in the box is for its menu: pdfapp selects nothing under it.) */
				if (button != 1 && !in_box(mouse_x, mouse_y))
					on_mouse(mouse_x, mouse_y, button, modifiers(), down ? 1 : -1);
				else if (button == 1 && down && in_box(mouse_x, mouse_y))
				{
					grab = GRAB_BOX;
					box_press(e->button.clicks, shift_held);
				}
				else if (button == 1 && down && have_doc)
					page_press(e->button.clicks, shift_held || (modifiers() & 1));
				else if (button == 1 && !down)
					page_release();
			}
		}
		/* The menu: the middle button, or the right one let go where it went down (dragged, it selects text to copy). */
		if ((e->button.button == 2 || e->button.button == 3) && in_box(mouse_x, mouse_y) && menu_x < 0)
		{
			if (e->type == SDL_MOUSEBUTTONUP)
				show_box_menu();
		}
		else if (e->button.button == 2 && e->type == SDL_MOUSEBUTTONDOWN)
			show_menu(mouse_x, mouse_y);
		else if (e->button.button == 3 && e->type == SDL_MOUSEBUTTONDOWN)
		{
			menu_x = mouse_x;
			menu_y = mouse_y;
		}
		else if (e->button.button == 3 && menu_x >= 0)
		{
			if (abs(mouse_x - menu_x) < px(4) && abs(mouse_y - menu_y) < px(4))
				show_menu(menu_x, menu_y);
			menu_x = -1;
		}
		break;
	case SDL_MOUSEWHEEL:
	{
		int dy = e->wheel.y, dx = e->wheel.x;
		if (!(modifiers() & 5) && fz_abs(e->wheel.preciseX) < 0.5f && fz_abs(e->wheel.preciseY) < 0.5f)
		{
			fine_wheel(e->wheel.preciseX, e->wheel.preciseY);
			break;
		}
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
	if (!opening && !pw.on)
		fprintf(stderr, "error: %s\n", text);
}

/* A document opened (`again`: after a save, or for r, at the page it was at), nothing being open: 1 if it was. If not, the
   window is empty and says why; or it needs a password, which is asked for. The one tried is wiped in either case. */
static int open_doc(const char *path, int again)
{
	fz_context *ctx = app.ctx;
	char name[PATH_MAX];
	fz_strlcpy(name, path, sizeof name);
	have_doc = 0;
	pw.on = pw.tried = 0;
	opening = 1;
	fz_try(ctx)
	{
		pdfapp_open(&app, name, again);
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
		if (pw.on)
			message_until = 0;
		else
			say(6000, text);
	}
	pw_tried();
	opened();
	dirty = 1;
	return have_doc;
}

/* A file dropped on the window, or typed into Open: in place of what was shown. */
static void open_file(const char *path)
{
	char name[PATH_MAX];
	fz_strlcpy(name, path, sizeof name);
	box_close(0);
	if (have_doc)
		pdfapp_close(&app);
	app.pageno = 1;
	app.resolution = app.default_resolution;
	app.issearching = app.iscopying = app.ispanning = 0;
	app.search[0] = 0;
	app.hit_count = 0;
	have_sel = showing_page = advance_scheduled = dragging = turn_pending = 0;
	message_until = 0;
	pw.first = pw.ready = 0;
	open_doc(name, 0);
}

static void usage(void)
{
	fprintf(stderr,
		"usage: mutool view [options] [file [page]]\n"
		"\t(with no file: an empty window, to drop a file on)\n"
		"\t-p -\tpassword (without it, one a PDF needs is asked for)\n"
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

/* Text is being selected, the pointer at the window's top or bottom edge or past it (its place is given kept to the window),
   and there is more of the page that way. */
static int selecting_past(void)
{
	return grab == GRAB_TEXT && moved && have_doc && app.imgh > app.winh
		&& ((mouse_y <= px(1) && app.pany < 0) || (mouse_y >= app.winh - px(2) && app.pany > app.winh - app.imgh));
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
	/* (The window's close icon is SDL_WINDOWEVENT_CLOSE alone, which may be asked about; SDL_QUIT is the session ending.) */
	SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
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
			pw.first = 1;
			fz_try(ctx)
			{
				pdfapp_open(&app, filename, 0);
				have_doc = 1;
			}
			fz_catch(ctx)
			{
				/* (With no password the program carries on, to ask for it.) */
				if (!pw.on)
					fz_rethrow(ctx);
				fz_ignore_error(ctx);
				pdfapp_close(&app);
				SDL_SetWindowTitle(window, "PDF");
				message_until = 0;
				dirty = 1;
			}
			pw_tried();
			opened();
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
				if (selecting_past() && (timeout < 0 || timeout > 30))
					timeout = 30;
				if (turn_pending || bar_redraw)
				{
					int t = bar_redraw || SDL_TICKS_PASSED(now, turn_at) ? 0 : (int)(turn_at - now);
					if (timeout < 0 || t < timeout)
						timeout = t;
				}
			}
			got = pw.on && pw.n ? pw_wait(&e, timeout) : timeout < 0 ? SDL_WaitEvent(&e) : SDL_WaitEventTimeout(&e, timeout);
			if (got)
				do
					on_event(&e);
				while (!closing && SDL_PollEvent(&e));
			/* Closing, or opening another file, over annotations that are not saved: asked first. */
			if (close_wanted && !closing)
			{
				close_wanted = 0;
				box_close(1);
				if (changed && have_doc)
					ask(THEN_CLOSE);
				else
					closing = 1;
			}
			if (closing)
				break;
			if (wanted)
				box_close(1);
			if (wanted && changed && have_doc)
			{
				SDL_free(held);
				held = wanted;
				wanted = NULL;
				ask(THEN_OPEN);
			}
			else if (wanted)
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
			/* Another page is shown: the box's is kept as it is. */
			if (box.tb && box.page != app.pageno)
				box_close(1);
			/* Text being selected past the window's edge: the page scrolls on. */
			if (selecting_past() && SDL_TICKS_PASSED(now, scroll_at))
			{
				scroll_at = now + 30;
				app.pany = fz_clampi(app.pany + (mouse_y <= px(1) ? px(16) : -px(16)), app.winh - app.imgh, 0);
				select_between(press_at, page_point(mouse_x, mouse_y));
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
	fz_free(ctx, sel_text);
	if (ui_font)
		fz_drop_font(ctx, ui_font);
	SDL_DestroyWindow(window);
	SDL_Quit();
	fz_drop_context(ctx);
	return 0;
}
