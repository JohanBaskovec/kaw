// The SNES Mouse in faithful mode (web build, headless Chromium via Playwright).
// usage: node tests/web/faithful_mouse.cjs <build-web dir> <rom> <out dir>
// Starts in faithful mode (the original game only), plays into level 1 with
// the joypad, plugs the SNES Mouse in, captures the pointer and checks the
// original's scrolling: the right button held with the pointer pushed
// against the screen's left edge scrolls the view left (camera dp $9E) and
// keeps scrolling while the button stays held; releasing it brings the
// view back to the leader; the top edge scrolls up (dp $A2).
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
  const page = await (await browser.newContext({ viewport: { width: 1000, height: 1100 } })).newPage();
  const logs = [];
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  let ok = true;
  const fail = (m) => { console.log('FAIL: ' + m); ok = false; };
  const peek = (a) => page.evaluate((a) => Module._kaw_web_peek16(a), a);
  const cam = async () => [await peek(0x9E), await peek(0xA2)];
  const ptr = async () => [await peek(0x1FBD), await peek(0x1FBF)];
  // mouse motion through the page's own path: mousemove events under
  // pointer lock (movementX / Y, CSS pixels), with no buttons in e.buttons
  // as headless Chromium sends them; the buttons are real presses
  // (page.mouse.down / up), which the page keeps
  const move = async (dx, dy, n) => {
    for (let i = 0; i < n; i++) {
      await page.evaluate(([x, y]) => document.getElementById('canvas').dispatchEvent(new MouseEvent('mousemove', { bubbles: true, movementX: x, movementY: y })), [dx, dy]);
      await page.waitForTimeout(16);
    }
  };


  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.evaluate(() => localStorage.clear());
  await page.check('#faithful');
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  await page.evaluate(() => Module._kaw_web_set_speed(30));
  // Start through the title and the level's screens, as the other tests do
  for (;;) {
    const f = await page.evaluate(() => Module._kaw_web_frame_count());
    if (f > 1600) break;
    const press = f >= 700 && f <= 1280 && (Math.floor(f) - 700) % 40 < 3;
    await page.evaluate((p) => Module._kaw_web_set_buttons(p ? 1 << 12 : 0), press);
    await page.waitForTimeout(5);
  }
  await page.evaluate(() => { Module._kaw_web_set_buttons(0); Module._kaw_web_set_speed(10); });
  await page.waitForTimeout(1500);
  if (!await page.evaluate(() => Module._kaw_web_in_level())) fail('not in a level');

  await page.selectOption('#input', '1');
  await page.waitForTimeout(300);
  if (await page.evaluate(() => Module._kaw_web_mouse()) !== 1) fail('the SNES Mouse is not plugged in');
  const box = await page.locator('#canvas').boundingBox();
  await page.mouse.click(box.x + box.width / 2, box.y + box.height / 3);   // capture
  await page.waitForTimeout(800);
  if (!await page.evaluate(() => document.pointerLockElement === document.getElementById('canvas'))) fail('no pointer lock');

  // the game paused by a Start press that landed in the level? (the
  // original pause: nothing moves) Press Start once more if the pointer
  // doesn't move.
  const p0 = await ptr();
  await move(-4, 0, 10);
  await page.waitForTimeout(300);
  if ((await ptr())[0] === p0[0]) {
    await page.evaluate(() => Module._kaw_web_set_buttons(1 << 12)); await page.waitForTimeout(150);
    await page.evaluate(() => Module._kaw_web_set_buttons(0)); await page.waitForTimeout(1500);
  }
  console.log('start: pointer', await ptr(), 'camera', await cam());

  // 1. right button held, the pointer pushed left: the view scrolls left
  const c0 = await cam();
  await page.mouse.down({ button: 'right' });
  await move(-12, 0, 60);
  const c1 = await cam(), p1 = await ptr();
  console.log('right held, pushed left: pointer', p1, 'camera', c1);
  await page.screenshot({ path: path.join(out, 'web_faithful_mouse_left.png') });
  if (!(c1[0] < c0[0])) fail('the right button held at the left edge did not scroll the view left');
  if (p1[0] > 0x0D) fail('the pointer was not kept at the left edge');
  // 2. still held, no motion: it keeps scrolling (the original resets the
  // pointer to x 8, inside its edge of $0D)
  await move(0, 0, 30);
  const c2 = await cam();
  console.log('still held: camera', c2);
  if (!(c2[0] < c1[0])) fail('the view did not keep scrolling with the button held');
  // 3. a quick move back right (more than 5 counts a frame) takes the
  // pointer off the edge and stops it
  await move(40, 0, 6);
  await move(0, 0, 10);
  const c3a = await cam(); await move(0, 0, 20); const c3 = await cam(), p3 = await ptr();
  console.log('flicked back right: pointer', p3, 'camera', c3a, '->', c3);
  if (p3[0] <= 0x0D || c3[0] !== c3a[0]) fail('a quick move away from the edge did not stop the scrolling');
  // 4. released: the view goes back to the leader
  await page.mouse.up({ button: 'right' });
  await move(0, 0, 90);
  const c4 = await cam();
  console.log('released: camera', c4);
  if (!(c4[0] > c3[0])) fail('releasing the right button did not bring the view back');
  // 5. the top edge
  const c5 = await cam();
  await page.mouse.down({ button: 'right' });
  await move(0, -12, 40);
  const c6 = await cam();
  console.log('right held, pushed up: pointer', await ptr(), 'camera', c6);
  if (!(c6[1] < c5[1] || c6[1] >= 0xFF00)) fail('the right button held at the top edge did not scroll the view up');
  await page.mouse.up({ button: 'right' });
  await move(0, 0, 30);

  await page.evaluate(() => document.exitPointerLock());
  if (logs.length) { console.log(logs.join('\n')); fail('page errors'); }
  await browser.close();
  server.close();
  console.log(ok ? 'FAITHFUL MOUSE TEST PASSED' : 'FAITHFUL MOUSE TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
