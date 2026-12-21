var terrain = require('./terrain');

// エミュレータで試すときだけ位置を固定する（例: { lat: 41.80, lon: 140.73 }）
var TEST_POS = null;

var MAP_CHUNK_SIZE = 1000;
var MAP_MOVE_KM = 1.5;      // これ以上動いたら地形を作り直す
var STORE_KEY = 'terrain-v2';  // 画像の作り方を変えたら番号を上げる

// --- 天気コード変換 ---
function getCondition(code) {
    if (code === 0) return "SUNNY";
    if (code >= 1 && code <= 3) return "CLOUDY";
    if (code >= 45 && code <= 48) return "FOGGY";
    if (code >= 51 && code <= 67) return "RAINY";
    if (code >= 71 && code <= 77) return "SNOWY";
    if (code >= 80 && code <= 82) return "SHOWER";
    if (code >= 95) return "STORM";
    return "CLEAR";
}

// --- 送信は1通ずつ順番に ---
var sendQueue = [];
var sending = false;
function send(msg) {
    sendQueue.push(msg);
    if (!sending) { sendNext(); }
}
function sendNext() {
    var msg = sendQueue.shift();
    if (!msg) { sending = false; return; }
    sending = true;
    var tries = 0;
    var attempt = function () {
        Pebble.sendAppMessage(msg, sendNext, function () {
            if (++tries < 3) { setTimeout(attempt, 500); } else { sendNext(); }
        });
    };
    attempt();
}

// --- 起動・更新リクエストの受信 ---
Pebble.addEventListener('ready', function() {
    console.log('PebbleKit JS ready! Starting weather update process...');
    update();
});

Pebble.addEventListener('appmessage', function(e) {
    if (e.payload.REQUEST_UPDATE) {
        console.log('Received update request! Fetching new weather...');
        update();
    }
});

// --- メイン処理：GPSを取得して天気と地形を取得 ---
function update() {
    if (TEST_POS) { onPosition(TEST_POS.lat, TEST_POS.lon); return; }
    navigator.geolocation.getCurrentPosition(function(pos) {
        onPosition(pos.coords.latitude, pos.coords.longitude);
    }, function(err) {
        console.error('Location Error:', err);
        send({ 'WEATHER_STR': "LOC ERR" });
    }, {timeout: 15000, maximumAge: 60000});
}

function onPosition(lat, lon) {
    fetchWeatherAPI(lat, lon);
    updateTerrain(lat, lon);
}

// --- 天気を取得して送信 ---
function fetchWeatherAPI(lat, lon) {
    var url = 'https://api.open-meteo.com/v1/forecast?latitude=' + lat + '&longitude=' + lon +
        '&current=temperature_2m,weather_code&timezone=auto';
    var xhr = new XMLHttpRequest();

    xhr.onload = function () {
        var weatherString = "API ERR";
        if (this.status === 200 && this.responseText) {
            try {
                var json = JSON.parse(this.responseText);
                if (json && json.current) {
                    var cond = getCondition(json.current.weather_code);
                    var temp = Math.round(json.current.temperature_2m);
                    weatherString = cond + ' ' + temp + 'C';
                }
            } catch (e) { weatherString = "PARSE ERR"; }
        }

        // 天気・緯度・経度をPebbleへ送信
        send({
            'WEATHER_STR': weatherString,
            'LAT_STR': lat.toFixed(2),
            'LON_STR': lon.toFixed(2)
        });
    };

    xhr.onerror = function () { send({ 'WEATHER_STR': "CONN ERR" }); };
    xhr.open('GET', url);
    xhr.timeout = 10000;
    xhr.send();
}

// --- 地形 ---
function screenSize() {
    var info = Pebble.getActiveWatchInfo ? Pebble.getActiveWatchInfo() : null;
    var platform = info && info.platform;
    return { basalt: 144, chalk: 180, emery: 200, gabbro: 260 }[platform] || 144;
}

function httpGet(url, cb) {
    var xhr = new XMLHttpRequest();
    xhr.onload = function () { cb(this.status, this.responseText); };
    xhr.onerror = function () { cb(0, null); };
    xhr.ontimeout = function () { cb(0, null); };
    xhr.open('GET', url);
    xhr.timeout = 20000;
    xhr.send();
}

function distanceKm(lat1, lon1, lat2, lon2) {
    var dy = (lat2 - lat1) * 110.574;
    var dx = (lon2 - lon1) * 111.32 * Math.cos(lat1 * Math.PI / 180);
    return Math.sqrt(dx * dx + dy * dy);
}

function loadStored() {
    try { return JSON.parse(localStorage.getItem(STORE_KEY)); } catch (e) { return null; }
}

function updateTerrain(lat, lon) {
    var size = screenSize();
    var stored = loadStored();
    if (stored && stored.size === size && distanceKm(stored.lat, stored.lon, lat, lon) < MAP_MOVE_KM) {
        // ウォッチフェイスを開き直すと JS も起動し直すので、起動後に1回だけ送る
        if (!mapSent) { sendMap(size, stored.bytes); }
        return;
    }
    terrain.build(httpGet, lat, lon, size, function (err, bytes) {
        if (err) { console.log('Terrain: ' + err); return; }
        try {
            localStorage.setItem(STORE_KEY, JSON.stringify({ lat: lat, lon: lon, size: size, bytes: bytes }));
        } catch (e) { console.log('Terrain: cannot store'); }
        sendMap(size, bytes);
    });
}

var mapSent = false;
function sendMap(size, bytes) {
    mapSent = true;
    for (var o = 0; o < bytes.length; o += MAP_CHUNK_SIZE) {
        send({ 'MAP_W': size, 'MAP_OFFSET': o, 'MAP_CHUNK': bytes.slice(o, o + MAP_CHUNK_SIZE) });
    }
}
