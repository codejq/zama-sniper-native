"""Downloads the CC0 art used by the game into game/assets and builds the foliage cards.

Run once after cloning (and again if you change the list):
    py -3 tools/fetch_assets.py

Sources (all CC0, no attribution required; credited in CREDITS.md):
  * Poly Haven   https://polyhaven.com   textures and the sky HDRI
  * ambientCG    https://ambientcg.com   leaf scans (turned into leaf cluster cards)
  * The original Zama Sniper repo ships the Poly Haven rifle and the Quaternius
    characters; they are copied from ../zama-sniper if that checkout exists.
Needs Pillow:  py -3 -m pip install pillow
"""
import io
import json
import math
import os
import random
import shutil
import subprocess
import sys
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "game", "assets")
UA = {"User-Agent": "zama-sniper-native-asset-fetch"}

# name -> (Poly Haven asset id, maps wanted, resolution)
TEXTURES = {
    "ground_grass": ("aerial_grass_rock", ["Diffuse", "nor_gl"], "1k"),
    "ground_dirt": ("brown_mud_leaves_01", ["Diffuse", "nor_gl"], "1k"),
    "ground_rock": ("rock_face", ["Diffuse", "nor_gl"], "1k"),
    "ground_sand": ("coast_sand_rocks_02", ["Diffuse", "nor_gl"], "1k"),
    "wall_plaster": ("plastered_wall_04", ["Diffuse", "nor_gl"], "1k"),
    "roof_tiles": ("roof_tiles_14", ["Diffuse", "nor_gl"], "1k"),
    "wood_planks": ("wood_planks_grey", ["Diffuse", "nor_gl"], "1k"),
    "bark": ("pine_bark", ["Diffuse", "nor_gl"], "1k"),
    "metal": ("metal_plate", ["Diffuse", "nor_gl"], "1k"),
}
HDRI = ("kloofendal_48d_partly_cloudy_puresky", "2k")
LEAF_ZIP = "https://ambientcg.com/get?file=LeafSet024_1K-PNG.zip"


def get(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=120) as r:
        return r.read()


def save(rel, data):
    path = os.path.join(ASSETS, rel)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    print(f"  {rel} ({len(data) // 1024} KB)")


def fetch_textures():
    for name, (asset, maps, res) in TEXTURES.items():
        files = json.loads(get(f"https://api.polyhaven.com/files/{asset}"))
        for m in maps:
            url = files[m][res]["jpg"]["url"]
            suffix = "albedo" if m == "Diffuse" else "normal"
            save(f"textures/{name}_{suffix}.jpg", get(url))


def fetch_hdri():
    asset, res = HDRI
    files = json.loads(get(f"https://api.polyhaven.com/files/{asset}"))
    save("sky/sky.hdr", get(files["hdri"][res]["hdr"]["url"]))


def build_foliage_cards():
    """Leaf and needle cards, 1024 px. Many small leaves on visible twigs read as a real
    canopy up close; the outer leaves are lighter and the inner ones darker, so the
    cards carry some self-shadowing."""
    from PIL import Image, ImageDraw

    z = zipfile.ZipFile(io.BytesIO(get(LEAF_ZIP)))
    color = Image.open(io.BytesIO(z.read("LeafSet024_1K-PNG_Color.png"))).convert("RGB")
    alpha = Image.open(io.BytesIO(z.read("LeafSet024_1K-PNG_Opacity.png"))).convert("L")
    color.putalpha(alpha)
    # The scan is a 3x3 grid of single leaves; trim each to its bounding box.
    w, h = color.size
    leaves = []
    for j in range(3):
        for i in range(3):
            leaf = color.crop((i * w // 3, j * h // 3, (i + 1) * w // 3, (j + 1) * h // 3))
            box = leaf.getchannel("A").getbbox()
            if box:
                leaves.append(leaf.crop(box))

    rng = random.Random(7)
    size = 1024
    c = size / 2

    def tinted(leaf, scale, angle, shade, hue):
        lw, lh = max(2, int(leaf.width * scale)), max(2, int(leaf.height * scale))
        img = leaf.resize((lw, lh), Image.LANCZOS).rotate(angle, expand=True, resample=Image.BICUBIC)
        r, g, b, a = img.split()
        r = r.point(lambda v: min(255, int(v * shade * hue[0])))
        g = g.point(lambda v: min(255, int(v * shade * hue[1])))
        b = b.point(lambda v: min(255, int(v * shade * hue[2])))
        return Image.merge("RGBA", (r, g, b, a))

    # Broadleaf cluster: a branch fork with twigs, ~420 small leaves along them.
    card = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(card)
    twigs = []
    for k in range(7):
        a = -math.pi / 2 + rng.uniform(-1.25, 1.25)
        ln = rng.uniform(300, 440)
        x0, y0 = c + rng.uniform(-30, 30), size - 40
        x1, y1 = c + math.cos(a) * ln * 0.55, c + 120 + math.sin(a) * ln * 0.55
        x2, y2 = x1 + math.cos(a + rng.uniform(-0.4, 0.4)) * ln * 0.6, y1 + math.sin(a) * ln * 0.6
        d.line([(x0, y0), (x1, y1)], fill=(62, 48, 34, 255), width=7)
        d.line([(x1, y1), (x2, y2)], fill=(70, 54, 38, 255), width=4)
        twigs.append(((x0, y0), (x1, y1), (x2, y2)))
    hues = [(1.0, 1.0, 1.0), (1.08, 1.02, 0.85), (0.9, 1.0, 0.95), (1.12, 1.05, 0.75)]
    for i in range(420):
        (x0, y0), (x1, y1), (x2, y2) = rng.choice(twigs)
        t = rng.random()
        if t < 0.45:
            x, y = x0 + (x1 - x0) * (0.4 + t), y0 + (y1 - y0) * (0.4 + t)
        else:
            u = (t - 0.45) / 0.55
            x, y = x1 + (x2 - x1) * u, y1 + (y2 - y1) * u
        x += rng.gauss(0, 34)
        y += rng.gauss(0, 34)
        r = math.hypot(x - c, y - c) / (size / 2)
        if r > 0.94:
            continue
        shade = 0.55 + 0.5 * min(1.0, r + rng.uniform(-0.1, 0.25))   # darker inside
        hue = hues[rng.randrange(len(hues))] if rng.random() < 0.35 else hues[0]
        leaf = tinted(rng.choice(leaves[:6]), rng.uniform(0.2, 0.32), rng.uniform(0, 360), shade, hue)
        card.alpha_composite(leaf, (int(x - leaf.width / 2), int(y - leaf.height / 2)))
    save_png(card, "foliage/leaves_card.png")

    # Fir frond: a stem with side twigs carrying short, fine needles; tips lighter
    # (new growth), the stem side darker.
    card = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(card)

    def needles(x0, y0, x1, y1, count, length, light):
        base = math.atan2(y1 - y0, x1 - x0)
        for _ in range(count):
            t = rng.random()
            x, y = x0 + (x1 - x0) * t, y0 + (y1 - y0) * t
            for side in (-1, 1):
                ang = base + side * rng.uniform(0.6, 1.15) - 0.25 * side * t
                ln = length * rng.uniform(0.75, 1.15) * (1.0 - 0.35 * t)
                g = int(rng.randint(58, 100) * (0.8 + 0.45 * t * light))
                d.line([(x, y), (x + math.cos(ang) * ln, y + math.sin(ang) * ln)],
                       fill=(int(g * 0.36), g, int(g * 0.42), 255), width=2)

    d.line([(c, size - 16), (c, 20)], fill=(74, 54, 36, 255), width=9)
    for k in range(18):
        y = size - 70 - k * 52
        span = 430 * (1.0 - k / 19.5)
        for side in (-1, 1):
            x1 = c + side * span
            y1 = y - span * 0.3 + rng.uniform(-14, 14)
            d.line([(c, y), (x1, y1)], fill=(74, 54, 36, 255), width=4)
            needles(c, y, x1, y1, int(40 + span / 4), 30, 1.0)
    needles(c, size - 16, c, 20, 120, 34, 0.6)
    save_png(card, "foliage/needles_card.png")


def save_png(img, rel):
    buf = io.BytesIO()
    img.save(buf, "PNG", optimize=True)
    save(rel, buf.getvalue())


def dequantize(path):
    """Godot cannot import KHR_mesh_quantization; rewrite such files with plain floats."""
    with open(path, "rb") as f:
        data = f.read()
    if b"KHR_mesh_quantization" not in data[:200000]:
        return
    tmp = path + ".dq.glb"
    npx = "npx.cmd" if os.name == "nt" else "npx"
    subprocess.run([npx, "-y", "@gltf-transform/cli@4", "dequantize", path, tmp], check=True)
    os.replace(tmp, path)
    print(f"    dequantized {os.path.basename(path)}")


def copy_models():
    # The original game's repo ships the rifle and the people. Point ZAMA_SNIPER_DIR at
    # a checkout of it, or keep it next to this folder as ../zama-sniper.
    base_dir = os.environ.get("ZAMA_SNIPER_DIR") or os.path.join(os.path.dirname(ROOT), "zama-sniper")
    base = os.path.join(base_dir, "world", "public", "models")
    if not os.path.isdir(base):
        print("  (zama-sniper checkout not found: rifle and people stay as simple shapes)")
        return
    os.makedirs(os.path.join(ASSETS, "models"), exist_ok=True)
    for f in ("sniper-rifle.glb", "human-male.glb", "human-female.glb", "human-anims.glb"):
        dst = os.path.join(ASSETS, "models", f)
        shutil.copy(os.path.join(base, f), dst)
        print(f"  models/{f}")
        dequantize(dst)


if __name__ == "__main__":
    os.makedirs(ASSETS, exist_ok=True)
    if "--cards" in sys.argv:
        build_foliage_cards()
        sys.exit(0)
    print("Textures:"); fetch_textures()
    print("Sky:"); fetch_hdri()
    print("Foliage cards:"); build_foliage_cards()
    print("Models:"); copy_models()
    print("Done. Open the project in Godot once so it imports the new files.")
