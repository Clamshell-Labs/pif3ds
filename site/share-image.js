// Makes the picture that chat apps and social sites show for a link: node site/share-image.js (needs Playwright).
// Needs a finished build in build/site. Writes site/art/share-battle.jpg, or the file given.
// Apps keep old pictures for a long time: when it changes, give it a new name here and in both index.html files.
const {chromium} = require('playwright');
const fs = require('fs'), path = require('path'), http = require('http');
const site = path.join(__dirname, '../build/site'), out = process.argv[2] || path.join(__dirname, 'art/share-battle.jpg');
const PAGE = `<!DOCTYPE html><style>
@font-face{font-family:Nunito;font-weight:200 1000;src:url(fonts/nunito.woff2)}
body{margin:0;width:1200px;height:630px;overflow:hidden;position:relative;color:#fff;font:800 40px/1.15 Nunito;
  background:radial-gradient(circle at 70% 45%,#2b8f9d,#0f4f60 55%,#0b2f3f)}
img{position:absolute;left:44px;top:128px;width:370px}
p{position:absolute;left:44px;top:420px;width:370px;margin:0;text-align:center}
canvas{position:absolute;left:400px;top:-42px;width:820px;height:860px;filter:drop-shadow(0 18px 30px rgb(0 0 0/.45))}
</style><canvas></canvas><img src="art/logo.png"><p>An unofficial port<br>for the New 3DS</p>`;

(async () => {
  const types = {js: 'text/javascript', json: 'application/json', html: 'text/html'};
  const server = http.createServer((q, r) => {
    r.setHeader('content-type', types[q.url.split('.').pop()] || 'application/octet-stream');
    r.end(q.url === '/share.html' ? PAGE : fs.readFileSync(path.join(site, q.url)));
  }).listen(0);
  const browser = await chromium.launch({args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader']});
  const page = await browser.newPage({viewport: {width: 1200, height: 630}});
  await page.goto(`http://127.0.0.1:${server.address().port}/share.html`);
  await page.evaluate(async () => {
    const view = await (await import('/viewer.js')).create(document.querySelector('canvas'));
    view.size(820, 860, 2);
    view.draw({open: 1, on: 1, title: 1, game: 1, press: 0, s: 1.2}, 0);
    await new Promise(requestAnimationFrame);
    await document.fonts.ready;
  });
  await page.screenshot({path: out, type: 'jpeg', quality: 88});
  console.log(`${out}, ${Math.round(fs.statSync(out).size / 1024)} KB`);
  await browser.close();
  server.close();
})();
