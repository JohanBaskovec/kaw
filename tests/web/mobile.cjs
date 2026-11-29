// Mobile web test: on-screen pad and speed control (Playwright, Pixel 7 emulation).
// usage: node tests/web/mobile.cjs <build-web dir> <rom> <out dir>
const { chromium, devices } = require('playwright');
const http = require('http');
const fs = require('fs');
const path = require('path');

const [dir, rom, out] = process.argv.slice(2);
const types = { '.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm' };
const server = http.createServer((req, res) => {
  const p = path.join(dir, req.url.split('?')[0] === '/' ? 'index.html' : req.url.split('?')[0]);
  fs.readFile(p, (err, data) => {
    if (err) { res.writeHead(404); res.end(); return; }
    res.writeHead(200, { 'Content-Type': types[path.extname(p)] || 'application/octet-stream' });
    res.end(data);
  });
});

let ok = true;
const fail = (m) => { console.log('FAIL: ' + m); ok = false; };

async function touchHold(cdp, page, selector, ms) {
  const b = await page.locator(selector).boundingBox();
  const p = { x: b.x + b.width / 2, y: b.y + b.height / 2 };
  await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [p] });
  await page.waitForTimeout(ms);
  await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
}

async function fps(page, seconds) {
  const a = await page.evaluate(() => Module._kaw_web_frame_count());
  await page.waitForTimeout(seconds * 1000);
  const b = await page.evaluate(() => Module._kaw_web_frame_count());
  return (b - a) / seconds;
}

(async () => {
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();

  // ---- phone, portrait ----
  const ctx = await browser.newContext({ ...devices['Pixel 7'] });
  const page = await ctx.newPage();
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  const padShown = await page.evaluate(() => getComputedStyle(document.getElementById('pad')).display);
  console.log('pad display on phone:', padShown);
  if (padShown === 'none') fail('pad hidden on a touch device');
  await page.setInputFiles('#file', rom);
  await page.waitForTimeout(9000);
  const cdp = await ctx.newCDPSession(page);
  for (let i = 0; i < 6; i++) { await touchHold(cdp, page, '[data-btn="START"]', 120); await page.waitForTimeout(700); }
  await page.waitForTimeout(6000);
  await page.screenshot({ path: path.join(out, 'mobile_portrait.png') });

  // D-pad: hold right, check the indicator lights up while held
  const b = await page.locator('#dpad').boundingBox();
  await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x: b.x + b.width - 15, y: b.y + b.height / 2 }] });
  await page.waitForTimeout(100);
  const lit = await page.evaluate(() => document.querySelector('.ind[data-dir="R"]').classList.contains('on'));
  await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
  console.log('d-pad right lit while held:', lit);
  if (!lit) fail('d-pad press not registered');

  // speed: x1 vs x2 frame rate
  const f1 = await fps(page, 3);
  await page.locator('#speed button[data-speed="20"]').tap();
  const f2 = await fps(page, 3);
  console.log(`frames per second: x1 ${f1.toFixed(1)}, x2 ${f2.toFixed(1)}`);
  if (f2 < f1 * 1.7) fail('x2 speed not reached');
  await page.locator('#speed button[data-speed="10"]').tap();

  // ---- phone, landscape ----
  await page.setViewportSize({ width: 915, height: 412 });
  await page.waitForTimeout(1500);
  await page.screenshot({ path: path.join(out, 'mobile_landscape.png') });
  const stage = await page.locator('#stage').boundingBox();
  console.log('landscape stage:', Math.round(stage.width), 'x', Math.round(stage.height));
  if (stage.height < 400) fail('game should fill the screen height in landscape');

  // ---- desktop: no pad ----
  const dctx = await browser.newContext({ viewport: { width: 1200, height: 900 } });
  const dpage = await dctx.newPage();
  await dpage.goto(url);
  await dpage.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  const dpad = await dpage.evaluate(() => getComputedStyle(document.getElementById('pad')).display);
  console.log('pad display on desktop:', dpad);
  if (dpad !== 'none') fail('pad shown on desktop');

  if (errors.length) { console.log('page errors:', errors); ok = false; }
  await browser.close();
  server.close();
  console.log(ok ? 'MOBILE WEB TEST PASSED' : 'MOBILE WEB TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
