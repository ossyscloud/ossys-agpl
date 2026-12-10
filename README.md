# ossys-agpl

MuPDF and Ghostscript: a component of OSSys. It
holds MuPDF (mutool, and its viewer, /apps/Office/!PDF) and Ghostscript (gs,
ps2pdf and eps2pdf).

Licence: AGPL-3.0-or-later. NOTICE says which files are under which licence;
OSSys's own files here (the recipes, the scripts, the applications and the tests) are under AGPL-3.0-or-later, as the component is.

Optional: an image built without it simply has none of its applications. It
builds on the base.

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

Here: `tests/pdf.spec.ts` (!PDF, MuPDF's viewer); `tests/tools.test.ts` (Ghostscript with qpdf and lpr), `tests/checkpoint.test.ts` (the PDF viewer frozen and thawed); `ports/mupdf/test/run.ts`.

## Where it lives

Its repository is named in the base's `components.json`
(https://github.com/ossyscloud/ossys-agpl), which pins the commit the base is
built with. In a checkout of the base it sits at `components/ossys-agpl`, or
`pnpm components fetch` puts it in `.cache/components/ossys-agpl`.
