// 国土地理院の標高タイル（テキスト版）から、現在地まわりの陰影起伏図を作る。
// 出力は 2bit パレット画像（0 = 海、1 = 海岸線、2 = 陸、3 = 日なた側の斜面）を詰めた配列。
// バックライトが消えても形がわかるよう、海岸線と斜面だけを明るい色にする。

var Z = 10;                 // 1 タイル = 256 x 256 点、1 点は約 150 m × cos(緯度)
var EXAGGERATION = 2;       // 起伏の強調
var PAD = 2;                // 画面の外側に余分に読む点数（斜面と海岸線の計算用）
var cache = {};             // 'z/x/y' -> Float32Array（海や欠測は NaN）。null は取得できなかったタイル
var cacheKeys = [];
var CACHE_MAX = 12;

function worldPixel(lat, lon) {
  var n = Math.pow(2, Z) * 256;
  var r = lat * Math.PI / 180;
  return {
    x: (lon + 180) / 360 * n,
    y: (1 - Math.log(Math.tan(r) + 1 / Math.cos(r)) / Math.PI) / 2 * n
  };
}

function parseTile(text) {
  var out = new Float32Array(256 * 256);
  var rows = text.split('\n');
  for (var y = 0; y < 256; y++) {
    var cols = (rows[y] || '').split(',');
    for (var x = 0; x < 256; x++) {
      var v = parseFloat(cols[x]);
      out[y * 256 + x] = isNaN(v) ? NaN : v;
    }
  }
  return out;
}

function remember(key, value) {
  if (!(key in cache)) {
    cacheKeys.push(key);
    if (cacheKeys.length > CACHE_MAX) { delete cache[cacheKeys.shift()]; }
  }
  cache[key] = value;
}

function fetchTile(get, tx, ty, cb) {
  var key = Z + '/' + tx + '/' + ty;
  if (key in cache) { cb(cache[key]); return; }
  get('https://cyberjapandata.gsi.go.jp/xyz/dem/' + key + '.txt', function (status, text) {
    // 海だけのタイルは 404 になる
    var tile = status === 200 && text ? parseTile(text) : null;
    remember(key, tile);
    cb(tile);
  });
}

// get(url, cb(status, text)) は通信関数。size は画面の幅（正方形）。
// cb(err, bytes, info)。日本の外などで標高が1点も取れなければ err を返す。
function build(get, lat, lon, size, cb) {
  var c = worldPixel(lat, lon);
  var x0 = Math.floor(c.x - size / 2) - PAD, y0 = Math.floor(c.y - size / 2) - PAD;
  var x1 = x0 + size + 2 * PAD, y1 = y0 + size + 2 * PAD;
  var tx0 = Math.floor(x0 / 256), ty0 = Math.floor(y0 / 256);
  var tx1 = Math.floor((x1 - 1) / 256), ty1 = Math.floor((y1 - 1) / 256);
  var need = [];
  for (var ty = ty0; ty <= ty1; ty++) {
    for (var tx = tx0; tx <= tx1; tx++) { need.push([tx, ty]); }
  }
  var tiles = {}, left = need.length, found = 0;
  need.forEach(function (t) {
    fetchTile(get, t[0], t[1], function (tile) {
      tiles[t[0] + '/' + t[1]] = tile;
      if (tile) { found++; }
      if (--left === 0) {
        if (!found) { cb('no terrain'); return; }
        cb(null, render(tiles, x0, y0, size, lat), { tiles: need.length });
      }
    });
  });
}

// 2 点以内に陸があれば海岸線（太さ約 2 px）
function nearLand(elev, o, w) {
  for (var dy = -2; dy <= 2; dy++) {
    for (var dx = -2; dx <= 2; dx++) {
      if (dx * dx + dy * dy <= 5 && !isNaN(elev[o + dy * w + dx])) { return true; }
    }
  }
  return false;
}

function render(tiles, x0, y0, size, lat) {
  var w = size + 2 * PAD;
  var elev = new Float32Array(w * w);
  for (var y = 0; y < w; y++) {
    var gy = y0 + y, ty = Math.floor(gy / 256), py = gy - ty * 256;
    for (var x = 0; x < w; x++) {
      var gx = x0 + x, tx = Math.floor(gx / 256), px = gx - tx * 256;
      var tile = tiles[tx + '/' + ty];
      elev[y * w + x] = tile ? tile[py * 256 + px] : NaN;
    }
  }
  // 1 点の大きさ（m）
  var cell = 40075016.686 * Math.cos(lat * Math.PI / 180) / (Math.pow(2, Z) * 256);
  var k = EXAGGERATION / (2 * cell);
  var stride = Math.ceil(size / 4);
  var bytes = new Array(stride * size);
  for (var i = 0; i < bytes.length; i++) { bytes[i] = 0; }
  for (y = 0; y < size; y++) {
    for (x = 0; x < size; x++) {
      var o = (y + PAD) * w + (x + PAD);
      var e = elev[o], v;
      if (isNaN(e)) {
        v = nearLand(elev, o, w) ? 1 : 0;
      } else {
        var l = elev[o - 1], r = elev[o + 1], u = elev[o - w], d = elev[o + w];
        if (isNaN(l)) { l = e; }
        if (isNaN(r)) { r = e; }
        if (isNaN(u)) { u = e; }
        if (isNaN(d)) { d = e; }
        var dx = (r - l) * k, dy = (d - u) * k;
        // 北西からの光。平らなら 0.707
        var shade = (dx * 0.5 + dy * 0.5 + 0.7071) / Math.sqrt(dx * dx + dy * dy + 1);
        v = shade > 0.77 ? 3 : 2;
      }
      bytes[y * stride + (x >> 2)] |= v << (6 - 2 * (x & 3));
    }
  }
  return bytes;
}

module.exports = { build: build, worldPixel: worldPixel };
