// Ghostscript (components/ossys-agpl/ports/ghostscript), with the base's qpdf and lpr, run once on the whole stack in Node.
// Moved from the base's packages/personalities/test/tools.test.ts with the split. Skipped if they are
// not built (pnpm ports).
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { beforeAll, describe, expect, it } from "vitest";
import { bootStack, FsOpenFlags, out, programs, type Stack } from "@ossys/test-kit";

const ready = ["usr/bin/less", "usr/bin/diff", "usr/bin/file", "usr/bin/top", "usr/bin/killall", "bin/xz", "bin/bzip2", "usr/bin/zip", "usr/bin/rsync", "usr/bin/wget"]
  .every((p) => existsSync(new URL(p, out)));

const BIN = ["bzip2", "bunzip2", "bzcat", "xz", "unxz", "xzcat"];
const USR_BIN = ["less", "lessecho", "diff", "cmp", "diff3", "sdiff", "patch", "clear", "tput", "tset", "which", "file", "tree", "column",
  "pgrep", "pkill", "pidof", "top", "watch", "killall", "pstree", "zip", "unzip", "zipinfo", "rsync", "wget"];
const built = (p: string) => existsSync(new URL(p, out));
// qpdf, and Ghostscript with its scripts and its resources (but the CMaps and the CJK fallback, which the test does not use).
const PDF_TOOLS = ["usr/bin/qpdf", "usr/bin/fix-qdf", "usr/bin/zlib-flate", "usr/bin/gs", "usr/bin/ps2pdf", "usr/bin/ps2pdf14", "usr/bin/ps2pdfwr",
  "usr/bin/pdf2ps", "usr/bin/eps2pdf"];
const pdfTools = PDF_TOOLS.every(built);
// lpr (programs/system/lpr.c), under its three names.
const lprWasm = new URL("system/lpr.wasm", programs);
const lpr = existsSync(lprWasm);
function ghostscriptData(): string[] {
  const dir = "usr/share/ghostscript/";
  if (!existsSync(new URL(dir, out))) return [];
  return (readdirSync(new URL(dir, out), { recursive: true, withFileTypes: true }) as import("node:fs").Dirent[])
    .filter((e) => e.isFile() && !/\/Resource\/(CMap|CIDFSubst)$/.test(e.parentPath))
    .map((e) => `${e.parentPath}/${e.name}`.slice(new URL(dir, out).pathname.length - dir.length));
}

function files(): Record<string, URL> {
  const f: Record<string, URL> = {};
  for (const name of ["bash", "sh", "grep", "sed", "awk", "tar", "gzip"]) f[`bin/${name}`] = new URL(`bin/${name}`, out);
  for (const name of readFileSync(new URL("coreutils.names", out), "utf8").split("\n").filter(Boolean)) f[`bin/${name}`] = new URL("bin/coreutils", out);
  for (const name of [...BIN, "ps"]) f[`bin/${name}`] = new URL(`bin/${name}`, out);
  for (const name of USR_BIN) f[`usr/bin/${name}`] = new URL(`usr/bin/${name}`, out);
  f["usr/share/misc/magic.mgc"] = new URL("usr/share/misc/magic.mgc", out);
  for (const p of [...PDF_TOOLS, ...ghostscriptData()]) if (existsSync(new URL(p, out))) f[p] = new URL(p, out);
  if (lpr) for (const name of ["lpr", "lp", "lpstat"]) f[`bin/${name}`] = lprWasm;
  return f;
}

let s: Stack;

beforeAll(async () => {
  if (!ready) return;
  s = await bootStack(files(), {}, { mounts: "/=memfs /dev=devfs /proc=procfs" });
}, 120_000);

/** Runs a script with bash from the Supervisor and returns what it printed. */
async function bash(script: string, on: Stack = s, timeout = 60_000): Promise<string> {
  const f = await on.root.openAtAsync("tmp/script.sh", FsOpenFlags.write | FsOpenFlags.create | FsOpenFlags.truncate, 0o644);
  if (!f.ok) throw new Error(f.error);
  await f.value.writeAsync(new TextEncoder().encode(`cd /tmp\n${script}\n`));
  await f.value.dropAsync();
  return on.run("/bin/bash /tmp/script.sh", timeout);
}

describe.skipIf(!ready)("the everyday tools", () => {
  it.skipIf(!pdfTools)("qpdf merges, splits, rotates, encrypts, decrypts, linearises and decodes JPEG, spoilt or not; Ghostscript makes PostScript and EPS a PDF, a PDF a PNG, text and PostScript", async () => {
    expect(await bash([
      // A page of PostScript and an EPS picture.
      "printf '%%!PS\\n/Times-Roman findfont 24 scalefont setfont 72 700 moveto (Hello PostScript) show\\n1 0 0 setrgbcolor 100 100 moveto 300 300 lineto 5 setlinewidth stroke showpage\\n' > a.ps",
      "printf '%%!PS-Adobe-3.0 EPSF-3.0\\n%%%%BoundingBox: 0 0 200 100\\n0 0 1 setrgbcolor 10 10 180 80 rectfill showpage\\n' > b.eps",
      "ps2pdf a.ps && eps2pdf b.eps && qpdf --qdf b.pdf - | grep -a -A5 /MediaBox | tr -s ' \\n' ' '; echo",
      "gs -q -dSAFER -dBATCH -dNOPAUSE -sDEVICE=png16m -r50 -sOutputFile=a.png a.ps && file a.png | tr -s ' '",
      "gs -q -dSAFER -dBATCH -dNOPAUSE -sDEVICE=txtwrite -sOutputFile=- a.pdf | tr -dc 'A-Za-z \\n' | tr -s ' '; pdf2ps a.pdf back.ps && head -1 back.ps",
      // qpdf on what Ghostscript made: a merge, a split, a rotation, encryption both ways and linearisation.
      "qpdf --empty --pages a.pdf b.pdf a.pdf -- m.pdf && qpdf --show-npages m.pdf; qpdf m.pdf --split-pages=2 p-%d.pdf && ls -1 p-*",
      "qpdf --rotate=+90:1 m.pdf r.pdf && qpdf --qdf r.pdf - | grep -a -c '/Rotate 90'",
      "qpdf --encrypt --user-password=u --owner-password=o --bits=256 -- m.pdf e.pdf && qpdf --show-npages e.pdf 2>&1; echo status=$?",
      "qpdf --password=u --decrypt e.pdf d.pdf && qpdf --show-npages d.pdf; qpdf --linearize m.pdf l.pdf && qpdf --check-linearization l.pdf",
      "qpdf --qdf a.pdf q.pdf && fix-qdf q.pdf > q2.pdf && echo fixed; echo hello | zlib-flate -compress | zlib-flate -uncompress",
      // A JPEG in a PDF (Ghostscript's DCTEncode): qpdf decodes it (libjpeg), and reports one it has spoilt (libjpeg's
      // error, a longjmp out of it, then a C++ exception), and goes on.
      "{ printf '%%!PS\\n200 200 scale 64 64 8 [64 0 0 64 0 0] {currentfile 192 string readhexstring pop} false 3 colorimage\\n'",
      "  awk 'BEGIN { for (i = 0; i < 4096; i++) printf \"%02x%02x%02x\", i % 256, i * 7 % 256, i * 13 % 256 }'; printf '\\nshowpage\\n'; } > i.ps",
      "gs -q -dBATCH -dNOPAUSE -sDEVICE=pdfwrite -dAutoFilterColorImages=false -dColorImageFilter=/DCTEncode -sOutputFile=i.pdf i.ps && qpdf --object-streams=disable i.pdf j.pdf",
      "qpdf --decode-level=all j.pdf k.pdf && echo decoded; at=$(grep -abo 'DCTDecode\\|stream' j.pdf | grep -A1 DCTDecode | sed -n 2p | cut -d: -f1)",
      "dd if=/dev/zero of=j.pdf bs=1 seek=$((at + 9)) count=200 conv=notrunc 2>/dev/null; qpdf --decode-level=all j.pdf l.pdf 2>&1 | grep -c 'JPEG data is corrupt'; echo status=${PIPESTATUS[0]}",
    ].join("\n"))).toBe(" /MediaBox [ 0 0 200 100 ] \na.png: PNG image data, 425 x 550, 8-bit/color RGB, non-interlaced\n Hello PostScript\n%!PS-Adobe-3.0\n"
      + "3\np-1-2.pdf\np-3-3.pdf\n1\nqpdf: e.pdf: invalid password\nstatus=2\n3\nl.pdf: no linearization errors\nfixed\nhello\ndecoded\n1\nstatus=3\n");
  }, 120_000);

  it.skipIf(!pdfTools || !lpr)("lpr and lp hand a PDF of text, PostScript or a PDF to /host/print; lpstat names no printer without a desktop", async () => {
    // (Here /host/print is a plain directory: in the browser HostFS has it, and the page prints what is closed there.)
    expect(await bash([
      "mkdir -p /host/print && printf 'Hello printer\\n\\tTabbed caf\\303\\251\\n\\fSecond page\\n' > note.txt && lpr note.txt && ls /host/print",
      "qpdf --check /host/print/note.txt.pdf | grep -c 'No syntax or stream encoding errors'; qpdf --show-npages /host/print/note.txt.pdf",
      // (The é is Latin-1 in the PDF, UTF-8 again in Ghostscript's text.)
      "gs -q -dSAFER -dBATCH -dNOPAUSE -sDEVICE=txtwrite -sOutputFile=- /host/print/note.txt.pdf | tr -d '\\r' | sed 's/^ *//; s/ *$//' > got.txt; grep -c \"caf$(printf '\\303\\251')\" got.txt; tr -cd 'A-Za-z \\n' < got.txt",
      "printf '%%!PS\\n/Times-Roman findfont 24 scalefont setfont 72 700 moveto (From PostScript) show showpage\\n' | lp -s -t 'A job' && head -c 5 '/host/print/A job.pdf'; echo",
      "ls /host/print | sort; printf '\\000\\001' > bin.dat; lpr bin.dat; echo status=$?",
      "lpstat -d; echo status=$?",
    ].join("\n"))).toBe("note.txt.pdf\n1\n2\n1\nHello printer\nTabbed caf\nSecond page\n%PDF-\nA job.pdf\nnote.txt.pdf\n"
      + "lpr: bin.dat: not a PDF, PostScript or text file\nstatus=1\nno system default destination\nstatus=1\n");
  }, 120_000);
});
