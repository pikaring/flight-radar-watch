// terrain.js をパソコンで試す: node tools/terrain-test.js 緯度 経度 画面の幅 出力ファイル
const https = require('https');
const t = require(process.argv[6] || '../src/pkjs/terrain.js');
function get(url, cb) {
  https.get(url, res => { let s = ''; res.setEncoding('utf8'); res.on('data', d => s += d); res.on('end', () => cb(res.statusCode, s)); })
    .on('error', () => cb(0, null));
}
const [lat, lon, size, out] = [parseFloat(process.argv[2]), parseFloat(process.argv[3]), parseInt(process.argv[4]), process.argv[5]];
t.build(get, lat, lon, size, (err, bytes, info) => {
  if (err) { console.log('ERR', err); return; }
  require('fs').writeFileSync(out, Buffer.from(bytes)); console.log('ok', bytes.length, info);
});
