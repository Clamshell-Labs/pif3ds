// Renders the pictures phone.js plays, from the 3D scene: node site/phone-frames.js (needs Playwright).
// Needs a finished build in build/site. Writes site/art/phone, or the folder given.
const {chromium} = require('playwright');
const fs = require('fs'), path = require('path'), http = require('http');
const site = path.join(__dirname, '../build/site'), out = process.argv[2] || path.join(__dirname, 'art/phone');
const OPENING = 48;  // as in phone.js

(async () => {
  // The splicer turns, so phone.js draws it live: leave it out of the pictures.
  const types = {js: 'text/javascript', json: 'application/json', html: 'text/html'};
  const server = http.createServer((q, r) => {
    if (q.url === '/blank.html') { r.setHeader('content-type', 'text/html'); r.end('<!DOCTYPE html>'); return; }
    let data = fs.readFileSync(path.join(site, q.url));
    if (q.url === '/model/splicer.json') data = JSON.stringify({...JSON.parse(data), i: ''});
    r.setHeader('content-type', types[q.url.split('.').pop()] || 'application/octet-stream');
    r.end(data);
  }).listen(0);
  const browser = await chromium.launch({args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader']});
  const page = await browser.newPage();
  await page.goto(`http://127.0.0.1:${server.address().port}/blank.html`);
  fs.mkdirSync(out, {recursive: true});
  const shots = [];
  for (let i = 0; i < OPENING; i++) shots.push([String(i).padStart(2, '0'), i % (OPENING - 1) ? .85 : 1.7, {open: i / (OPENING - 1)}]);
  shots.push(['menu', 1.7, {open: 1, on: 1}], ['title', 1.7, {open: 1, on: 1, title: 1}], ['game', 1.7, {open: 1, on: 1, title: 1, game: 1}]);
  const made = await page.evaluate(async (shots) => {
    const canvas = document.createElement('canvas');
    const view = await (await import('/viewer.js')).create(canvas);
    const list = [];
    let last = 0;
    for (const [name, scale, v] of shots) {
      if (scale !== last) { view.size(1, 1, 1); view.size(845, 740, scale); last = scale; }
      view.draw({on: 0, title: 0, game: 0, press: 0, s: 1, ...v}, 0);
      list.push([name, canvas.toDataURL('image/webp', .82)]);
    }
    return list;
  }, shots);
  let total = 0;
  for (const [name, url] of made) {
    const data = Buffer.from(url.split(',')[1], 'base64');
    total += data.length;
    fs.writeFileSync(path.join(out, name + '.webp'), data);
  }
  console.log(`${made.length} pictures, ${Math.round(total / 1024)} KB`);
  await browser.close();
  server.close();
})();
