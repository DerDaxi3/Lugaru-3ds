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

banner = Image.new("RGBA", (256, 128), (40, 70, 40, 255))
draw = ImageDraw.Draw(banner)
draw.text((100, 50), "LUGARU 3DS", fill="white")
draw.text((100, 70), "Old 3DS" if version == "old" else "New 3DS", fill="white")
banner.save("banner.png")

with wave.open("banner.wav", "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050)
    w.writeframes(b"\0\0" * 11025)
