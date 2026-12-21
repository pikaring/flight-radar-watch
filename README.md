# FLIGHT RADAR

Pebble のウォッチフェイスです。レーダー画面の上に、時・分・日付を飛行機で表示します。レーダーの色はバッテリー残量で変わります。1.13 からは、現在地のまわりの地形をレーダーの下に表示します。

![Round 2 の画面（函館）](docs/preview-gabbro.png)

対応機種は Pebble Time（basalt）、Time Round（chalk）、Time 2（emery）、Round 2（gabbro）です。

## 表示

- 赤い飛行機：時。内側の円を回ります。
- 緑の飛行機：分と日付。日付の飛行機は外側の円の上半分を、月の初め（左）から終わり（右）へ進みます。
- 緑の扇形：秒。1分で1周します。
- 下の文字：現在地の緯度経度と天気。
- レーダーの円の色：バッテリー残量が30%未満で黄、10%未満で赤になります。
- 地形：海と湖は紺、山の日なた側の斜面は暗い緑青で表示します。画面の中心が現在地です。

## 地形の仕組み

1. スマホ側の JS（`src/pkjs/index.js`）が GPS で現在地を取ります。
2. `src/pkjs/terrain.js` が国土地理院の標高タイル（テキスト版、ズーム10）を取り、陰影起伏を計算して4色の画像にします。1ピクセルは約115 m で、Round 2 では画面の幅が約30 km です。
3. 画像を1000バイトずつウォッチに送ります。ウォッチ側（`src/c/main.c`）は 2bit パレットの画像として組み立て、レーダーの下に描きます。

ウォッチフェイスを開いたときと毎時0分に更新します。前回から1.5 km 以上動いていなければ、スマホに保存した画像を使い、標高データはダウンロードしません。作り直すときは1〜2 MB ほどダウンロードします。

標高タイルは日本国内だけです。海外では地形を表示せず、これまでどおりのレーダー表示になります。

## ビルド

```
pebble build
pebble install --emulator gabbro
```

エミュレータには GPS がありません。試すときは `src/pkjs/index.js` の `TEST_POS` に緯度経度を入れてください（例：`{ lat: 41.80, lon: 140.73 }`）。

地形の画像はパソコンでも作れます。

```
node tools/terrain-test.js 41.80 140.73 260 hako.bin
python3 tools/terrain-preview.py hako.bin 260 hako.png
```

## データの出典

- 標高：国土地理院 標高タイル（https://maps.gsi.go.jp/development/ichiran.html）
- 天気：Open-Meteo（https://open-meteo.com/、CC BY 4.0）
