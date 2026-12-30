#!/usr/bin/env bash
# MuPDF 1.28.7 (Artifex; AGPL-3.0-or-later: COPYING), the PDF, XPS, EPUB and comic book viewer and
# toolkit: /usr/bin/mutool, one program with its command-line tools (`mutool draw`, `convert`, `info`,
# `show`, `clean`, `merge`, `run`...) and the viewer, `mutool view`, which /apps/Office/!PDF runs.
#
# A separate program, shipped with its licence and those of the libraries and fonts built into it in
# /usr/share/doc/mupdf, with SOURCE there saying exactly what it was built from (the release's source
# tarball, by URL and SHA-256, and our changes, of which copies are put beside it): the AGPL asks that
# whoever is given the program can have its source. Nothing of it is linked or copied into OSSys's own code.
#
# The viewer: MuPDF's X11 viewer is two layers, its viewer core (platform/x11/pdfapp.c, portable,
# drawing into a pixmap and calling win* functions for the window system) and x11_main.c. Here the
# core is built unchanged under our own front end, view.c (written for OSSys), which draws with SDL 2
# (toolchains/ports/sdl2: a pixel surface in a desktop window and raw input; no X server, and the
# window opens with its first frame). MuPDF has no SDL viewer of its own, and its other viewer,
# mupdf-gl, needs OpenGL. patches/mutool-view.patch adds `view` to mutool's commands, so the library
# and its fonts (most of the program's size) are in one program, not two.
#
# Built with MuPDF's own Makefile (OS is not one it knows, so it takes its generic Unix path; with
# PKG_CONFIG false it finds no system libraries and builds every library from its own thirdparty/:
# FreeType, HarfBuzz (C++, ossys-c++ without exceptions), jbig2dec, libjpeg, OpenJPEG, zlib, lcms2mt,
# MuJS, Gumbo, Brotli, cmark-gfm, extract). Threads (-pthread), as SDL has them, so everything is the
# threaded flavour; mutool's -T (rendering in threads) works. No libcrypto (no signatures), no
# Tesseract, no barcodes, no curl. Fonts: TOFU_CJK_EXT leaves out the per-language Source Han Serif
# fonts and DroidSansFallbackFull (30 MB); CJK text without embedded fonts is drawn with
# DroidSansFallback, every other script with the Noto fonts, as MuPDF does by default.
#
# setjmp and longjmp (MuPDF's fz_try, fz_throw and fz_catch; FreeType's and MuJS's own) are WebAssembly
# exceptions, not OSSys's Asyncify ones: ossys-cc's -ossys-sjlj (toolchains/musl/dl/sjlj.c says how),
# which also links without Asyncify: with it, every page took three to four times as long to draw. So it
# cannot fork, and never does. -DHAVE_SIGSETJMP=0: MuPDF would use sigsetjmp, which LLVM does not lower.
#
# The viewer's waits can be frozen for a suspended session: mutool is linked keeping its
# function names (build/ossys/mutool in the source directory), and packages/cli/src/freeze-build.ts makes the
# installed one with the wait-path list mutool.freeze beside this file (ossys-cc gives no list to a program with
# threads or -ossys-sjlj). The list is recorded again with packages/cli/src/freeze-list.ts on build/ossys/mutool, as
# its header says; that needs no rebuild of the port.
source "${OSSYS_ROOT:?the base checkout: pnpm ports sets it}/toolchains/ports/lib.sh"
here="$(port mupdf)"
"$(port sdl2)/build.sh"
OSSYS_PORT_THREADS=1 "$(port libcxx)/build.sh"

version=1.28.7
sha=4052527c5064dc15033f8c2d842665afd409be520c9f52945ef703e5dec9d3ea
url="https://mupdf.com/downloads/archive/mupdf-$version-source.tar.gz"
dev="$ports/dev-threads"
sjlj_c="$repo/toolchains/musl/dl/sjlj.c"
linked="$ports/mupdf-$version-source/build/ossys/mutool"
finish() { node "$repo/packages/cli/src/freeze-build.ts" "$linked" "$here/mutool.freeze" "$out/usr/bin/mutool"; }
up_to_date mupdf "$repo/.cache/sysroot-threads/.built-from" "$here/view.c" "$here"/textbox.[ch] "$sjlj_c" "$here"/patches/*.patch "$dev/lib/libSDL2.a" \
  && [ -f "$out/usr/bin/mutool" ] && [ -f "$linked" ] && { finish; exit 0; }

src="$(fetch "$url" "$sha")"
cd "$src"
for f in "$here"/patches/*.patch; do patch -p1 -s < "$f"; done

sjlj=(-ossys-sjlj -DHAVE_SIGSETJMP=0)
flags=(OS=ossys build=release OUT=build/ossys HAVE_X11=no HAVE_GLUT=no HAVE_OBJCOPY=no HAVE_LIBCRYPTO=no
  "CC=$CC -pthread ${sjlj[*]}" "CXX=$repo/toolchains/musl/ossys-c++ -pthread" "AR=$AR" "XCFLAGS=-DTOFU_CJK_EXT -DOSSYS_VIEW")
tools=(mutool muconvert mudraw murun mutrace mugrep mubar cmapdump)
objects=()
for t in "${tools[@]}"; do objects+=("build/ossys/source/tools/$t.o"); done
for f in source/tools/pdf*.c; do objects+=("build/ossys/${f%.c}.o"); done
quietly "$src/make.log" nice make -j"${MUPDF_JOBS:-8}" "${flags[@]}" libs libmupdf-threads build/ossys/libmupdf-pkcs7.a "${objects[@]}"
# The viewer's core, unchanged but for two names: where it turns a PDF's own JavaScript on (pdf_enable_js, which runs
# the document's scripts as it opens) it calls view.c's muview_no_js, which does nothing. A PDF is untrusted input, and
# the viewer has no forms for scripts to work on. (The library keeps the function: `mutool run` has it.)
# And one more: whether a document needs a password it asks of view.c's muview_needs_password, which has a document opened
# again after a save read with the key it was read with, so that no password is kept for it.
flags[${#flags[@]}-1]+=" -Dpdf_enable_js=muview_no_js -Dfz_needs_password=muview_needs_password"
quietly "$src/make-pdfapp.log" nice make "${flags[@]}" build/ossys/platform/x11/pdfapp.o
objects+=(build/ossys/platform/x11/pdfapp.o)

# The viewer's front end, with MuPDF's own flags for a release build, and setjmp's.
for f in view textbox; do
  nice "$CC" -pthread "${sjlj[@]}" -O2 -DNDEBUG -DHAVE_PTHREAD -Wall -Werror -Iinclude -Iplatform/x11 -I"$dev/include/SDL2" \
    -c "$here/$f.c" -o "build/ossys/$f.o"
done
# (ossys-cc refuses the link if a setjmp of the C library's is left, or anything forks. Its names are kept, for finish.)
quietly "$src/link.log" nice "$CC" -pthread -ossys-sjlj -Wl,--gc-sections -o build/ossys/mutool \
  "${objects[@]}" build/ossys/view.o build/ossys/textbox.o build/ossys/libmupdf.a build/ossys/libmupdf-third.a build/ossys/libmupdf-threads.a build/ossys/libmupdf-pkcs7.a \
  -L"$dev/lib" -lSDL2 -lm

doc="$out/usr/share/doc/mupdf"
rm -rf "$doc" && mkdir -p "$out/usr/bin" "$doc/ossys" "$doc/thirdparty" "$doc/fonts"
finish
install -m 644 -t "$doc" COPYING README CHANGES
install -m 644 -t "$doc/ossys" "$here/view.c" "$here"/textbox.[ch] "$sjlj_c" "$here"/patches/*.patch
for d in brotli cmark-gfm extract freetype gumbo-parser harfbuzz jbig2dec lcms2 libjpeg mujs openjpeg zlib; do
  mkdir -p "$doc/thirdparty/$d"
  for f in LICENSE LICENSE.TXT COPYING docs/FTL.TXT; do [ -f "thirdparty/$d/$f" ] && install -m 644 "thirdparty/$d/$f" "$doc/thirdparty/$d/"; done
  [ "$d" = libjpeg ] && install -m 644 thirdparty/libjpeg/README "$doc/thirdparty/libjpeg/README"
done
for d in droid noto sil urw; do
  mkdir -p "$doc/fonts/$d"
  for f in NOTICE COPYING OFL.txt; do [ -f "resources/fonts/$d/$f" ] && install -m 644 "resources/fonts/$d/$f" "$doc/fonts/$d/"; done
done
cat > "$doc/SOURCE" <<EOT
MuPDF $version, as built for OSSys: /usr/bin/mutool (its tools, and the viewer, \`mutool view\`).

MuPDF is free software under the GNU Affero General Public License, version 3 or later (COPYING
here). You may have the complete source of this program:

  MuPDF's release:  $url
                    SHA-256 $sha
  OSSys's changes:  ossys/mutool-view.patch (applied with patch -p1), which adds the command
                    \`view\` to mutool; ossys/view.c, the viewer's front end, with textbox.c and
                    textbox.h, the box a note is typed in (SDL 2; the viewer's
                    core, platform/x11/pdfapp.c, is compiled with -Dpdf_enable_js=muview_no_js,
                    so that it runs no JavaScript of a document's, and with
                    -Dfz_needs_password=muview_needs_password), and
                    ossys/sjlj.c, setjmp and longjmp on WebAssembly exceptions, compiled and
                    linked into it. All are copied here, and are in OSSys's source tree:
                    components/ossys-agpl/ports/mupdf, with the recipe that builds the program (build.sh),
                    and sjlj.c in toolchains/musl/dl.
  SDL 2:            linked in; its source and our video driver are OSSys's toolchains/ports/sdl2
                    (zlib licence).

Built with MuPDF's own Makefile, release build, threads, with -DTOFU_CJK_EXT -DHAVE_SIGSETJMP=0
and clang's -mllvm -wasm-enable-sjlj (ossys-cc -ossys-sjlj); the libraries and
fonts built in come from the release's own thirdparty/ and resources/fonts/ (their licences are in
thirdparty/ and fonts/ here). After linking, OSSys's packages/cli/src/freeze-build.ts rewrote the program
with the wait-path list mutool.freeze beside the recipe (Binaryen's Asyncify on the functions listed, which
changes how the program can be paused, not what it does). The recipe, the list and OSSys's other build
scripts are in /usr/share/doc/ossys-source/ossys-ports.tar.xz.
EOT
mark_built mupdf
echo "port: mupdf $version -> $out/usr/bin/mutool ($(( $(stat -c %s "$out/usr/bin/mutool") / 1024 )) KiB)"
