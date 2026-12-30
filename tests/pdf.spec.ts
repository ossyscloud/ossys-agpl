// MuPDF's viewer, !PDF, on the desktop. Moved from the base's tests/e2e/sdl.spec.ts with the split.
import { expect, test } from "@playwright/test";
import { boot, item, openTerminal, sh, viewer } from "@ossys/test-kit/e2e";

// MuPDF (components/ossys-agpl/ports/mupdf), the viewer of /apps/Office/!PDF, which claims .pdf: a PDF made by `mutool create` in a
// Terminal, double-clicked in the /home viewer, opens a window with its first page drawn (300 by 200 points at 96 dpi:
// 400 by 267, the red square where it was put, with the scroll bar's 14 beside it); the bar's thumb dragged to the bottom turns to the last page and
// to the top back to the first; Page Down turns the page; the window made larger, the page is drawn to its width less the bar; and + zooms in, as the title says.
test("a PDF double-clicked opens in MuPDF's viewer: its page, then the next page and a zoom", async ({ page }) => {
  test.setTimeout(240_000);
  await boot(page);
  const term = await openTerminal(page);
  await sh(page, term, "printf '%%%%MediaBox 0 0 300 200\\n%%%%Font Helv Helvetica\\n1 0 0 rg 20 20 100 60 re f\\nBT /Helv 24 Tf 20 140 Td (OSSys) Tj ET\\n' > /tmp/p.txt");
  await sh(page, term, "mutool create -o /home/doc.pdf /tmp/p.txt /tmp/p.txt");
  await sh(page, term, "printf '%%!PS-Adobe-3.0 EPSF-3.0\\n%%%%BoundingBox: 0 0 200 100\\n0 0 1 setrgbcolor 10 10 180 80 rectfill showpage\\n' > /home/pic.eps");
  await term.locator(".close").click();
  await page.locator('#iconbar .icon[data-icon-name="Files"]').click();
  await item(viewer(page, "/home"), "doc.pdf").dblclick();
  const win = page.locator('.window[data-kind="canvas"]').filter({ has: page.locator(".title", { hasText: /^doc\.pdf - / }) });
  await expect(win).toBeVisible({ timeout: 60_000 });
  await expect(win.locator(".title")).toHaveText("doc.pdf - 1/2 (96 dpi)");
  const canvas = win.locator("canvas");
  const rgb = (x: number, y: number) => canvas.evaluate((c, at) => [...(c as HTMLCanvasElement).getContext("2d")!.getImageData(at.x, at.y, 1, 1).data.slice(0, 3)].join(","), { x, y });
  expect(await canvas.evaluate((c) => [(c as HTMLCanvasElement).width, (c as HTMLCanvasElement).height])).toEqual([414, 267]);
  // (Waited for, as after the zoom below: the title and the canvas's size are there before the page is drawn.)
  await expect.poll(async () => [await rgb(80, 200), await rgb(350, 30)]).toEqual(["255,0,0", "255,255,255"]);
  const box = (await canvas.boundingBox())!;
  const drag = async (from: number, to: number) => {
    await page.mouse.move(box.x + 407, box.y + from);
    await page.mouse.down();
    await page.mouse.move(box.x + 407, box.y + to, { steps: 5 });
    await page.mouse.up();
  };
  await drag(20, 266);
  await expect(win.locator(".title")).toHaveText("doc.pdf - 2/2 (96 dpi)");
  await drag(250, 1);
  await expect(win.locator(".title")).toHaveText("doc.pdf - 1/2 (96 dpi)");
  await canvas.click({ position: { x: 300, y: 100 } });
  await page.keyboard.press("PageDown");
  await expect(win.locator(".title")).toHaveText("doc.pdf - 2/2 (96 dpi)");
  // The window made larger: the page is drawn as wide as it less the bar (Fit width), not left with grey beside it.
  const grip = (await win.locator(".resize").boundingBox())!;
  await page.mouse.move(grip.x + 8, grip.y + 8);
  await page.mouse.down();
  await page.mouse.move(grip.x + 208, grip.y + 108, { steps: 4 });
  await page.mouse.up();
  const dpi = async () => Number(/\((\d+) dpi\)$/.exec((await win.locator(".title").textContent())!)?.[1]);
  await expect.poll(dpi).toBeGreaterThan(120);
  const wide = await canvas.evaluate((c) => (c as HTMLCanvasElement).width);
  expect(Math.abs((await dpi()) - (96 * (wide - 14)) / 400)).toBeLessThan(2);
  // (Waited for: the title says the new scale before the page is drawn at it, and the canvas, sized anew, is empty until then.)
  await expect.poll(() => rgb(wide - 17, 60)).toBe("255,255,255");
  const fitted = await dpi();
  await page.keyboard.press("+");
  await expect.poll(dpi).toBeGreaterThan(fitted);
  await win.locator(".close").click();
  await expect(win).toHaveCount(0, { timeout: 20_000 });
  // !PDF itself, double-clicked, is an empty window saying what to drop on it (dark text across its middle, on grey).
  await page.locator('#iconbar .icon[data-icon-name="Apps"]').click();
  await item(viewer(page, "/apps"), "Office").dblclick();
  await item(viewer(page, "/apps/Office"), "!PDF").dblclick();
  const empty = page.locator('.window[data-kind="canvas"]').filter({ has: page.locator('.title:text-is("PDF")') });
  await expect(empty).toBeVisible({ timeout: 60_000 });
  const pane = empty.locator("canvas");
  expect(await pane.evaluate((c) => [(c as HTMLCanvasElement).width, (c as HTMLCanvasElement).height])).toEqual([600, 400]);
  const ink = () => pane.evaluate((c) => {
    const d = (c as HTMLCanvasElement).getContext("2d")!.getImageData(0, 170, 600, 30).data;
    let n = 0;
    for (let i = 0; i < d.length; i += 4) if (d[i]! < 100) n++;
    return n;
  });
  await expect.poll(ink).toBeGreaterThan(300);
  // doc.pdf dragged from the /home viewer and dropped on it opens there (SDL_DROPFILE, from the desktop's item-drop).
  const home = viewer(page, "/home");
  await home.locator(".titlebar .title").click();
  const hb = (await home.boundingBox())!, pb = (await pane.boundingBox())!;
  const spots = [[0.5, 0.5], [0.1, 0.1], [0.9, 0.1], [0.1, 0.9], [0.9, 0.9]].map(([fx, fy]) => [pb.x + pb.width * fx!, pb.y + pb.height * fy!] as const);
  const [dx, dy] = spots.find(([x, y]) => x < hb.x || x > hb.x + hb.width || y < hb.y || y > hb.y + hb.height)!;
  const from = (await item(home, "doc.pdf").boundingBox())!;
  await page.mouse.move(from.x + from.width / 2, from.y + 18);
  await page.mouse.down();
  await page.mouse.move(from.x + from.width / 2 + 15, from.y + 33, { steps: 3 });
  await page.mouse.move(dx, dy, { steps: 5 });
  await page.mouse.up();
  const opened = page.locator('.window[data-kind="canvas"]').filter({ has: page.locator(".title", { hasText: /^doc\.pdf - 1\/2/ }) });
  await expect(opened).toBeVisible({ timeout: 30_000 });
  // Open on its menu (the right button, clicked) takes a path; one that cannot be opened leaves it empty again.
  // (On a part of its canvas no viewer covers.)
  const ob = (await opened.locator("canvas").boundingBox())!;
  const at = await opened.locator("canvas").evaluate((c, b) => {
    for (let y = b.y + 10; y < b.y + b.height; y += 20)
      for (let x = b.x + 10; x < b.x + b.width; x += 20) if (document.elementFromPoint(x, y) === c) return [x, y];
    return null;
  }, ob);
  await page.mouse.click(at![0]!, at![1]!, { button: "right" });
  await page.locator('.menu .entry[data-text="Open"]').hover();
  await page.locator(".menu input:visible").fill("/home/missing.pdf");
  await page.keyboard.press("Enter");
  await expect(empty).toBeVisible({ timeout: 20_000 });
  // An EPS double-clicked in the /home viewer is made a PDF by Ghostscript (!PDF's ShowPS) and shown on a page the size of its picture.
  await item(home, "pic.eps").dblclick();
  const eps = page.locator('.window[data-kind="canvas"]').filter({ has: page.locator('.title:text-is("pic.pdf - 1/1 (96 dpi)")') });
  await expect(eps).toBeVisible({ timeout: 60_000 });
  expect(await eps.locator("canvas").evaluate((c) => [(c as HTMLCanvasElement).width, (c as HTMLCanvasElement).height])).toEqual([267, 133]);
  await eps.locator(".close").click();
  await expect(eps).toHaveCount(0, { timeout: 20_000 });
});

// Annotations, saved into the PDF itself. Text dragged across is highlighted, and what is typed in the box that opens is its
// comment; select clicked twice on the page opens a box for a new note there, and the note is dragged to another place; undo
// and redo take that back and put it back; Save. The file then holds a Highlight annotation with its quad points and its comment and a Text annotation with the note's text,
// neither with an author or a date, appended to the file as it was (an incremental save: a second %%EOF). Opened again it
// shows both; a click on the note opens its text, changed there and kept by a click elsewhere; the highlight removed from the
// menu, closing asks, and Save there writes the file with the highlight no longer among the page's annotations (its object
// stays in the file, as everything does through an incremental save). A drag with Shift held selects only.
test("a PDF is highlighted and given a note, which are saved into the file", async ({ page }) => {
  test.setTimeout(240_000);
  await boot(page);
  const term = await openTerminal(page);
  await sh(page, term, "printf '%%%%MediaBox 0 0 300 200\\n%%%%Font Helv Helvetica\\n1 0 0 rg 20 20 100 60 re f\\nBT /Helv 24 Tf 20 140 Td (OSSys) Tj ET\\n' > /tmp/p.txt");
  await sh(page, term, "mutool create -o /home/doc.pdf /tmp/p.txt /tmp/p.txt");
  const win = page.locator('.window[data-kind="canvas"]').filter({ has: page.locator(".title", { hasText: /^doc\.pdf / }) });
  const title = win.locator(".title");
  const canvas = win.locator("canvas");
  // How many pixels of a part of the canvas are the highlight's yellow, and how many are not white.
  const count = (x: number, y: number, w: number, h: number, yellow: boolean) => canvas.evaluate((c, a) => {
    const d = (c as HTMLCanvasElement).getContext("2d")!.getImageData(a.x, a.y, a.w, a.h).data;
    let n = 0;
    for (let i = 0; i < d.length; i += 4) if (a.yellow ? d[i]! > 200 && d[i + 1]! > 200 && d[i + 2]! < 120 : d[i]! + d[i + 1]! + d[i + 2]! < 720) n++;
    return n;
  }, { x, y, w, h, yellow });
  const highlighted = () => count(0, 60, 400, 1, true), noted = () => count(300, 150, 27, 27, false);
  let box = { x: 0, y: 0 };
  const open = async () => {
    await sh(page, term, "mutool view /home/doc.pdf &");
    await expect(title).toHaveText("doc.pdf - 1/2 (96 dpi)", { timeout: 60_000 });
    // (Waited for: the title is there before the page is drawn.)
    await expect.poll(() => count(80, 200, 1, 1, false)).toBe(1);
    box = (await canvas.boundingBox())!;
  };
  const menu = (x: number, y: number) => page.mouse.click(box.x + x, box.y + y, { button: "right" });
  // What the file holds, from a Terminal once the viewer has gone: its annotation objects (mutool's own listing), which of them the
  // first page has (their numbers), and how many times the file ends.
  const saved = async () => {
    await expect(win).toHaveCount(0, { timeout: 20_000 });
    await term.locator(".titlebar .title").click();
    const annots = (await sh(page, term, "mutool show /home/doc.pdf grep | grep -a /Type/Annot")).split("\n");
    const on = [...(await sh(page, term, "mutool show /home/doc.pdf pages/1/Annots")).matchAll(/(\d+) 0 R/g)].map((m) => m[1]);
    const one = (kind: string) => annots.find((l) => l.includes(`/Subtype/${kind}/`) && on.includes(/^\d+/.exec(l)?.[0]));
    return { all: annots.join("\n"), highlight: one("Highlight"), note: one("Text"), ends: Number((await sh(page, term, "grep -ac %%EOF /home/doc.pdf")).trim()) };
  };

  const drag = async (x0: number, y0: number, x1: number, y1: number) => {
    await page.mouse.move(box.x + x0, box.y + y0);
    await page.mouse.down();
    await page.mouse.move(box.x + x1, box.y + y1, { steps: 5 });
    await page.mouse.up();
  };
  // A pixel of the box's paper, wherever the box is over the page: whether one is open.
  const boxed = () => canvas.evaluate((c) => {
    const d = (c as HTMLCanvasElement).getContext("2d")!.getImageData(0, 0, 400, 267).data;
    let n = 0;
    for (let i = 0; i < d.length; i += 4) if (d[i] === 0xff && d[i + 1] === 0xfc && d[i + 2] === 0xe8) n++;
    return n > 1000;
  });

  await open();
  expect(await highlighted()).toBe(0);
  // Shift and a drag: selected, and nothing made. (A click first: the window has the keyboard, so it hears Shift go down.)
  await canvas.click({ position: { x: 300, y: 100 } });
  await page.keyboard.down("Shift");
  await drag(30, 70, 105, 72);
  await page.keyboard.up("Shift");
  await expect(title).toHaveText("doc.pdf - 1/2 (96 dpi)");
  expect(await boxed()).toBe(false);
  await drag(30, 70, 105, 72);
  await expect.poll(boxed).toBe(true);
  await page.keyboard.type("Say more");
  await canvas.click({ position: { x: 380, y: 30 } });
  await expect.poll(boxed).toBe(false);
  await expect.poll(highlighted).toBeGreaterThan(40);
  await expect(title).toHaveText("doc.pdf * - 1/2 (96 dpi)");
  await canvas.dblclick({ position: { x: 200, y: 20 } });
  await expect.poll(boxed).toBe(true);
  await page.keyboard.type("Check");
  await page.keyboard.press("Control+Enter");
  await expect.poll(boxed).toBe(false);
  expect(await noted()).toBe(0);
  await drag(205, 25, 310, 160);
  await expect.poll(noted).toBeGreaterThan(40);
  await page.keyboard.press("Control+z");
  await expect.poll(noted).toBe(0);
  await page.keyboard.press("Control+y");
  await expect.poll(noted).toBeGreaterThan(40);
  await page.keyboard.press("Control+s");
  await expect(title).toHaveText("doc.pdf - 1/2 (96 dpi)");
  await win.locator(".close").click();
  let file = await saved();
  expect(file.highlight).toMatch(/\/QuadPoints\[[\d. -]+\]/);
  expect(file.highlight).toMatch(/\/Contents\(Say ?more\)/);
  expect(file.note).toMatch(/\/Contents\(Check\)/);
  // (No author, and no date: nothing of who made them or when.)
  expect(file.all).not.toMatch(/\/(T|M|CreationDate) ?[(<]/);
  expect(file.ends).toBe(2);

  await open();
  await expect.poll(async () => [(await highlighted()) > 40, (await noted()) > 40]).toEqual([true, true]);
  await canvas.click({ position: { x: 312, y: 162 } });
  await expect.poll(boxed).toBe(true);
  await page.keyboard.type(" this");
  await canvas.click({ position: { x: 380, y: 30 } });
  await expect.poll(boxed).toBe(false);
  await menu(60, 60);
  await page.locator('.menu .entry[data-text="Remove highlight"]').click();
  await expect.poll(highlighted).toBe(0);
  await expect(title).toHaveText("doc.pdf * - 1/2 (96 dpi)");
  // Closing asks, with a menu; Save there saves and closes.
  await win.locator(".close").click();
  await page.locator('.menu .entry[data-text="Save"]').click();
  file = await saved();
  expect(file.highlight).toBeUndefined();
  expect(file.note).toMatch(/\/Contents\(Check ?this\)/);
  expect(file.ends).toBe(3);
});

// A PDF that needs a password asks for it in the window, one dot a character: a wrong one is asked for again, the right one
// opens it. Highlighted and saved it opens again by itself, and in the file it is still encrypted: qpdf reads it with the
// password alone, and finds the annotation. Escape, asked again, closes it.
test("a PDF that needs a password asks for it, and stays encrypted when it is annotated and saved", async ({ page }) => {
  test.setTimeout(240_000);
  await boot(page);
  const term = await openTerminal(page);
  await sh(page, term, "printf '%%%%MediaBox 0 0 300 200\\n%%%%Font Helv Helvetica\\nBT /Helv 24 Tf 20 140 Td (OSSys) Tj ET\\n' > /tmp/p.txt && mutool create -o /tmp/p.pdf /tmp/p.txt");
  await sh(page, term, "qpdf --encrypt --user-password=open-it --owner-password=own-it --bits=256 -- /tmp/p.pdf /home/locked.pdf");
  await sh(page, term, "mutool view /home/locked.pdf 2> /tmp/said.txt &");
  const windows = page.locator('.window[data-kind="canvas"]');
  const asking = windows.filter({ has: page.locator('.title:text-is("PDF")') });
  // Dark pixels in the field: five to a dot at least, and none but the caret's red when it is empty.
  const dark = () => asking.locator("canvas").evaluate((c) => {
    const w = (c as HTMLCanvasElement).width, h = (c as HTMLCanvasElement).height, d = (c as HTMLCanvasElement).getContext("2d")!.getImageData(w / 2 - 135, h / 2 - 10, 270, 20).data;
    let n = 0;
    for (let i = 0; i < d.length; i += 4) if (d[i]! < 64) n++;
    return n;
  });
  await expect(asking).toBeVisible({ timeout: 60_000 });
  await page.keyboard.type("wrong");
  await expect.poll(dark).toBeGreaterThan(25);
  await page.keyboard.press("Enter");
  await expect.poll(dark).toBe(0);
  await page.keyboard.type("open-it");
  await page.keyboard.press("Enter");
  const win = windows.filter({ has: page.locator(".title", { hasText: /^locked\.pdf / }) });
  const title = win.locator(".title");
  await expect(title).toHaveText("locked.pdf - 1/1 (96 dpi)", { timeout: 20_000 });
  const box = (await win.locator("canvas").boundingBox())!;
  await page.mouse.move(box.x + 30, box.y + 70);
  // (Waited for: the pointer is the text's once the page is drawn.)
  await expect(async () => {
    await page.mouse.move(box.x + 32, box.y + 70);
    await page.mouse.move(box.x + 30, box.y + 70);
    expect(await win.locator("canvas").evaluate((c) => getComputedStyle(c).cursor)).toBe("text");
  }).toPass({ timeout: 20_000 });
  await page.mouse.down();
  await page.mouse.move(box.x + 105, box.y + 72, { steps: 5 });
  await page.mouse.up();
  await expect(title).toHaveText("locked.pdf * - 1/1 (96 dpi)");
  await page.keyboard.press("Control+s");
  await expect(title).toHaveText("locked.pdf - 1/1 (96 dpi)");
  await win.locator(".close").click();
  await expect(win).toHaveCount(0, { timeout: 20_000 });
  await term.locator(".titlebar .title").click();
  expect(await sh(page, term, "qpdf --check /home/locked.pdf 2>&1")).toContain("invalid password");
  expect(await sh(page, term, "qpdf --password=open-it --check /home/locked.pdf && qpdf --password=open-it --decrypt --qdf /home/locked.pdf - | grep -ac /Highlight")).toMatch(/No syntax or stream encoding errors[^]*\n1\s*$/);
  expect(await sh(page, term, "grep -c . /tmp/said.txt")).toMatch(/^0\s/);
  await sh(page, term, "mutool view /home/locked.pdf &");
  await expect(asking).toBeVisible({ timeout: 60_000 });
  await page.keyboard.press("Escape");
  await expect(windows).toHaveCount(0, { timeout: 20_000 });
});

// A PDF's own JavaScript is not run: one with a document-level script and an open action that each write to the console (put
// in with `mutool run`) opens, its page drawn, with nothing written (MuPDF's console is the program's standard error, and
// the document-level script wrote there when the viewer still ran scripts).
test("a PDF's JavaScript is not run", async ({ page }) => {
  test.setTimeout(240_000);
  await boot(page);
  const term = await openTerminal(page);
  await sh(page, term, "printf '%%%%MediaBox 0 0 300 200\\n1 0 0 rg 20 20 100 60 re f\\n' > /tmp/p.txt && mutool create -o /tmp/plain.pdf /tmp/p.txt");
  await sh(page, term, `echo 'var d = new PDFDocument("/tmp/plain.pdf"), js = function () { return d.addObject({ S: "JavaScript", JS: d.newString("console.println(1234 * 2)") }); }, r = d.getTrailer().Root; r.Names = { JavaScript: { Names: [d.newString("a"), js()] } }; r.OpenAction = js(); d.save("/home/js.pdf");' > /tmp/js.js`);
  expect(await sh(page, term, "mutool run /tmp/js.js; mutool show /home/js.pdf grep | grep -ac console.println")).toMatch(/^2\s*$/);
  await sh(page, term, "mutool view /home/js.pdf 2> /tmp/said.txt &");
  const win = page.locator('.window[data-kind="canvas"]').filter({ has: page.locator(".title", { hasText: /^js\.pdf - / }) });
  await expect(win.locator(".title")).toHaveText("js.pdf - 1/1 (96 dpi)", { timeout: 60_000 });
  // (The page drawn, its red square: the document is open, and its scripts would have run.)
  await expect.poll(() => win.locator("canvas").evaluate((c) => [...(c as HTMLCanvasElement).getContext("2d")!.getImageData(80, 200, 1, 1).data.slice(0, 3)].join(","))).toBe("255,0,0");
  await win.locator(".close").click();
  await expect(win).toHaveCount(0, { timeout: 20_000 });
  await term.locator(".titlebar .title").click();
  expect(await sh(page, term, "grep -c 2468 /tmp/said.txt")).toMatch(/^0\s/);
});

// On a screen with two pixels to each of the desktop's, the viewer's window is as big on the desktop but holds twice the pixels
// each way, the page drawn at 192 dpi (shown as 96 dpi, the desktop's): its canvas is shown finer, so the text is sharp. The scroll bar is as wide
// on the desktop (28 of the window's pixels).
test.describe("on a dense screen", () => {
  test.use({ deviceScaleFactor: 2 });
  test("a PDF is drawn at the screen's density, the same size on the desktop", async ({ page }) => {
    test.setTimeout(240_000);
    await boot(page);
    const term = await openTerminal(page);
    await sh(page, term, "printf '%%%%MediaBox 0 0 300 200\\n1 0 0 rg 20 20 100 60 re f\\n' > /tmp/p.txt && mutool create -o /home/doc.pdf /tmp/p.txt /tmp/p.txt");
    await sh(page, term, "mutool view /home/doc.pdf &");
    const win = page.locator('.window[data-kind="canvas"]').filter({ has: page.locator(".title", { hasText: /^doc\.pdf - / }) });
    await expect(win.locator(".title")).toHaveText("doc.pdf - 1/2 (96 dpi)", { timeout: 60_000 });
    const canvas = win.locator("canvas");
    expect(await canvas.evaluate((c) => [(c as HTMLCanvasElement).width, (c as HTMLCanvasElement).height, c.clientWidth, c.clientHeight])).toEqual([828, 534, 414, 267]);
    // (Waited for, as above: the canvas has its size before the page is drawn.)
    await expect.poll(() => canvas.evaluate((c) => [...(c as HTMLCanvasElement).getContext("2d")!.getImageData(160, 400, 1, 1).data.slice(0, 3)].join(","))).toBe("255,0,0");
    await canvas.click({ position: { x: 300, y: 100 } });
    await page.keyboard.press("PageDown");
    await expect(win.locator(".title")).toHaveText("doc.pdf - 2/2 (96 dpi)");
  });
});
