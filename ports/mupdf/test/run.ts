// MuPDF's mutool (components/ossys-agpl/ports/mupdf), inside OSSys on the whole stack in Node: it makes a small
// two-page PDF itself (`mutool create`, from content streams written here), reads it back (`info`),
// draws page 1 to a PNG and a PPM (`draw`, at 72 dpi: 200 by 100, with the red square where it was put)
// and takes its text out (`convert`). And a file that is not a PDF fails cleanly: MuPDF's errors are
// setjmp and longjmp, here WebAssembly exceptions (ossys-cc -ossys-sjlj: toolchains/musl/dl/sjlj.c), thrown and caught. Run the recipe first. In the build environment:
//
//   node components/ossys-agpl/ports/mupdf/test/run.ts
import { readFileSync } from "node:fs";
import { inflateSync } from "node:zlib";
import { boot, install, root } from "@ossys/test-kit";

const mutool = new URL(".cache/ports/out/usr/bin/mutool", root);
const s = await boot();
await s.root.createDirAtAsync("data", 0o755);
await install(s, "bin/mutool", readFileSync(mutool));
await install(s, "data/one.txt", new TextEncoder().encode(
  "%%MediaBox 0 0 200 100\n%%Font Helv Helvetica\n1 0 0 rg 10 10 50 30 re f\n0 g BT /Helv 12 Tf 70 40 Td (Hello OSSys) Tj ET\n"), 0o644);
await install(s, "data/two.txt", new TextEncoder().encode("%%MediaBox 0 0 200 100\n%%Font Helv Helvetica\nBT /Helv 12 Tf 10 50 Td (Page two) Tj ET\n"), 0o644);

async function readBack(path: string): Promise<Buffer> {
  const f = await s.root.openAtAsync(path, 1 /* read */, 0);
  if (!f.ok) return Buffer.alloc(0);
  const chunks: Uint8Array[] = [];
  for (;;) { const r = await f.value.readAsync(1 << 20); if (!r.ok || r.value.length === 0) break; chunks.push(r.value); }
  await f.value.dropAsync();
  return Buffer.concat(chunks);
}
const problems: string[] = [];
async function step(line: string, fails = false, timeoutMs = 120_000): Promise<string> {
  const t0 = performance.now();
  const out = (await s.run(line, timeoutMs)).replaceAll("\r\n", "\n");
  console.log(`$ ${line}  (${Math.round(performance.now() - t0)} ms)\n${out.trimEnd().split("\n").map((l) => `  | ${l}`).join("\n")}`);
  const code = /Return code (-?\d+)\s*$/.exec(out);
  if ((code?.[1] ?? "0") !== (fails ? "1" : "0")) problems.push(`${line}: exit ${code?.[1] ?? 0}`);
  return out;
}

await step("/bin/mutool create -o /data/t.pdf /data/one.txt /data/two.txt");
if (!/Pages: 2/.test(await step("/bin/mutool info /data/t.pdf"))) problems.push("info does not say two pages");
await step("/bin/mutool draw -r 72 -o /data/one.png /data/t.pdf 1");
const png = await readBack("data/one.png");
if (png.subarray(1, 4).toString() !== "PNG") problems.push("no PNG was written");
else {
  const [w, h] = [png.readUInt32BE(16), png.readUInt32BE(20)];
  if (w !== 200 || h !== 100) problems.push(`the PNG is ${w} by ${h}, not 200 by 100`);
  // (Its pixels, unfiltered, are checked through the PPM below; here only that the picture inflates whole.)
  let idat = Buffer.alloc(0);
  for (let at = 8; at < png.length;) {
    const len = png.readUInt32BE(at), type = png.subarray(at + 4, at + 8).toString();
    if (type === "IDAT") idat = Buffer.concat([idat, png.subarray(at + 8, at + 8 + len)]);
    at += 12 + len;
  }
  const bytes = inflateSync(idat).length;
  if (bytes !== h * (1 + w * 3)) problems.push(`the PNG holds ${bytes} bytes of pixels`);
}
await step("/bin/mutool draw -r 72 -o /data/one.ppm /data/t.pdf 1");
const ppm = await readBack("data/one.ppm");
const head = /^P6\s+(\d+)\s+(\d+)\s+255\s/.exec(ppm.subarray(0, 32).toString("latin1"));
if (!head) problems.push("no PPM was written");
else {
  const at = (x: number, y: number) => [...ppm.subarray(head[0].length + (y * 200 + x) * 3, head[0].length + (y * 200 + x) * 3 + 3)].join(",");
  // The square: x 10 to 60, y (from the top) 60 to 90. Outside it, white; the text dark somewhere right of it.
  if (at(30, 75) !== "255,0,0") problems.push(`inside the square is ${at(30, 75)}`);
  if (at(150, 10) !== "255,255,255") problems.push(`the corner is ${at(150, 10)}`);
  let dark = 0;
  for (let y = 45; y < 65; y++) for (let x = 70; x < 150; x++) if (Number(at(x, y).split(",")[0]) < 128) dark++;
  if (dark < 40) problems.push(`only ${dark} dark pixels of text`);
}
await step("/bin/mutool convert -o /data/t.txt /data/t.pdf");
const text = (await readBack("data/t.txt")).toString();
if (!text.includes("Hello OSSys") || !text.includes("Page two")) problems.push(`the text is ${JSON.stringify(text)}`);

// (Broken: MuPDF tries to repair it, throwing and catching on the way, then gives up.)
await install(s, "data/bad.pdf", new TextEncoder().encode("%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >>\nnot really a PDF\n"), 0o644);
const bad = await step("/bin/mutool draw -o /data/x.png /data/bad.pdf", true);
if (!/error/.test(bad) || /RuntimeError|unreachable/.test(bad)) problems.push("a broken PDF did not fail as an error");

console.log(problems.length ? `FAIL mupdf: ${problems.join("; ")}` : "pass mupdf");
process.exit(problems.length ? 1 : 0);
