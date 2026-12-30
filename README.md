# ossys-agpl

MuPDF and Ghostscript: a component of OSSys. It
holds MuPDF (mutool, and its viewer, /apps/Office/!PDF) and Ghostscript (gs,
ps2pdf and eps2pdf).

Licence: AGPL-3.0-or-later. NOTICE says which files are under which licence;
OSSys's own files here (the recipes, the scripts, the applications and the tests) are under AGPL-3.0-or-later, as the component is.

Optional: an image built without it simply has none of its applications. It
builds on the base.

## !PDF

`/apps/Office/!PDF` runs `mutool view`: MuPDF's viewer core (`platform/x11/pdfapp.c`, unchanged) under a front end
written for OSSys, `ports/mupdf/view.c`, with `textbox.c` for the box a note is typed in. It shows PDF, XPS, EPUB, FictionBook and comic-book files, and PostScript
through Ghostscript. A PDF can be annotated: a drag over text highlights it, and a box opens
for a comment; a double click adds a note; a click on a note, or on a highlight with a comment, opens its text; and a
note is dragged to where it should be. With Shift held a drag only selects, to copy. The menu has the same, with Undo and
Redo, Remove and five colours; on a touch screen a finger held still first and then moved highlights. Save (Ctrl-S) and Save as write the annotations into the
PDF itself, as standard annotations other readers show, by an incremental save (appended to the file as it was) where
MuPDF can make one. New annotations carry no author and no date. A PDF that needs a password asks for it, and stays encrypted when saved; a save that would break a signature is asked about first. A PDF's own JavaScript is never run: the viewer's core is compiled so that it does not turn it on. A removed annotation is no longer on its page, but an
incremental save keeps the file's earlier bytes, so its text can still be found in the file: `mutool clean -g in.pdf
out.pdf` writes a copy without them.

## How it is built

`pnpm ports`, in the base, runs the recipes `component.json` lists under
`ports`, in that order, after the base's own and those of the components this
one needs; a recipe not listed is run by another that needs it. Each recipe
sources the base's `toolchains/ports/lib.sh` (through `OSSYS_ROOT`) and names
another recipe, of this component or any other, as `port <name>`, found along
`OSSYS_PORTS_PATH`. What a recipe installs goes into the base's cache
(`.cache/ports`), as for the base's own.

The applications (`apps`, under `apps/` here, each at its place under /apps)
are packed into the image by the base's `pnpm image`, with what the recipes
stage for them.

`bundles` names the image's directories whose small files are fetched
together.

## Tests

Its own tests are in `tests/`: Vitest files (`*.test.ts`, the whole stack in
Node) and Playwright specs (`*.spec.ts`, the desktop in a browser). They import
the base's helpers only from `@ossys/test-kit` (the base's packages/test-kit),
so they are run from a base checkout, against the image as built there:

    pnpm components check ossys-agpl            # its Vitest files, and its specs in Chromium
    pnpm components check ossys-agpl --record   # the same; once they pass, `tested-with` in component.json

The base's `pnpm check` runs them when this component's files have changed,
and `pnpm check:full` always, in both browsers. The base's own tests do not
assume this component. The recipes' own tests (`ports/<name>/test/run.ts`) are
run by hand with node, as each says. `component.json`'s `tests` lists them all.

Here: `tests/pdf.spec.ts` (!PDF, MuPDF's viewer: a document opened, paged and zoomed; a PDF highlighted by dragging and given a comment and a note, the note moved, undone and redone, saved into the file; one that needs a password; a PDF's JavaScript not run); `tests/tools.test.ts` (Ghostscript with qpdf and lpr), `tests/checkpoint.test.ts` (the PDF viewer frozen and thawed); `ports/mupdf/test/run.ts`.

## Corresponding source

What an OSSys image carries from this component is built from three things, which
together are its complete corresponding source, with the scripts that control its
compilation and installation:

- each program's upstream release, which its recipe (`ports/<name>/build.sh`) names by
  URL and SHA-256 and refuses in any other form (the image's
  `/usr/share/doc/<name>/SOURCE`, or an application's `doc/SOURCE`, repeats both);
- this repository at the commit the base's `components.json` pins: the recipes, the
  patches, the files compiled with the programs, and the edits the recipes make in place;
- the base repository at the commit the image was built from: its `toolchains/` (`lib.sh`,
  `ossys-cc`, the C library's port, the scripts that pin the compilers) and the files of
  its own that recipes compile in (`packages/c` among them).

Whoever distributes binaries built from this component (an image, or a site that serves
one: a browser fetching the image's files receives copies of them) must give those who
receive them that source, under the same licence. The way that suits every licence here
is to offer it from the same place as the binaries: copies of this repository and of the
base at their commits, and a copy of each release the recipes name, since those addresses
are third parties' and may change. For programs under version 3 of the GPL, LGPL or AGPL
sent over a network, that equivalent access from the same place (or from another server
the distributor makes sure stays available) is what the licence asks (GPL-3.0 section
6(d)). For programs under version 2 of the GPL or 2.1 of the LGPL, and under version 3
only with copies on a physical medium (GPL-3.0 section 6(b)), a written offer will do
instead (GPL-2.0 section 3(b), LGPL-2.1 section 6(c)), worded for instance:

    For at least three years from the date you received this copy, <distributor> will
    give anyone who asks, for no more than the cost of making and sending it, a complete
    machine-readable copy of the corresponding source of the programs in this OSSys
    image that are under the GNU GPL, LGPL or AGPL, on a medium customarily used for
    software interchange. Write to <address>. Each program's SOURCE note in
    /usr/share/doc (or its application's doc/) names its release, the changes made to
    it and the recipe it was built with.

MuPDF and Ghostscript are under the GNU Affero General Public License, version 3. In
OSSys they run in the user's own browser, so a site that serves an image with them
conveys them, and the paragraphs above apply. Section 13 of the AGPL asks more of a
modified version that users interact with remotely over a network: anyone who runs a
modified MuPDF or Ghostscript on a server and lets others use it that way must offer
those users the corresponding source of that version, prominently, through the program
itself.

## Where it lives

Its repository is named in the base's `components.json`
(https://github.com/ossyscloud/ossys-agpl), which pins the commit the base is
built with. In a checkout of the base it sits at `components/ossys-agpl`, or
`pnpm components fetch` puts it in `.cache/components/ossys-agpl`.
