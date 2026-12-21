# terrain-test.js の出力を色を変えて並べる: python3 tools/terrain-preview.py 入力 画面の幅 出力.png
import sys, math
from PIL import Image, ImageDraw
src, size, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
data = open(src, 'rb').read()
stride = (size + 3) // 4
idx = [[(data[y*stride + x//4] >> (6 - 2*(x % 4))) & 3 for x in range(size)] for y in range(size)]
pals = {
 'A navy / olive relief': [(0,0,85),(0,0,0),(0,0,0),(85,85,0)],
 'B navy / teal relief': [(0,0,85),(0,0,0),(0,0,0),(0,85,85)],
 'C navy / gray relief': [(0,0,85),(0,0,0),(0,0,0),(85,85,85)],
 'D navy / 2-step teal': [(0,0,85),(0,0,0),(0,0,0),(0,85,85)],
}
tiles = []
for name, pal in pals.items():
    im = Image.new('RGB', (size, size))
    px = im.load()
    for y in range(size):
        for x in range(size):
            px[x, y] = pal[idx[y][x]]
    d = ImageDraw.Draw(im)
    for i in range(9):
        p = size * i // 8
        d.line([(p, 0), (p, size)], fill=(170, 0, 0)); d.line([(0, p), (size, p)], fill=(170, 0, 0))
    r = size // 2
    for i in range(1, 5):
        rr = r // 4 * i
        d.ellipse([r-rr, r-rr, r+rr, r+rr], outline=(0, 85, 0), width=2)
    d.text((4, 4), name, fill=(255, 255, 255))
    tiles.append(im)
sheet = Image.new('RGB', (2*size+10, 2*size+10), (40, 40, 40))
for i, im in enumerate(tiles):
    sheet.paste(im, ((i % 2)*(size+10), (i//2)*(size+10)))
sheet.save(out)
