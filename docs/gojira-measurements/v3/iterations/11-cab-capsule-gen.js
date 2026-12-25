// 11-cab-capsule: IRs of Darwin's Cat Guitar Cab Builder (computed, CC BY 4.0) at several mic angles.
// The same public page and worker as 11-cab-positions-gen.js, with the ANGLE input. Everything is computed on this machine.
// node 11-cab-capsule-gen.js PLAYWRIGHT_CORE_DIR OUT_DIR X,X,.. CM,CM,.. MIC,MIC,.. DEG,DEG,..
// The page offers 0 to 60 degrees, turned toward the centre.
const { chromium } = require(process.argv[2]);
const fs = require('fs'), path = require('path');
const [out, xs, cms] = process.argv.slice(3, 6);
const mics = (process.argv[6] || 'sm57,e906,md421,re20,u87,ribbon').split(',');
const names = { sm57: 'SM57', e906: 'e906', md421: 'MD421', re20: 'RE20', u87: 'U87', ribbon: 'RIBB' };
const toml = (mic, x, cm, ang) => `cabir = 1
box = "4x12-closed"
back = "closed"
horn = true
horn_db = 0
blend = 0.350
align = false
invert = false

[mic.a]
on = true
model = "${mic}"
x = ${(x === 0 ? 0 : -x).toFixed(3)}
y = 0.000
distance = ${(cm / 100).toFixed(3)}
angle = ${ang.toFixed(1)}

[mic.b]
on = false
model = "u87"
x = 0.400
y = 0.000
distance = 0.250
angle = 0.0
shift = 0.000
`;
(async () => {
  fs.mkdirSync(out, { recursive: true });
  const browser = await chromium.launch();
  const page = await browser.newPage();
  await page.goto('https://darwinscat.com/audio-tools/guitar-cab-builder', { waitUntil: 'load' });
  await page.evaluate(async () => {
    const root = document.querySelector('[data-cab-ir-generator]');
    const attr = n => new URL(root.querySelector(`[data-${n}]`)?.getAttribute(`data-${n}`) ?? root.getAttribute(`data-${n}`), location.href).href;
    const worker = new Worker(attr('worker'), { type: 'module' });
    const waiting = new Map();
    let seq = 0;
    worker.onmessage = e => waiting.get(e.data.seq)(e.data);
    window.ask = message => new Promise(done => { waiting.set(++seq, done); worker.postMessage({ seq, ...message }); });
    const ready = await window.ask({ kind: 'load', glue: attr('glue'), wasm: attr('wasm'), catalog: 'guitar', table: attr('table') });
    if (ready.kind !== 'ready') throw new Error(JSON.stringify(ready));
  });
  for (const mic of mics)
    for (const x of xs.split(',').map(Number))
      for (const cm of cms.split(',').map(Number))
      for (const ang of (process.argv[7] || '0').split(',').map(Number)) {
        const file = path.join(out, `${names[mic]}-x${Math.round(x * 100)}-d${cm}-a${ang}.wav`);
        if (fs.existsSync(file)) continue;
        const bytes = await page.evaluate(async text => {
          const r = await window.ask({ kind: 'wav', toml: text, rate: 96000, bits: 24, samples: 0 /* FULL: 100 ms */ });
          if (r.kind !== 'wav') throw new Error(JSON.stringify(r));
          return Array.from(r.wav);
        }, toml(mic, x, cm, ang));
        fs.writeFileSync(file, Buffer.from(bytes));
      }
  await browser.close();
})();
