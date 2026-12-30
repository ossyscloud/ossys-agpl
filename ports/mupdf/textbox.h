/*
 * A box of text to type in, drawn with MuPDF's own fonts: what view.c opens over a page for a note's
 * text. It knows of no window: it is told keys, typed text and presses, and draws into a pixmap.
 * Written for OSSys; compiled into mutool, which as a whole is AGPL-3.0-or-later, MuPDF's licence.
 *
 * Lines wrap; right-to-left text is put in its order (MuPDF's bidirectional algorithm), and its
 * letters are drawn one by one, so Arabic's are not joined. The clipboard is SDL's (the desktop's).
 * One step of what was typed can be taken back, and put back.
 */
#ifndef OSSYS_TEXTBOX_H
#define OSSYS_TEXTBOX_H

#include "mupdf/fitz.h"

typedef struct textbox textbox;

/* The most characters it holds. */
#define TEXTBOX_MOST 20000

/* `font` (borrowed) is what letters are drawn in where it has them. Text over the limit is cut, and *cut set. */
textbox *tb_new(fz_context *ctx, fz_font *font, const char *utf8, int fixed, int *cut);
void tb_drop(fz_context *ctx, textbox *tb);
/* The text now, the caller's to fz_free. */
char *tb_text(fz_context *ctx, textbox *tb);
/* Set out in lines no wider than `width`, `size` high in pixels; how many lines there are. */
int tb_layout(fz_context *ctx, textbox *tb, float width, float size);
/* A key (SDL's code; `mods` 1 Shift, 4 Ctrl). */
void tb_key(fz_context *ctx, textbox *tb, int key, int mods);
/* Text typed or pasted, in place of what is selected. */
void tb_insert(fz_context *ctx, textbox *tb, const char *utf8);
/* A press at x, y from the text's top left (`clicks` 2 takes the word, `extend` selects to there), and scrolling by lines. */
void tb_press(textbox *tb, float x, float y, int clicks, int extend);
void tb_scroll(textbox *tb, int lines);
/* The lines that fit in `area`, drawn. */
void tb_draw(fz_context *ctx, textbox *tb, fz_pixmap *to, fz_irect area);

/* A rectangle of an RGB pixmap filled. */
void tb_fill(fz_context *ctx, fz_pixmap *to, fz_irect r, int rgb);

#endif
