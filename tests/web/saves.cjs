// Saves test for the web build (headless Chromium via Playwright).
// usage: node tests/web/saves.cjs <build-web dir> <rom> <out dir>
// With mouse & keyboard: into the first level (the autosave is stored as it
// starts), the pause menu's Save into slot 1 (the browser's storage), Resume;
// then the page opened again (the ROM remembered), the main menu's Load,
// slot 1: the level goes on with the king where he was.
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

const LEADER = 0xFC, CAM_X = 0x9E, CAM_MODE = 0x1646F, KING = 0x091D;

(async () => {
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();
  const ctx = await browser.newContext({ viewport: { width: 1000, height: 1100 } });
  let page = await ctx.newPage();
  const logs = [];
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  let ok = true;
  const fail = (m) => { console.log('FAIL: ' + m); ok = false; };
  const peek = (a) => page.evaluate((a) => Module._kaw_web_peek16(a), a);
  const screen = () => page.evaluate(() => Module._kaw_web_menu_screen());
  const s16 = (v) => (v & 0x8000 ? v - 0x10000 : v);
  const waitFor = async (test, ms) => { const end = Date.now() + ms; while (!(await test())) { if (Date.now() > end) return false; await page.waitForTimeout(50); } return true; };
  const at = (gx, gy) => page.evaluate(([gx, gy]) => {
    const c = document.getElementById('canvas'), r = c.getBoundingClientRect();
    const w = c.width, h = c.height, aspect = 256 * 7 / 6 / 239;
    let dw = w, dh = w / aspect;
    if (dh > h) { dh = h; dw = h * aspect; }
    const x0 = (w - dw) / 2, y0 = (h - dh) / 2;
    return [r.left + (x0 + (gx + 0.5) * dw / 256) * r.width / w, r.top + (y0 + (gy + 0.5) * dh / 239) * r.height / h];
  }, [gx, gy]);
  const click = async (gx, gy) => {
    const [x, y] = await at(gx, gy);
    await page.mouse.move(x, y); await page.waitForTimeout(120);
    await page.mouse.down(); await page.waitForTimeout(120);
    await page.mouse.up(); await page.waitForTimeout(150);
  };

  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.evaluate(() => localStorage.clear());
  await page.uncheck('#wide');                 // the game's own 256 x 224 picture (positions below)
  await page.selectOption('#input', '2');      // mouse & keyboard: clicks in the menus
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  // the main menu (clicks past the title), Start
  for (let i = 0; i < 60 && (await screen()) !== 0; i++) { await click(128, 112); await page.waitForTimeout(500); }
  await page.waitForTimeout(1500);
  await click(80, 24);                          // Start
  // into the level: clicks past the story screen
  for (let i = 0; i < 80 && !(await page.evaluate(() => Module._kaw_web_in_level())); i++) { await click(128, 112); await page.waitForTimeout(400); }
  if (!(await page.evaluate(() => Module._kaw_web_in_level()))) fail('no level started');
  await page.waitForTimeout(4000);
  const auto = await page.evaluate(() => !!localStorage.getItem('kaw-save-0'));
  if (!auto) fail('no autosave when the level started');
  const king = 0x091D;
  const kx = s16(await peek(king));
  // pause, Save, slot 1
  await page.keyboard.press('Escape');
  if (!(await waitFor(async () => (await screen()) === 0xF200, 8000))) fail('Esc didn\'t pause');
  await page.waitForTimeout(1200);
  await click(80, 104);                         // Save
  if (!(await waitFor(async () => (await screen()) === 0xF500, 5000))) fail('Save didn\'t open the Save screen');
  await page.waitForTimeout(1200);
  await page.screenshot({ path: path.join(out, 'saves_save.png') });
  await click(44, 32);                          // slot 1
  await page.waitForTimeout(1500);
  const saved = await page.evaluate(() => (localStorage.getItem('kaw-save-1') || '').length);
  console.log(`king at ${kx}; slot 1 stored: ${saved} characters`);
  if (!saved) fail('slot 1 wasn\'t stored in the browser');
  await click(44, 160);                         // Back
  await page.waitForTimeout(1500);
  await click(80, 56);                          // Resume
  if (!(await waitFor(() => page.evaluate(() => Module._kaw_web_in_level() === 1), 8000))) fail('Resume didn\'t go back to the level');
  await page.close();

  // the page again (the ROM remembered): main menu, Load, slot 1
  page = await ctx.newPage();
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.click('#play');
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  for (let i = 0; i < 60 && (await screen()) !== 0; i++) { await click(128, 112); await page.waitForTimeout(500); }
  await page.waitForTimeout(1500);
  await click(80, 48);                          // Load
  if (!(await waitFor(async () => (await screen()) === 0xF600, 5000))) fail('Load didn\'t open the Load screen');
  await page.waitForTimeout(1200);
  await page.screenshot({ path: path.join(out, 'saves_load.png') });
  await click(44, 48);                          // slot 1
  if (!(await waitFor(() => page.evaluate(() => Module._kaw_web_in_level() === 1), 8000))) fail('Load didn\'t start the level');
  await page.waitForTimeout(800);
  const kx2 = s16(await peek(king));
  console.log(`after Load: king at ${kx2}`);
  if (Math.abs(kx2 - kx) > 12) fail(`the loaded level hasn't got the king where he was (${kx} -> ${kx2})`);
  await page.screenshot({ path: path.join(out, 'saves_loaded.png') });

  for (const l of logs) console.log(l);
  if (logs.length) ok = false;
  await browser.close();
  server.close();
  console.log(ok ? 'SAVES TEST PASSED' : 'SAVES TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
