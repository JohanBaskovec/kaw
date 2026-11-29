// Web build smoke test (headless Chromium via Playwright).
// usage: node tests/web/smoke.cjs <build-web dir> <rom> <out dir>
// Serves the build, picks the ROM in the page, checks the game draws frames,
// then reloads and checks the ROM was remembered (IndexedDB) and Play works.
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

async function canvasStats(page) {
  // The canvas is WebGL, whose pixels can't be read back after presenting, so
  // measure a screenshot of the element instead: average brightness, colours.
  const png = await page.locator('#canvas').screenshot();
  return page.evaluate(async (b64) => {
    const img = new Image();
    img.src = 'data:image/png;base64,' + b64;
    await img.decode();
    const t = document.createElement('canvas');
    t.width = img.width; t.height = img.height;
    const g = t.getContext('2d');
    g.drawImage(img, 0, 0);
    const d = g.getImageData(0, 0, t.width, t.height).data;
    let sum = 0; const colors = new Set();
    for (let i = 0; i < d.length; i += 16) { sum += d[i] + d[i + 1] + d[i + 2]; colors.add((d[i] << 16) | (d[i + 1] << 8) | d[i + 2]); }
    return { w: t.width, h: t.height, avg: Math.round(sum / (d.length / 16) / 3), colors: colors.size };
  }, png.toString('base64'));
}

(async () => {
  await new Promise((r) => server.listen(0, r));
  const url = `http://127.0.0.1:${server.address().port}/`;
  const browser = await chromium.launch();
  const context = await browser.newContext({ viewport: { width: 1000, height: 1100 } });
  const page = await context.newPage();
  const logs = [];
  page.on('console', (m) => logs.push(m.text()));
  page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
  let ok = true;
  const fail = (m) => { console.log('FAIL: ' + m); ok = false; };

  await page.goto(url);
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  console.log('prompt:', await page.textContent('#prompt'));
  await page.setInputFiles('#file', rom);
  await page.waitForSelector('#overlay[hidden]', { state: 'attached', timeout: 10000 });
  await page.waitForTimeout(12000);   // ~12 s: the title screen should be up
  let st = await canvasStats(page);
  console.log('after picking ROM:', JSON.stringify(st));
  if (st.colors < 8) fail('canvas looks blank');
  await page.screenshot({ path: path.join(out, 'web_title.png') });

  // press Start a few times to get into the game
  for (let i = 0; i < 6; i++) { await page.keyboard.down('Enter'); await page.waitForTimeout(80); await page.keyboard.up('Enter'); await page.waitForTimeout(700); }
  await page.waitForTimeout(8000);
  st = await canvasStats(page);
  console.log('after Start:', JSON.stringify(st));
  if (st.colors < 100) fail('gameplay screen expected after pressing Start');
  await page.screenshot({ path: path.join(out, 'web_game.png') });

  // reload: the ROM should be remembered
  await page.reload();
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  const prompt = await page.textContent('#prompt');
  console.log('after reload:', prompt);
  if (!/ready/.test(prompt)) fail('ROM not remembered after reload');
  await page.click('#play');
  await page.waitForTimeout(6000);
  st = await canvasStats(page);
  console.log('after Play:', JSON.stringify(st));
  if (st.colors < 8) fail('canvas blank after Play');

  // a wrong file must be rejected with a message
  await page.reload();
  await page.waitForSelector('#actions:not([hidden])', { timeout: 20000 });
  await page.click('#forget');
  const bogus = path.join(out, 'not_a_rom.sfc');
  fs.writeFileSync(bogus, Buffer.alloc(0x80000, 0x42));
  await page.setInputFiles('#file', bogus);
  await page.waitForTimeout(500);
  const m = await page.textContent('#msg');
  console.log('wrong file message:', m);
  if (!/isn't/.test(m)) fail('wrong ROM not rejected');

  const errors = logs.filter((l) => /PAGEERROR|abort|exception/i.test(l));
  if (errors.length) { console.log('console errors:', errors.slice(0, 5)); ok = false; }
  await browser.close();
  server.close();
  console.log(ok ? 'WEB SMOKE TEST PASSED' : 'WEB SMOKE TEST FAILED');
  process.exit(ok ? 0 : 1);
})();
