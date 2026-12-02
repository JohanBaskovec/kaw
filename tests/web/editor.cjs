// Level editor test for the web build (headless Chromium via Playwright).
// usage: node tests/web/editor.cjs <build-web dir> <rom> <out dir>
// With mouse & keyboard, from the main menu: Editor > New: Real World; in the
// editor, Buildings > House placed with a click, a right click erases a bit
// of it, Save (the browser's storage), Download (a .kawlevel file), Test
// (the level plays), the pause menu's "Back to the editor"; then "My levels"
// opens the saved level, and "Open a level file" the downloaded one.
const { chromium } = require('playwright');
const http = require('http');
const fs = require('fs');
const path = require('path');

const [dir, rom, out] = process.argv.slice(2);
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const server = http.createServer((req, res) => {
  const p = path.join(dir, decodeURIComponent(req.url.split('?')[0]) === '/' ? 'index.html' : req.url.split('?')[0]);
  fs.readFile(p, (err, data) => {
    if (err) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': types[path.extname(p)] || 'application/octet-stream' });
    res.end(data);
  });
});

(async () => {
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();
  const ctx = await browser.newContext({ viewport: { width: 1000, height: 1100 }, acceptDownloads: true });
  const page = await ctx.newPage();
  const logs = [];
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  let ok = true;
  const fail = (m) => { console.log('FAIL: ' + m); ok = false; };
  const mode = () => page.evaluate(() => Module._kaw_web_editor_mode());
  const screen = () => page.evaluate(() => Module._kaw_web_menu_screen());
  const waitFor = async (test, ms, what) => {
    const end = Date.now() + ms;
    while (!(await test())) { if (Date.now() > end) { fail(what); return false; } await page.waitForTimeout(50); }
    return true;
  };

  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.evaluate(() => localStorage.clear());
  await page.uncheck('#wide');                 // a 256 x 224 frame (the positions below)
  await page.selectOption('#input', '2');      // mouse & keyboard: clicks in the menus
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });

  // a point of the game's frame (256 x 224) -> page coordinates
  const at = (gx, gy) => page.evaluate(([gx, gy]) => {
    const c = document.getElementById('canvas'), r = c.getBoundingClientRect();
    const w = c.width, h = c.height, aspect = 256 * 7 / 6 / 239;
    let dw = w, dh = w / aspect;
    if (dh > h) { dh = h; dw = h * aspect; }
    const x0 = (w - dw) / 2, y0 = (h - dh) / 2;
    return [r.left + (x0 + (gx + 0.5) * dw / 256) * r.width / w, r.top + (y0 + (gy + 0.5) * dh / 239) * r.height / h];
  }, [gx, gy]);
  const click = async (gx, gy, button = 'left') => {
    const [x, y] = await at(gx, gy);
    await page.mouse.move(x, y);
    await page.waitForTimeout(150);
    await page.mouse.down({ button });
    await page.waitForTimeout(150);
    await page.mouse.up({ button });
    await page.waitForTimeout(150);
  };
  const peek = (a) => page.evaluate((a) => Module._kaw_web_peek16(a), a);
  const cell = (c, r) => peek(0x2000 + (r * 256 + c) * 2);

  // past the title: clicks until the main menu shows
  for (let i = 0; i < 60 && (await screen()) !== 0; i++) { await click(128, 112); await page.waitForTimeout(500); }
  await waitFor(async () => (await screen()) === 0, 5000, 'no main menu');
  await page.waitForTimeout(1500);
  await click(80, 172);                        // Editor
  await waitFor(async () => (await screen()) === 0xF300, 5000, 'Editor didn\'t open the editor screen');
  await page.waitForTimeout(800);
  await page.screenshot({ path: path.join(out, 'editor_menu.png') });
  await click(48, 44);                         // New Real World
  if (!(await waitFor(async () => (await mode()) === 2, 20000, 'New: Real World didn\'t start the editor'))) throw new Error('stop');
  await page.waitForTimeout(1500);
  await page.screenshot({ path: path.join(out, 'editor_new.png') });

  // Buildings, the first card (House), placed in the play area
  await click(20, 22);
  await page.waitForTimeout(400);
  await click(89, 20);
  await page.mouse.move(...(await at(150, 120)));
  await page.waitForTimeout(400);
  await page.screenshot({ path: path.join(out, 'editor_ghost.png') });
  const camx = await peek(0x9E), camy = await peek(0xA2);
  await click(150, 120);
  await page.waitForTimeout(400);
  // the house's top-left cell: the piece is centred on the point (17 x 14 cells)
  const c0 = ((camx + 150) >> 3) - 8, r0 = ((camy + 120) >> 3) - 7;
  const v = await cell(c0 + 4, r0 + 6);
  console.log(`camera ${camx} ${camy}, cell ${c0 + 4},${r0 + 6} = ${v.toString(16)}`);
  if (!v) fail('the click didn\'t place the house');
  await click(150, 120, 'right');              // erase (2 x 2 cells) where it was clicked
  await page.waitForTimeout(400);
  if (await cell((camx + 150) >> 3, (camy + 120) >> 3)) fail('the right click didn\'t erase');
  await page.screenshot({ path: path.join(out, 'editor_house.png') });

  // Save, Download
  await click(20, 187);
  await page.waitForTimeout(500);
  const saved = await page.evaluate(() => !!localStorage.getItem('kaw-level-0'));
  if (!saved) fail('Save didn\'t store the level in the browser');
  const dl = page.waitForEvent('download', { timeout: 5000 }).catch(() => null);
  await click(20, 202);
  const d = await dl;
  let file = null;
  if (!d) fail('Download gave no file');
  else { file = path.join(out, d.suggestedFilename()); await d.saveAs(file); console.log(`downloaded ${d.suggestedFilename()} (${fs.statSync(file).size} bytes)`); }

  // Test, then back to the editor from the pause menu
  await click(20, 172);
  await waitFor(async () => (await mode()) === 3 && await page.evaluate(() => Module._kaw_web_in_level()), 20000, 'Test didn\'t play the level');
  await page.waitForTimeout(2000);
  await page.screenshot({ path: path.join(out, 'editor_test.png') });
  if (!(await cell(c0 + 4, r0 + 6))) fail('the tested level hasn\'t got the house');
  await page.keyboard.press('Escape');
  await waitFor(async () => (await screen()) === 0xF200, 8000, 'Esc didn\'t pause the test');
  await page.waitForTimeout(800);
  await click(80, 108);                        // Back to the editor
  await waitFor(async () => (await mode()) === 2, 20000, 'Back to the editor didn\'t go back to editing');
  await page.waitForTimeout(1000);

  // Exit, then My levels > 1 and Open a level file
  await click(20, 217);
  await waitFor(async () => (await screen()) === 0 && (await mode()) === 0, 15000, 'Exit didn\'t go back to the main menu');
  await page.waitForTimeout(1200);
  await click(80, 172);
  await waitFor(async () => (await screen()) === 0xF300, 5000, 'no editor screen the second time');
  await page.waitForTimeout(800);
  await click(48, 132);                        // My levels
  await waitFor(async () => (await screen()) === 0xF400, 5000, 'My levels didn\'t open');
  await page.waitForTimeout(800);
  await page.screenshot({ path: path.join(out, 'editor_slots.png') });
  await click(48, 44);                         // 1  My level 1 (row 4)
  await waitFor(async () => (await mode()) === 2, 20000, 'the saved level didn\'t open');
  await page.waitForTimeout(1000);
  if (!(await cell(c0 + 4, r0 + 6))) fail('the saved level hasn\'t got the house');
  if (file) {
    await click(20, 217);
    await waitFor(async () => (await screen()) === 0 && (await mode()) === 0, 15000, 'Exit (2) didn\'t go back to the main menu');
    await page.waitForTimeout(1200);
    await click(80, 172);
    await waitFor(async () => (await screen()) === 0xF300, 5000, 'no editor screen the third time');
    await page.waitForTimeout(800);
    const chooser = page.waitForEvent('filechooser', { timeout: 5000 }).catch(() => null);
    await click(48, 156);                      // Open a level file
    const fc = await chooser;
    if (!fc) fail('Open a level file didn\'t ask for a file');
    else {
      await fc.setFiles(file);
      await waitFor(async () => (await mode()) === 2, 20000, 'the opened file didn\'t start the editor');
      await page.waitForTimeout(1000);
      if (!(await cell(c0 + 4, r0 + 6))) fail('the opened file hasn\'t got the house');
    }
  }
  for (const l of logs) console.log(l);
  if (logs.length) fail('page errors');
  await browser.close();
  server.close();
  console.log(ok ? 'EDITOR TEST PASSED' : 'EDITOR TEST FAILED');
  process.exit(ok ? 0 : 1);
})().catch((e) => { console.log('FAIL: ' + e.message); process.exit(1); });
