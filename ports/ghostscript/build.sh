#!/usr/bin/env bash
# Ghostscript 10.08.0 (Artifex; AGPL-3.0-or-later: LICENSE, doc/COPYING), the PostScript and PDF interpreter:
# /usr/bin/gs, and its scripts ps2pdf (with ps2pdf12, 13, 14 and ps2pdfwr), pdf2ps, ps2ps2, eps2eps and ps2ascii
# in /usr/bin, run by /bin/sh as they are, and eps2pdf, a script of ours (an EPS to a PDF the size of its
# picture, which Ghostscript has no script for).
#
# A separate program, shipped with its licence and those of the libraries and fonts built into it in
# /usr/share/doc/ghostscript, with SOURCE there saying exactly what it was built from: the AGPL asks that whoever
# is given the program can have its source. Nothing of it is linked or copied into OSSys's own code.
#
# Its file devices only, no display: pdfwrite, ps2write, eps2write, txtwrite and bbox (the high-level ones), the
# PNG ones (png16m, png16malpha, pngalpha, pnggray, png256, pngmono) and the JPEG ones (jpeg, jpeggray). No X,
# GTK, CUPS, IJS, libpaper, libidn, fontconfig, Tesseract, TIFF or docxwrite (Extract). Its resources (the
# PostScript init files, the URW base 35 fonts, CMaps, the CJK fallback, ICC profiles) are files in
# /usr/share/ghostscript/10.08.0, where it looks (its compiled-in search path), not compiled into the program as
# its %rom% file system (Ghostscript's default): so the program is 9.5 MiB (2.5 served), not 18 (10.7 served),
# and each font or CMap is fetched only when a document uses one (Resource/Init and iccprofiles, which every run reads, are bundles of the
# image: packages/image/src/cli.ts). Libraries from its own tree: FreeType, libjpeg, libpng, zlib, lcms2mt,
# OpenJPEG, jbig2dec and Brotli.
#
# Cross-built by its own configure and Makefile: the tools it runs while building (genconf, echogs, mkromfs...)
# are made for the build machine with gcc (CCAUX), and when cross-building configure works out arch.h from
# compiler checks in place of running genarch (checked against genarch built with ossys-cc and run in OSSys,
# 5 Dec 2026: the same values). Unthreaded (--disable-threading: no multithreaded rendering).
#
# setjmp and longjmp (libjpeg's and libpng's error handlers, the TrueType interpreter) are WebAssembly exceptions:
# ossys-cc's -ossys-sjlj, with no Asyncify; Ghostscript never forks (its %pipe% device uses popen, which the
# kernel starts by posix_spawn), and ossys-cc refuses the link if it did.
#
# gs at its GS> prompt can be frozen at its wait for a suspended session: it is linked keeping
# its function names (bin/gs in the source directory), and packages/cli/src/freeze-build.ts makes the installed one
# with the wait-path list gs.freeze beside this file (Asyncify on those functions only). The list is recorded again
# with packages/cli/src/freeze-list.ts, as its header says.
# The list is switched off for now (9 Dec 2026): it is kept as gs.freeze.off, and with no gs.freeze freeze-build.ts
# installs gs as before, without a list (its cost in use is not yet weighed; rename it to put it back).
source "${OSSYS_ROOT:?the base checkout: pnpm ports sets it}/toolchains/ports/lib.sh"
here="$(port ghostscript)"

version=10.08.0
sha=c20492bc8ebb96c87fa2e52a0926e1cda8cde95d66145e018ac713fed5da38cf
url="https://github.com/ArtifexSoftware/ghostpdl-downloads/releases/download/gs10080/ghostscript-$version.tar.xz"
linked="$ports/ghostscript-$version/bin/gs"
finish() { mkdir -p "$out/usr/bin"; node "$repo/packages/cli/src/freeze-build.ts" "$linked" "$here/gs.freeze" "$out/usr/bin/gs"; }
up_to_date ghostscript "$here/eps2pdf" && [ -x "$out/usr/bin/gs" ] && [ -f "$linked" ] && { finish; exit 0; }

src="$(fetch "$url" "$sha")"
cd "$src"
# No docxwrite: configure builds Extract (and the device) whenever its directory is there.
rm -rf extract tesseract leptonica

export OSSYS_CC_SJLJ=1
drivers=pdfwrite,ps2write,eps2write,txtwrite,bbox,png16m,png16malpha,pngalpha,pnggray,png256,pngmono,jpeg,jpeggray
quietly configure.log ./configure "${host_args[@]}" --prefix=/usr CCAUX=gcc CFLAGS="-O2" \
  --without-x --disable-gtk --disable-cups --disable-dbus --disable-fontconfig --disable-threading --disable-contrib \
  --without-libidn --without-libpaper --without-tesseract --without-ijs --without-libtiff --without-pdftoraster \
  --without-urf --without-so --without-cal --with-libiconv=no --disable-hidden-visibility --disable-compile-inits --with-drivers="$drivers"
grep -q '^COMPILE_INITS=0' Makefile || { echo "port: ghostscript: the init files would be compiled in" >&2; exit 1; }
# (The aux tools are built by gcc for the build machine; everything else by ossys-cc.)
quietly build.log nice make -j"${GS_JOBS:-6}" gs

mkdir -p "$out/usr/bin"
finish
for s in ps2pdf ps2pdf12 ps2pdf13 ps2pdf14 ps2pdfwr pdf2ps ps2ps2 eps2eps ps2ascii; do
  install -m 755 "lib/$s" "$out/usr/bin/$s"
done
install -m 755 "$here/eps2pdf" "$out/usr/bin/eps2pdf"
# Its resources, as its own install puts them (without the documentation and manual pages), less the scripts for
# other systems and the printer set-ups in lib.
data="$out/usr/share/ghostscript"
rm -rf "$data" stage && mkdir -p stage
quietly install-data.log make DESTDIR="$src/stage" install-libdata install-resdata0 install-iccdata0
cp -r stage/usr/share/ghostscript "$data"
find "$data/$version/lib" -type f \( -name '*.bat' -o -name '*.cmd' -o -name '*.upp' -o -name '*.rpd' -o -name '*.ppd' \
  -o -name '*.xbm' -o -name '*.xpm' -o -name '*.plist' -o -name '*.inf' -o -name '*.cat' \) -delete
[ -f "$data/$version/Resource/Init/gs_init.ps" ] && [ -f "$data/$version/Resource/Font/NimbusSans-Regular" ] && [ -f "$data/$version/iccprofiles/default_rgb.icc" ] \
  || { echo "port: ghostscript: its resources were not installed where it looks" >&2; exit 1; }

doc="$out/usr/share/doc/ghostscript"
rm -rf "$doc" && mkdir -p "$doc/ossys" "$doc/thirdparty"
install -m 644 -t "$doc" LICENSE doc/COPYING DroidSansFallback.NOTICE
install -m 644 -t "$doc/ossys" "$here/build.sh" "$here/eps2pdf"
[ -f "$here/gs.freeze" ] && install -m 644 -t "$doc/ossys" "$here/gs.freeze"
for d in freetype jpeg libpng zlib lcms2mt openjpeg jbig2dec brotli; do
  mkdir -p "$doc/thirdparty/$d"
  for f in LICENSE LICENSE.txt LICENSE.TXT COPYING README docs/FTL.TXT docs/LICENSE.TXT; do
    [ -f "$d/$f" ] && install -m 644 "$d/$f" "$doc/thirdparty/$d/$(basename "$f")"
  done
done
listed=""
[ -f "$here/gs.freeze" ] && listed=", then given Asyncify on the functions ossys/gs.freeze names
                          by OSSys's packages/cli/src/freeze-build.ts (Binaryen)"
cat > "$doc/SOURCE" <<EOT
Ghostscript $version, as built for OSSys: /usr/bin/gs, and its scripts ps2pdf, ps2pdf12, ps2pdf13, ps2pdf14,
ps2pdfwr, pdf2ps, ps2ps2, eps2eps and ps2ascii, unchanged; /usr/bin/eps2pdf is OSSys's own.

Ghostscript is free software under the GNU Affero General Public License, version 3 or later (COPYING here;
LICENSE says what else applies). You may have the complete source of this program:

  Ghostscript's release:  $url
                          SHA-256 $sha
  OSSys's changes:        none to the source. It is built by ossys/build.sh (OSSys's
                          components/ossys-agpl/ports/ghostscript/build.sh, copied here), which removes the release's
                          extract, tesseract and leptonica directories (left out) and configures it with
                          the options written there (the resources not compiled in), compiled by OSSys's
                          ossys-cc (clang for WebAssembly) with -ossys-sjlj$listed. ossys/eps2pdf is a
                          script of OSSys's own.

The libraries and fonts built in come from the release's own tree (their licences are in thirdparty/ here;
the fonts are the URW base 35, AGPL-3.0 with the font exception, as LICENSE says, and DroidSansFallback,
Apache-2.0, DroidSansFallback.NOTICE).
EOT
mark_built ghostscript
echo "port: ghostscript $version -> $out/usr/bin/gs ($(( $(stat -c %s "$out/usr/bin/gs") / 1024 )) KiB), resources $(du -sk "$data" | cut -f1) KiB"
