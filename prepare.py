import os, sys, wave
from PIL import Image, ImageDraw

version, repo, out = sys.argv[1:4]
n, label = (48, "Profil: alter 3DS") if version == "old" else (96, "Profil: New 3DS")

found = sorted(os.path.join(d, f) for d, _, fs in os.walk(os.path.join(repo, "Data"))
               for f in fs if "heightmap" in f.lower() and f.lower().endswith((".png", ".jpg")))
print("Gefundene Hoehenkarten:", found)
if not found:
    sys.exit("Keine Hoehenkarte gefunden. Texturen: %s" % os.listdir(os.path.join(repo, "Data", "Textures")))

img = Image.open(found[0]).convert("RGB").getchannel("R").resize((n + 1, n + 1), Image.BILINEAR)
with open(out, "w") as f:
    f.write('#define N %d\n#define PROFILE "%s"\n' % (n, label))
    f.write("static const unsigned char hmap[] = {%s};\n" % ",".join(map(str, img.tobytes())))

# Turner: .solid ist big-endian: v, t, Punkte, je Dreieck 6 Shorts (Index 0,2,4) + 6 UV-Floats
import struct, glob
def load_turner():
    files = glob.glob(os.path.join(repo, "Data", "Models", "*"))
    print("Modelle:", sorted(map(os.path.basename, files)))
    path = [f for f in files if os.path.basename(f).lower() == "body.solid"]
    if not path: return [], "Body.solid fehlt"
    d = open(path[0], "rb").read()
    nv, nt = struct.unpack_from(">hh", d, 0)
    print("Body.solid:", len(d), "Bytes,", nv, "Punkte,", nt, "Dreiecke")
    if nv <= 0 or nt <= 0 or 4 + 12 * nv + 36 * nt > len(d): return [], "Format passt nicht (Groesse)"
    v = [struct.unpack_from(">3f", d, 4 + 12 * i) for i in range(nv)]
    tris = [struct.unpack_from(">6h", d, 4 + 12 * nv + 36 * i)[::2] for i in range(nt)]
    if any(i < 0 or i >= nv for t in tris for i in t): return [], "Format passt nicht (Index)"
    lo = [min(c) for c in zip(*v)]; hi = [max(c) for c in zip(*v)]
    print("Ausdehnung:", lo, hi)
    scale = 2.5 / max(hi[1] - lo[1], 1e-6)
    out = []
    for t in tris:
        q = [((v[i][0] - (lo[0] + hi[0]) / 2) * scale, (v[i][1] - lo[1]) * scale,
              (v[i][2] - (lo[2] + hi[2]) / 2) * scale) for i in t]
        a = [q[1][k] - q[0][k] for k in range(3)]; b = [q[2][k] - q[0][k] for k in range(3)]
        n = (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])
        l = sum(c * c for c in n) ** 0.5 or 1
        uv = struct.unpack_from(">6f", d, 4 + 12 * nv + 36 * tris.index(t) + 12)
        light = 0.55 + 0.45 * abs((n[0] * 0.3 + n[1] * 0.8 + n[2] * 0.5) / l)
        out += [q[k] + (light, light, light, uv[k], uv[3 + k]) for k in range(3)]
    return out, "OK"

# Originaltexturen: 128x128 RGB565 im Kachelformat des 3DS
texdir = os.path.join(repo, "Data", "Textures")
names = sorted(os.listdir(texdir))
print("Texturen:", names)
def pick(words):
    for w in words:
        for f in names:
            if w in f.lower() and f.lower().endswith((".png", ".jpg")) and "height" not in f.lower():
                return f
def texture(var, words, fallback):
    f = pick(words)
    print(var, "->", f)
    img = Image.open(os.path.join(texdir, f)).convert("RGB") if f else Image.new("RGB", (8, 8), fallback)
    img = img.resize((128, 128), Image.BILINEAR).transpose(Image.FLIP_TOP_BOTTOM)
    data = [0] * (128 * 128)
    for y in range(128):
        for x in range(128):
            m = sum((((x >> b) & 1) << (2 * b)) | (((y >> b) & 1) << (2 * b + 1)) for b in range(3))
            r, g, b = img.getpixel((x, y))
            data[((y >> 3) * 16 + (x >> 3)) * 64 + m] = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
    return "static const unsigned short %s[] = {%s};\n" % (var, ",".join(map(str, data))), f or "keine"

ground_c, ground_name = texture("groundTex", ["grassdirt", "grass", "ground", "dirt", "snow"], (90, 110, 60))
fur_c, fur_name = texture("furTex", ["furbrown", "fur3", "fur"], (150, 120, 90))
sky = pick(["skybox(front)", "skyfront", "front", "sky"])
r, g, b = Image.open(os.path.join(texdir, sky)).convert("RGB").resize((1, 1)).getpixel((0, 0)) if sky else (128, 176, 224)

verts, status = load_turner()
print("Turner:", status)
with open(out, "a") as f:
    f.write(ground_c + fur_c)
    f.write('#define SKY_COLOR 0x%02X%02X%02XFFu\n#define ASSETS "Boden: %s\\nFell: %s"\n' % (r, g, b, ground_name, fur_name))
    f.write('#define TURNER_COUNT %d\n#define TURNER_STATUS "%s"\n' % (len(verts), status))
    f.write("static const float turner[][8] = {%s};\n" % ",".join(
        "{%s}" % ",".join("%.4ff" % c for c in x) for x in (verts or [(0.0,) * 8])))

banner = Image.new("RGBA", (256, 128), (40, 70, 40, 255))
draw = ImageDraw.Draw(banner)
draw.text((100, 50), "LUGARU 3DS", fill="white")
draw.text((100, 70), "Old 3DS" if version == "old" else "New 3DS", fill="white")
banner.save("banner.png")

with wave.open("banner.wav", "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050)
    w.writeframes(b"\0\0" * 11025)

# Originalsounds nach PCM16 mono wandeln
import shutil, subprocess, array
if not shutil.which("ffmpeg"):
    subprocess.run(["apt-get", "install", "-y", "ffmpeg"], check=False, stdout=subprocess.DEVNULL)
sounds = sorted(glob.glob(os.path.join(repo, "Data", "Sounds", "*")))
print("Sounds:", [os.path.basename(f) for f in sounds])
def sound(var, words):
    hit = [f for w in words for f in sounds if w in os.path.basename(f).lower()]
    raw = b""
    if hit and shutil.which("ffmpeg"):
        raw = subprocess.run(["ffmpeg", "-v", "error", "-i", hit[0], "-t", "1", "-f", "s16le",
                              "-ac", "1", "-ar", "22050", "-"], capture_output=True).stdout
    print(var, "->", hit[0] if raw else "stumm")
    pcm = array.array("h", raw).tolist()
    return "static const short %s[] = {%s};\n#define %s_LEN %d\n" % (var, ",".join(map(str, pcm or [0])), var, len(pcm))
with open(out, "a") as f:
    f.write(sound("sndJump", ["jump", "whoosh"]) + sound("sndKick", ["thud", "kick", "hit", "land"]) + sound("sndHurt", ["break", "land", "thud"]))
