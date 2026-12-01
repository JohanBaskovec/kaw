// SNES Mouse test for the web build (headless Chromium via Playwright).
// usage: node tests/web/mouse.cjs <build-web dir> <rom> <out dir>
// Plays into a level with the joypad, plugs the SNES Mouse in with the
// toolbar toggle, clicks the game (pointer lock) and moves the mouse: the
// game's pointer must appear and move. Then unplugs it, plugs it in again
// (capture and motion through the page's own events), and checks a mouse
// chosen before the game starts is plugged in when it does.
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

async function shot(page) {
  return (await page.locator('#canvas').screenshot()).toString('base64');
}
// fraction of sampled pixels that differ between two canvas screenshots
async function diff(page, a, b) {
  return page.evaluate(async ([a, b]) => {
    const load = async (s) => { const i = new Image(); i.src = 'data:image/png;base64,' + s; await i.decode(); return i; };
    const [ia, ib] = [await load(a), await load(b)];
    const c = document.createElement('canvas'); c.width = ia.width; c.height = ia.height;
    const g = c.getContext('2d');
    g.drawImage(ia, 0, 0); const da = g.getImageData(0, 0, c.width, c.height).data;
    g.drawImage(ib, 0, 0); const db = g.getImageData(0, 0, c.width, c.height).data;
    let n = 0, t = 0;
    for (let i = 0; i < da.length; i += 16) { t++; if (da[i] !== db[i] || da[i + 1] !== db[i + 1] || da[i + 2] !== db[i + 2]) n++; }
    return n / t;
  }, [a, b]);
}

(async () => {
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();
  const page = await (await browser.newContext({ viewport: { width: 1000, height: 1100 } })).newPage();
  const logs = [];
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  let ok = true;
  const fail = (m) => { console.log('FAIL: ' + m); ok = false; };

  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.evaluate(() => localStorage.clear());
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  await page.evaluate(() => Module._kaw_web_set_speed(30));
  for (;;) {
    const f = await page.evaluate(() => Module._kaw_web_frame_count());
    if (f > 1600) break;
    const press = f >= 700 && f <= 1280 && (Math.floor(f) - 700) % 40 < 3;
    await page.evaluate((p) => Module._kaw_web_set_buttons(p ? 1 << 12 : 0), press);
    await page.waitForTimeout(5);
  }
  await page.evaluate(() => { Module._kaw_web_set_buttons(0); Module._kaw_web_set_speed(10); });
  // a Start press that landed in the level opens the pause menu: resume
  for (let i = 0; i < 3; i++) {
    await page.waitForTimeout(1200);
    if (await page.evaluate(() => Module._kaw_web_menu_screen()) !== 0xF200) break;
    await page.evaluate(() => Module._kaw_web_set_buttons(1 << 7));     // A on Resume
    await page.waitForTimeout(120);
    await page.evaluate(() => Module._kaw_web_set_buttons(0));
  }
  await page.waitForTimeout(1000);

  // plug the SNES Mouse in
  await page.selectOption('#input', '1');
  await page.waitForTimeout(300);
  if (await page.evaluate(() => Module._kaw_web_mouse()) !== 1) fail('the toggle did not plug the mouse in');
  const box = await page.locator('#canvas').boundingBox();
  await page.mouse.click(box.x + box.width / 2, box.y + box.height / 3);   // capture
  await page.waitForTimeout(500);
  const locked = await page.evaluate(() => document.pointerLockElement === document.getElementById('canvas'));
  console.log('pointer locked:', locked);
  if (!locked) fail('clicking the game did not capture the pointer');
  await page.waitForTimeout(800);
  const before = await shot(page);
  await page.screenshot({ path: path.join(out, 'web_mouse_1.png') });
  // real mouse moves reach the game while captured...
  const ev0 = await page.evaluate(() => Module._kaw_web_mouse_events());
  for (let i = 0; i < 5; i++) { await page.mouse.move(box.x + 300 + i * 4, box.y + 200); await page.waitForTimeout(20); }
  const ev1 = await page.evaluate(() => Module._kaw_web_mouse_events());
  if (ev1 <= ev0) fail('mouse moves did not reach the game');
  // ...but headless Chromium reports them as jumps there and back, so move
  // the pointer by a known amount through the same code path: 120 x 60
  // screen pixels right / down
  const sent0 = await page.evaluate(() => Module._kaw_web_mouse_sent());
  for (let i = 0; i < 20; i++) { await page.evaluate(() => Module._kaw_web_test_mouse(6, 3, 0)); await page.waitForTimeout(30); }
  await page.waitForTimeout(500);
  const sent = (await page.evaluate(() => Module._kaw_web_mouse_sent())) - sent0;
  // window pixels per game pixel, as the game reports it; game pixels are
  // shown 7:6 wide (the picture is 4:3 at 256 x 224)
  const gamePx = await page.evaluate(() => Module._kaw_web_game_px());
  const expect = 120 / (gamePx * 7 / 6) + 60 / gamePx;   // counts, x + y
  console.log('counts sent', sent, 'expected about', expect.toFixed(1));
  if (Math.abs(sent - expect) > 2.5) fail('the motion was not scaled to game pixels');
  const after = await shot(page);
  await page.screenshot({ path: path.join(out, 'web_mouse_2.png') });
  // the game's pointer moved: compare the area around it
  const d = await diff(page, before, after);
  console.log('picture change after moving the mouse:', d.toFixed(4));

  // unplug again
  // (a real browser's Esc ends pointer lock; Playwright's synthetic key doesn't)
  await page.evaluate(() => document.exitPointerLock());
  await page.waitForTimeout(300);
  await page.selectOption('#input', '0');
  await page.waitForTimeout(300);
  if (await page.evaluate(() => Module._kaw_web_mouse()) !== 0) fail('the toggle did not unplug the mouse');

  // plug it in again: a click captures the pointer again, and the page's
  // own path (mousemove's movementX / Y under pointer lock) moves the game's
  // pointer (synthetic events: headless Chromium has no real relative motion)
  await page.selectOption('#input', '1');
  await page.waitForTimeout(300);
  await page.mouse.click(box.x + box.width / 2, box.y + box.height / 3);
  await page.waitForTimeout(500);
  if (!await page.evaluate(() => document.pointerLockElement === document.getElementById('canvas'))) fail('plugged in again: clicking did not capture the pointer');
  const s0 = await page.evaluate(() => Module._kaw_web_mouse_sent());
  for (let i = 0; i < 20; i++) {
    await page.evaluate(() => document.getElementById('canvas').dispatchEvent(new MouseEvent('mousemove', { bubbles: true, movementX: 6, movementY: 3 })));
    await page.waitForTimeout(30);
  }
  const s1 = (await page.evaluate(() => Module._kaw_web_mouse_sent())) - s0;
  console.log('plugged in again: counts sent by the page', s1);
  if (Math.abs(s1 - expect) > 2.5) fail('plugged in again: the page did not move the game\'s pointer');
  await page.evaluate(() => document.exitPointerLock());
  if (logs.length) { console.log(logs.join('\n')); fail('page errors'); }
  await page.context().close();

  // the toggle on before the game starts: the game starts with the mouse in
  // (the joypad out), and a click captures the pointer
  const page2 = await (await browser.newContext({ viewport: { width: 1000, height: 1100 } })).newPage();
  page2.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  await page2.goto(url);
  await page2.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page2.evaluate(() => localStorage.clear());
  await page2.selectOption('#input', '1');
  await page2.setInputFiles('#file', rom);
  await page2.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  await page2.waitForTimeout(500);
  const early = await page2.evaluate(() => Module._kaw_web_mouse());
  console.log('mouse chosen before starting: plugged in', early);
  if (early !== 1) fail('the mouse chosen before starting was not plugged in');
  const box2 = await page2.locator('#canvas').boundingBox();
  await page2.mouse.click(box2.x + box2.width / 2, box2.y + box2.height / 3);
  await page2.waitForTimeout(500);
  if (!await page2.evaluate(() => document.pointerLockElement === document.getElementById('canvas'))) fail('mouse chosen before starting: clicking did not capture the pointer');

  if (logs.length) { console.log(logs.join('\n')); fail('page errors'); }
  await browser.close();
  server.close();
  console.log(ok ? 'WEB MOUSE TEST PASSED' : 'WEB MOUSE TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
