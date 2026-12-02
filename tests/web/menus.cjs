// In-game menus test for the web build (headless Chromium via Playwright).
// usage: node tests/web/menus.cjs <build-web dir> <rom> <out dir>
// - main menu -> Options; the Widescreen button changes the page's toolbar
//   and stage; Keys: a key button waits for a key, the key pressed is saved
// - in a level, Start opens the pause menu; Resume goes back to the level
// - faithful mode (chosen on the start screen): no new menus, no widescreen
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

const START = 1 << 12, DOWN = 1 << 10, A = 1 << 7;
let ok = true;
const fail = (m) => { console.log('FAIL: ' + m); ok = false; };

const frame = (page) => page.evaluate(() => Module._kaw_web_frame_count());
const screen = (page) => page.evaluate(() => Module._kaw_web_menu_screen());
// hold buttons until the game reaches frame n (at least once: on a slow
// machine one round trip can take longer than a short press)
async function until(page, n, mask) {
  do {
    await page.evaluate((m) => Module._kaw_web_set_buttons(m), mask);
    await page.waitForTimeout(4);
  } while (await frame(page) < n);
  await page.evaluate(() => Module._kaw_web_set_buttons(0));
}

// press `mask` for 4 frames every 40 until test() holds (at most `frames` frames)
async function pressUntil(page, mask, test, frames) {
  const end = (await frame(page)) + frames;
  for (;;) {
    if (await test()) return true;
    const f = await frame(page);
    if (f > end) return false;
    await until(page, f + 4, mask);
    // keep checking while waiting: on a slow machine the next press could
    // otherwise land on what the last one opened, before it was seen
    if (await waitFor(page, test, f + 40 - await frame(page))) return true;
  }
}
// wait (no buttons) until test() holds, at most `frames` frames
async function waitFor(page, test, frames) {
  const end = (await frame(page)) + frames;
  while (!(await test())) {
    if (await frame(page) > end) return false;
    await page.waitForTimeout(10);
  }
  return true;
}

// move the menu pointer, one button at a time, until it's beside a button at
// y = by: hold Down (or Up) until it starts gliding, release, let it arrive
async function pointTo(page, by) {
  const py = () => page.evaluate(() => Module._kaw_web_menu_pointer_y());
  for (let i = 0; i < 12; i++) {
    const y0 = await py();
    if (y0 + 2 - by >= 2 && y0 + 2 - by <= 13) return;
    const dir = y0 + 2 - by < 2 ? DOWN : 1 << 11;
    const end = (await frame(page)) + 30;
    while (await py() === y0 && await frame(page) < end) {
      await page.evaluate((m) => Module._kaw_web_set_buttons(m), dir);
      await page.waitForTimeout(2);
    }
    await page.evaluate(() => Module._kaw_web_set_buttons(0));
    const f = await frame(page);
    await until(page, f + 30, 0);
  }
  fail('pointer did not reach y ' + by + ' (at ' + await py() + ')');
}

async function open(browser, url, faithful) {
  const page = await (await browser.newContext({ viewport: { width: 1000, height: 1100 } })).newPage();
  page.logs = [];
  page.on('pageerror', (e) => page.logs.push('PAGEERROR ' + e.message));
  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.evaluate(() => localStorage.clear());
  if (faithful) await page.check('#faithful');
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  await page.evaluate(() => Module._kaw_web_set_speed(30));
  return page;
}

(async () => {
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();

  // ---- main menu, Options, Keys ----
  let page = await open(browser, url, false);
  await until(page, 1000, 0);
  if (!await pressUntil(page, START, async () => await screen(page) === 0, 1500)) fail('main menu not shown');
  let f = await frame(page);
  await until(page, f + 90, 0);                  // faded in
  await page.screenshot({ path: path.join(out, 'web_menu_main.png') });
  await pointTo(page, 140);                      // to Options
  if (!await pressUntil(page, A, async () => await screen(page) === 0xF000, 300)) fail('Options screen not shown (screen ' + await screen(page) + ')');
  let t0 = await frame(page);
  await until(page, t0 + 90, 0);
  await page.screenshot({ path: path.join(out, 'web_menu_options.png') });
  t0 = await frame(page);
  await until(page, t0 + 6, A);                  // Widescreen: off
  await until(page, t0 + 40, 0);
  let wide = await page.evaluate(() => [document.getElementById('wide').checked, localStorage.getItem('kaw.wide')]);
  let box = await page.locator('#stage').boundingBox();
  console.log('widescreen off: checkbox', wide[0], 'stored', wide[1], 'stage', Math.round(box.width), 'x', Math.round(box.height));
  if (wide[0] || wide[1] !== '0' || Math.abs(box.width / box.height - 4 / 3) > 0.02) fail('in-game widescreen off not shown by the page');
  // and on again
  await pressUntil(page, A, () => page.evaluate(() => document.getElementById('wide').checked), 200);
  wide = await page.evaluate(() => document.getElementById('wide').checked);
  box = await page.locator('#stage').boundingBox();
  if (!wide || Math.abs(box.width / box.height - 16 / 9) > 0.02) fail('in-game widescreen on not shown by the page');

  await pointTo(page, 156);                      // to Keys
  if (!await pressUntil(page, A, async () => await screen(page) === 0xF100, 300)) fail('Keys screen not shown (screen ' + await screen(page) + ')');
  t0 = await frame(page);
  await until(page, t0 + 90, 0);
  // the first row (Up) waits for a key
  await pressUntil(page, A, () => page.evaluate(() => Module._kaw_web_capturing_key() === 0), 200);
  if (await page.evaluate(() => Module._kaw_web_capturing_key()) !== 0) fail('Keys: not waiting for a key');
  await page.screenshot({ path: path.join(out, 'web_menu_keys.png') });
  await page.keyboard.press('KeyK');
  await page.waitForTimeout(200);
  const keys = await page.evaluate(() => [Module._kaw_web_capturing_key(), localStorage.getItem('kaw.keys')]);
  console.log('after K: capturing', keys[0], 'stored keys', keys[1]);
  if (keys[0] !== -1 || !keys[1] || keys[1].split(',')[0] !== '14') fail('Keys: K not mapped to Up');
  if (page.logs.length) { console.log(page.logs.join('\n')); fail('page errors'); }
  await page.context().close();

  // ---- pause menu ----
  page = await open(browser, url, false);
  await until(page, 1000, 0);
  const inLevel = () => page.evaluate(() => Module._kaw_web_in_level() === 1);
  // to the main menu (not the attract-mode demo), then Start until a level runs
  if (!await pressUntil(page, START, async () => await screen(page) === 0, 1500)) fail('main menu not shown');
  f = await frame(page);
  await until(page, f + 90, 0);
  if (!await pressUntil(page, START, async () => await inLevel() || await screen(page) === 0xF200, 2500)) fail('no level started');
  for (let i = 0; i < 3 && await screen(page) !== -1; i++) {   // a Start press paused it: resume
    f = await frame(page);
    await until(page, f + 90, 0);
    await pressUntil(page, A, async () => await screen(page) === -1, 200);
  }
  if (!await waitFor(page, inLevel, 600)) fail('not in a level before pausing');
  f = await frame(page);
  await until(page, f + 120, 0);
  if (!await pressUntil(page, START, async () => await screen(page) === 0xF200, 400)) fail('pause menu not shown (screen ' + await screen(page) + ')');
  f = await frame(page);
  await until(page, f + 90, 0);
  await page.screenshot({ path: path.join(out, 'web_menu_pause.png') });
  // Resume (the pointer starts on it)
  if (!await pressUntil(page, A, inLevel, 300)) fail('Resume did not go back to the level (screen ' + await screen(page) + ')');
  f = await frame(page);
  await until(page, f + 60, 0);
  await page.screenshot({ path: path.join(out, 'web_menu_resumed.png') });
  if (page.logs.length) { console.log(page.logs.join('\n')); fail('page errors'); }
  await page.context().close();

  // ---- faithful mode ----
  page = await open(browser, url, true);
  await until(page, 1500, 0);
  await pressUntil(page, START, async () => false, 300);
  const faithful = await page.evaluate(() => [document.body.classList.contains('faithful'),
    getComputedStyle(document.querySelector('.wide-opt')).display, localStorage.getItem('kaw.faithful')]);
  console.log('faithful: class', faithful[0], 'widescreen toggle display', faithful[1], 'stored', faithful[2], 'screen', await screen(page));
  if (!faithful[0] || faithful[1] !== 'none' || faithful[2] !== '1') fail('faithful mode not shown by the page');
  if (await screen(page) !== -1) fail('faithful mode has the new menus');
  await page.screenshot({ path: path.join(out, 'web_menu_faithful.png') });
  if (page.logs.length) { console.log(page.logs.join('\n')); fail('page errors'); }

  await browser.close();
  server.close();
  console.log(ok ? 'WEB MENUS TEST PASSED' : 'WEB MENUS TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
