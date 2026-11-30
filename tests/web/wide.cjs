// Widescreen test for the web build (headless Chromium via Playwright).
// usage: node tests/web/wide.cjs <build-web dir> <rom> <out dir>
// Plays into a level with widescreen on (the default), checks the picture
// fills the 16:9 stage with level graphics in its side columns, then turns
// widescreen off and checks the stage is 4:3 again.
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

// colours and brightness of a vertical strip of the canvas (fractions of its width)
async function strip(page, x0, x1) {
  const png = await page.locator('#canvas').screenshot();
  return page.evaluate(async ([b64, x0, x1]) => {
    const img = new Image();
    img.src = 'data:image/png;base64,' + b64;
    await img.decode();
    const t = document.createElement('canvas');
    t.width = img.width; t.height = img.height;
    const g = t.getContext('2d');
    g.drawImage(img, 0, 0);
    const a = Math.floor(x0 * t.width), b = Math.max(a + 1, Math.floor(x1 * t.width));
    const h = Math.floor(t.height * 0.7);              // above the status bar
    const d = g.getImageData(a, 0, b - a, h).data;
    let sum = 0; const colors = new Set();
    for (let i = 0; i < d.length; i += 4) { sum += d[i] + d[i + 1] + d[i + 2]; colors.add((d[i] << 16) | (d[i + 1] << 8) | d[i + 2]); }
    return { w: t.width, h: t.height, avg: Math.round(sum / (d.length / 4) / 3), colors: colors.size };
  }, [png.toString('base64'), x0, x1]);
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
  // run fast and press Start every 40 frames up to frame 1300, as tests/regress.sh
  // does, so a level is running
  await page.evaluate(() => Module._kaw_web_set_speed(30));
  for (;;) {
    const f = await page.evaluate(() => Module._kaw_web_frame_count());
    if (f > 1600) break;
    const press = f >= 700 && f <= 1300 && (Math.floor(f) - 700) % 40 < 3;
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
  await page.waitForTimeout(1500);

  const box = await page.locator('#stage').boundingBox();
  console.log('stage', Math.round(box.width), 'x', Math.round(box.height));
  if (Math.abs(box.width / box.height - 16 / 9) > 0.02) fail('stage is not 16:9 with widescreen on');
  const left = await strip(page, 0.0, 0.08), mid = await strip(page, 0.45, 0.55), right = await strip(page, 0.92, 1.0);
  console.log('wide: left', JSON.stringify(left), 'middle', JSON.stringify(mid), 'right', JSON.stringify(right));
  if (left.colors < 12 || left.avg < 10) fail('left side column has no picture');
  if (right.colors < 12 || right.avg < 10) fail('right side column has no picture');
  await page.screenshot({ path: path.join(out, 'web_wide.png') });

  await page.click('#wide');                         // widescreen off
  await page.waitForTimeout(800);
  const box2 = await page.locator('#stage').boundingBox();
  console.log('off: stage', Math.round(box2.width), 'x', Math.round(box2.height));
  if (Math.abs(box2.width / box2.height - 4 / 3) > 0.02) fail('stage is not 4:3 with widescreen off');
  const edge = await strip(page, 0.0, 0.03);
  console.log('off: left edge', JSON.stringify(edge));
  await page.screenshot({ path: path.join(out, 'web_wide_off.png') });

  if (logs.length) { console.log(logs.join('\n')); fail('page errors'); }
  await browser.close();
  server.close();
  console.log(ok ? 'WEB WIDESCREEN TEST PASSED' : 'WEB WIDESCREEN TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
