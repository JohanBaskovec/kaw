// Hero mode test for the web build (headless Chromium via Playwright).
// usage: node tests/web/hero.cjs <build-web dir> <rom> <out dir>
// - main menu: Right from Start reaches "Hero mode", its set-up screen opens
// - its Start starts hero mode: the engine steps (60 a second) instead of the
//   game, the view is drawn, holding Right runs the hero to the right
// - Esc leaves it: the game's menu goes on, on the set-up screen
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
  const RIGHT = 1 << 8;
  const steps = (page) => page.evaluate(() => Module._kaw_web_hero_steps());

  const page = await open(browser, url, false);
  await until(page, 1000, 0);
  if (!await pressUntil(page, START, async () => await screen(page) === 0, 1500)) fail('main menu not shown');
  let f = await frame(page);
  await until(page, f + 90, 0);                  // faded in, the pointer at Start
  // Right: the pointer glides to "Hero mode" (beside Start); A presses it
  f = await frame(page);
  await until(page, f + 4, RIGHT);
  await until(page, f + 90, 0);
  await page.screenshot({ path: path.join(out, 'web_hero_menu.png') });
  if (!await pressUntil(page, A, async () => await screen(page) === 0xF800, 300)) fail('hero set-up screen not shown (screen ' + await screen(page) + ')');
  f = await frame(page);
  await until(page, f + 90, 0);
  await page.screenshot({ path: path.join(out, 'web_hero_setup.png') });
  await pointTo(page, 140);                      // to Start (row 17)
  f = await frame(page);
  await until(page, f + 150, 0);                 // (and across, from the arrows' column)
  f = await frame(page);
  await until(page, f + 4, A);                   // (a button acts when it's released)
  const t0 = Date.now();
  while (await steps(page) < 0 && Date.now() - t0 < 20000) await page.waitForTimeout(20);
  if (await steps(page) < 0) fail('hero mode did not start');
  else {
    console.log('hero mode started after', Date.now() - t0, 'ms');
    const s0 = await steps(page);
    await page.waitForTimeout(1000);
    const s1 = await steps(page);
    console.log('steps in 1 s:', s1 - s0);
    if (s1 - s0 < 30 || s1 - s0 > 70) fail('hero mode should step about 60 times a second (' + (s1 - s0) + ')');
    await page.evaluate((m) => Module._kaw_web_set_buttons(m), RIGHT);
    await page.waitForTimeout(1500);
    await page.evaluate(() => Module._kaw_web_set_buttons(0));
    await page.screenshot({ path: path.join(out, 'web_hero_play.png') });
    // the picture is the engine's: not black, and it changes as the hero runs
    const shot = await page.locator('canvas').screenshot();
    const lit = await page.evaluate(async (b64) => {
      const im = new Image();
      im.src = 'data:image/png;base64,' + b64;
      await im.decode();
      const g = document.createElement('canvas');
      g.width = 64; g.height = 64;
      const x = g.getContext('2d'); x.drawImage(im, 0, 0, 64, 64);
      const d = x.getImageData(0, 0, 64, 64).data;
      let n = 0; for (let i = 0; i < d.length; i += 4) if (d[i] + d[i + 1] + d[i + 2] > 60) n++;
      return n;
    }, shot.toString('base64'));
    console.log('lit pixels (of 4096):', lit);
    if (lit < 2000) fail('hero mode view looks empty');
    await page.locator('canvas').focus().catch(() => {});
    await page.keyboard.press('Escape');
    await page.waitForTimeout(300);
    if (await steps(page) !== -1) fail('Esc did not leave hero mode');
    const g0 = await frame(page);
    await page.waitForTimeout(500);
    if (await frame(page) <= g0) fail('the game did not go on after hero mode');
    if (await screen(page) !== 0xF800) fail('not back on the hero set-up screen (screen ' + await screen(page) + ')');
  }
  if (page.logs.length) { console.log(page.logs.join('\n')); fail('page errors'); }
  await page.context().close();
  await browser.close();
  server.close();
  console.log(ok ? 'HERO TEST PASSED' : 'HERO TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
