// Zoom test for the web build (headless Chromium via Playwright).
// usage: node tests/web/zoom.cjs <build-web dir> <rom> <out dir>
// Plays into a level, zooms out and in with the toolbar buttons, checks the
// zoom level follows, the picture is drawn at each zoom and the game keeps
// running at full speed.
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

async function stats(page) {
  const png = await page.locator('#canvas').screenshot();
  return page.evaluate(async (b64) => {
    const img = new Image();
    img.src = 'data:image/png;base64,' + b64;
    await img.decode();
    const t = document.createElement('canvas');
    t.width = img.width; t.height = img.height;
    const g = t.getContext('2d');
    g.drawImage(img, 0, 0);
    const d = g.getImageData(0, 0, t.width, Math.floor(t.height * 0.7)).data;
    let sum = 0; const colors = new Set();
    for (let i = 0; i < d.length; i += 16) { sum += d[i] + d[i + 1] + d[i + 2]; colors.add((d[i] << 16) | (d[i + 1] << 8) | d[i + 2]); }
    return { avg: Math.round(sum / (d.length / 16) / 3), colors: colors.size, hash: [...colors].slice(0, 50).reduce((a, c) => (a * 31 + c) >>> 0, 7) };
  }, png.toString('base64'));
}

async function fps(page) {
  const a = await page.evaluate(() => Module._kaw_web_frame_count());
  await page.waitForTimeout(2000);
  const b = await page.evaluate(() => Module._kaw_web_frame_count());
  return (b - a) / 2;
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
  await page.waitForTimeout(1500);

  const normal = await stats(page);
  console.log('zoom', await page.evaluate(() => Module._kaw_web_zoom_level()), JSON.stringify(normal), 'fps', await fps(page));
  await page.screenshot({ path: path.join(out, 'web_zoom_1.png') });

  for (let i = 0; i < 3; i++) await page.click('#zoom button[data-zoom="-1"]');
  await page.waitForTimeout(1500);
  const zo = await page.evaluate(() => Module._kaw_web_zoom_level());
  const s_out = await stats(page);
  const f_out = await fps(page);
  console.log('zoom', zo.toFixed(3), JSON.stringify(s_out), 'fps', f_out);
  if (Math.abs(zo - 0.512) > 0.01) fail('zoom out did not reach 0.512');
  if (s_out.colors < 12) fail('zoomed-out picture looks blank');
  if (f_out < 50) fail('zoomed out, the game runs slowly (' + f_out + ' fps)');
  await page.screenshot({ path: path.join(out, 'web_zoom_out.png') });

  for (let i = 0; i < 6; i++) await page.click('#zoom button[data-zoom="1"]');
  await page.waitForTimeout(1500);
  const zi = await page.evaluate(() => Module._kaw_web_zoom_level());
  const s_in = await stats(page);
  console.log('zoom', zi.toFixed(3), JSON.stringify(s_in), 'fps', await fps(page));
  if (Math.abs(zi - 1.953) > 0.01) fail('zoom in did not reach 1.953');
  if (s_in.colors < 12) fail('zoomed-in picture looks blank');
  if (s_in.hash === s_out.hash) fail('zoomed in and out look the same');
  await page.screenshot({ path: path.join(out, 'web_zoom_in.png') });

  await page.click('#zoom button[data-zoom="0"]');
  await page.waitForTimeout(1500);
  const z1 = await page.evaluate(() => Module._kaw_web_zoom_level());
  console.log('back to', z1);
  if (z1 !== 1) fail('1x did not return to normal size');

  if (logs.length) { console.log(logs.join('\n')); fail('page errors'); }
  await browser.close();
  server.close();
  console.log(ok ? 'WEB ZOOM TEST PASSED' : 'WEB ZOOM TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
