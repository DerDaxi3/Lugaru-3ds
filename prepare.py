import os, sys, wave, glob, json, math, struct
from PIL import Image, ImageDraw
version, repo, out = sys.argv[1:4]
n, label = (56, "Profil: alter 3DS") if version == "old" else (80, "Profil: New 3DS")
D = os.path.join(repo, "Data")

# --- Vektoren wie im Original (glRotatef) ---
def ry(v, a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return (c*v[0]+s*v[2], v[1], -s*v[0]+c*v[2])
def rz(v, a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return (c*v[0]-s*v[1], s*v[0]+c*v[1], v[2])
def add(a, b): return tuple(x+y for x, y in zip(a, b))
def sub(a, b): return tuple(x-y for x, y in zip(a, b))
def mul(a, s): return tuple(x*s for x in a)
def cross(a, b): return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])
def norm(a):
    l = math.sqrt(sum(x*x for x in a))
    return mul(a, 1/l) if l else a
clamp = lambda x: max(-1.0, min(1.0, x))

def solid(name):
    d = open(os.path.join(D, "Models", name), "rb").read()
    nv, nt = struct.unpack_from(">hh", d, 0)
    v = [struct.unpack_from(">3f", d, 4+12*i) for i in range(nv)]
    tris = []
    for i in range(nt):
        o = 4+12*nv+36*i
        tris.append((struct.unpack_from(">6h", d, o)[::2], struct.unpack_from(">6f", d, o+12)))
    return v, tris

# --- Skelett (Skeleton::Load) ---
def skeleton(name="BasicFigure"):
    d = open(os.path.join(D, "Skeleton", name), "rb").read(); o = [0]
    def rd(f):
        r = struct.unpack_from(">"+f, d, o[0]); o[0] += struct.calcsize(">"+f); return r
    joints = []
    for _ in range(rd("i")[0]):
        j = rd("5f2bi2b2ibi"); joints.append(dict(pos=j[0:3], label=j[10], lower=j[12]))
    muscles = []
    for _ in range(rd("i")[0]):
        m = rd("5f2i"); verts = [rd("i")[0] for _ in range(m[6])]
        _, p1 = rd("bi"); muscles.append((verts, p1, rd("i")[0]))
    return joints, muscles, rd("3i"), rd("3i")

joints, muscles, fj, lfj = skeleton()
body_v, body_t = solid("Body.solid")
body_v = [(x*.04, -y*.04, -z*.04) for x, y, z in body_v]
owner = [0]*len(body_v)
for mi, m in enumerate(muscles):
    for i in m[0]:
        if i < len(body_v): owner[i] = mi

def rotations(P):
    """FindForwards + FindRotationMuscle"""
    by = {j["label"]: P[i] for i, j in enumerate(joints)}
    fwd = norm(cross(sub(P[fj[1]], P[fj[0]]), sub(P[fj[2]], P[fj[0]])))
    low = norm(cross(sub(P[lfj[1]], P[lfj[0]]), sub(P[lfj[2]], P[lfj[0]])))
    def arm(sh, el, wr): return norm(add(sub(by[el], mul(add(by[sh], by[wr]), .5)), mul(fwd, .4)))
    def leg(hp, kn, an): return norm(add(sub(mul(add(by[hp], by[an]), .5), by[kn]), mul(low, .4)))
    special = [fwd, arm(6, 7, 8), arm(2, 3, 4), leg(12, 17, 18), leg(11, 14, 15)]
    res = []
    for verts, a, b in muscles:
        p1, p2 = P[a], P[b]
        dist = math.dist(p1, p2) or 1e-6
        r2 = math.degrees(math.asin(clamp((p1[1]-p2[1])/dist)))
        flat = math.hypot(p1[0]-p2[0], p1[2]-p2[2])
        r1 = math.degrees(math.acos(clamp((p1[2]-p2[2])/flat))) if flat > 1e-6 else 0
        if p1[0] > p2[0]: r1 = 360-r1
        l1, l2 = joints[a]["label"], joints[b]["label"]
        group = {0: 0, 6: 1, 7: 1, 8: 1, 9: 1, 2: 2, 3: 2, 4: 2, 5: 2, 12: 3, 17: 3, 18: 3, 19: 3, 11: 4, 14: 4, 15: 4, 16: 4}.get(l1)
        f = special[group] if group is not None else (low if joints[a]["lower"] else fwd)
        for foot in (19, 16):
            if foot in (l1, l2): f = (f[0], f[1]-.3, f[2])
        # DoRotation: erst Y, dann Z (Vorzeichen wie XYZ.hpp)
        a1 = r1-90; a2 = r2-90
        f = ry(f, a1); f = rz(f, a2); f = norm((f[0], 0, f[2]))
        r3 = math.degrees(math.acos(clamp(-f[2])))
        if f[0] < 0: r3 = 360-r3
        res.append((r1, r2, r3))
    return res

rest = [j["pos"] for j in joints]
rr = rotations(rest)
local = []
for i, v in enumerate(body_v):
    r1, r2, r3 = rr[owner[i]]; _, a, b = muscles[owner[i]]
    q = sub(v, mul(add(rest[a], rest[b]), .5))
    local.append(ry(rz(ry(q, r1-90), r2-90), r3))

def pose(P):
    rot = rotations(P); res = []
    for i, q in enumerate(local):
        r1, r2, r3 = rot[owner[i]]; _, a, b = muscles[owner[i]]
        q = ry(rz(ry(q, -r3), 90-r2), 90-r1)
        res.append(mul(add(q, mul(add(P[a], P[b]), .5)), .2))  # Figurengroesse 0.2
    cx = sum(p[0] for p in P)/len(P)*.2; cz = sum(p[2] for p in P)/len(P)*.2
    return [(x-cx, y, z-cz) for x, y, z in res]

def animation(name):
    d = open(os.path.join(D, "Animations", name), "rb").read()
    nf, nj = struct.unpack_from(">ii", d, 0); o = 8; frames = []
    for _ in range(nf):
        P = [struct.unpack_from(">3f", d, o+12*j) for j in range(nj)]
        o += 17*nj
        speed = struct.unpack_from(">f", d, o)[0]; o += 4
        frames.append((pose(P), speed))
    return frames

ANIMS = ["Idle", "Run", "JumpUp", "RabbitKick", "Dead1", "FightIdle", "SpinKick", "Sit", "Sleep"]
baked = [animation(a) for a in ANIMS]
rabbit = (body_v, body_t, baked)
# Woelfe: eigenes Modell und Skelett
joints, muscles, fj, lfj = skeleton("BasicFigureWolf")
body_v, body_t = solid("Wolf.solid")
body_v = [(x*.04, -y*.04, -z*.04) for x, y, z in body_v]
owner = [0]*len(body_v)
for mi, mu in enumerate(muscles):
    for i in mu[0]:
        if i < len(body_v): owner[i] = mi
rest = [j["pos"] for j in joints]; rr = rotations(rest); local = []
for i, v in enumerate(body_v):
    r1, r2, r3 = rr[owner[i]]; _, a, b = muscles[owner[i]]
    local.append(ry(rz(ry(sub(v, mul(add(rest[a], rest[b]), .5)), r1-90), r2-90), r3))
wolf = (body_v, body_t, [animation(a) for a in ANIMS])
body_v, body_t, baked = rabbit

def arr(t, name, vals): return "static const %s %s[] = {%s};\n" % (t, name, ",".join(vals))
f3 = lambda *v: ",".join("%.3ff" % x for x in v)

def model(pre, v, t, bk):
    global c
    fr = [f for a in bk for f in a]
    c += "#define %sNV %d\n#define %sNT %d\n" % (pre, len(v), pre, len(t))
    c += arr("short", pre+"framePos", [str(max(-32000, min(32000, int(x*1000)))) for p, sp in fr for q in p for x in q])
    c += arr("float", pre+"frameSpeed", ["%.3ff" % max(sp, .1) for p, sp in fr])
    c += arr("short", pre+"animStart", [str(sum(len(a) for a in bk[:i])) for i in range(len(bk))])
    c += arr("short", pre+"animLen", [str(len(a)) for a in bk])
    c += arr("short", pre+"bodyIdx", [str(i) for tt, uv in t for i in tt])
    c += arr("float", pre+"bodyUV", [f3(uv[k], 1-uv[3+k]) for tt, uv in t for k in range(3)])
c = ""
model("R_", *rabbit); model("W_", *wolf)
c += "#define CVERTS %d\n" % (3*max(len(rabbit[1]), len(wolf[1])))

hm = Image.open(os.path.join(D, "Textures", "HeightMap.png")).convert("RGB").getchannel("R")
W = hm.size[0]
def sample(img, x, z):
    u = min(max(x/6, 0), W-1.001); w = min(max(z/6, 0), W-1.001)
    i, k = int(u), int(w); a, b = u-i, w-k
    q = img.load()
    return ((q[i, k]*(1-a)+q[i+1, k]*a)*(1-b)+(q[i, k+1]*(1-a)+q[i+1, k+1]*a)*b)*.6
def base(v): return rx(rz(ry(mul(v, .3), 1), 1), 90)
def rx(v, a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return (v[0], c*v[1]-s*v[2], s*v[1]+c*v[2])
camp = open(os.path.join(D, "Campaigns", "main.txt")).read().replace("\r", "")
import re
order = re.findall(r"Name: (\S+)", camp)
maps = [json.load(open(os.path.join(D, "Maps", name + ".json")))["map"] for name in order]

# Gelaendeausrichtung einmal fuer alle Level bestimmen
variants = []
allpts = [o[4] for m in maps for o in m["objects"] if o[0] in (3, 5, 6)]
for fx in (0, 1):
    for fz in (0, 1):
        for sw in (0, 1):
            t = hm.transpose(Image.TRANSPOSE) if sw else hm
            if fx: t = t.transpose(Image.FLIP_LEFT_RIGHT)
            if fz: t = t.transpose(Image.FLIP_TOP_BOTTOM)
            err = sorted(abs(sample(t, q[0], q[2])-q[1]) for q in allpts)
            variants.append((err[len(err)//2], fx, fz, sw, t))
best = min(variants, key=lambda v: v[0])
print("Gelaende-Ausrichtung:", best[1:4], "Abweichung:", best[0]); T = best[4]

kinds = [6, 5, 3, 4, 0, 7, 1, 2, 8, 9, 11, 12]
models = {}; obj_v, ranges = [], {}
for typ, name in zip(kinds, ["Rock.solid", "Bush.solid", "TreeTrunk.solid", "Leaves.solid", "Box.solid", "Wall.solid", "Weird.solid", "Spike.solid", "Chimney.solid", "Platform.solid", "Tunnel.solid", "Cool.solid"]):
    v, tris = solid(name); v = [base(q) for q in v]
    if typ == 9: v = [rx(q, 90) for q in v]
    models[typ] = (v, tris)
    ranges[typ] = (len(obj_v)//8, len(tris)*3)
    for t, uv in tris:
        q = [v[i] for i in t]
        nn = norm(cross(sub(q[1], q[0]), sub(q[2], q[0])))
        light = .65+.35*abs(nn[0]*.3+nn[1]*.8+nn[2]*.5)
        for k in range(3): obj_v += list(q[k]) + [light, light, light, uv[k], 1-uv[3+k]]
c += "#define OBJ_VERTS %d\n" % (len(obj_v)//8)
c += arr("float", "objVerts", ["%.3ff" % x for x in obj_v])
c += arr("int", "objRange", ["%d,%d" % ranges[k] for k in kinds])

names = {f.lower(): f for f in os.listdir(os.path.join(D, "Textures"))}
def load(path):
    f = names.get(path.lower())
    if not f:
        print("FEHLT:", path); return Image.new("RGBA", (128, 128), (140, 130, 120, 255))
    return Image.open(os.path.join(D, "Textures", f)).convert("RGBA").resize((128, 128), Image.BILINEAR)
def tile(img):
    img = img.transpose(Image.FLIP_TOP_BOTTOM).load(); data = [0]*16384
    for y in range(128):
        for x in range(128):
            mm = sum((((x >> b) & 1) << (2*b)) | (((y >> b) & 1) << (2*b+1)) for b in range(3))
            r, g, b, a = img[x, y]
            data[((y >> 3)*16+(x >> 3))*64+mm] = (r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | (a > 100)
    return data
textures, texkey = [], {}
def texid(key, make):
    if key not in texkey:
        texkey[key] = len(textures); textures.append(tile(make()))
    return texkey[key]
furs = ["Fur%s.jpg" % x for x in ("Brown", "White", "Black", "Lynx", "Otter", "Opal", "Sable", "Chocolate", "BlackWhite", "BrownWhite")]
def skin_of(q):
    fur = furs[q.get("whichskin", 0) % len(furs)]
    if q.get("creature") == 1:
        fur = ["FurWolfGrey.jpg", "FurWolfDark.jpg", "FurWolfSnow.jpg"][q.get("whichskin", 0) % 3]
    cl = q.get("clothes") or []
    def make():
        skin = load(fur)
        for item in cl:
            layer = load(os.path.basename(item["path"]))
            tint = (item.get("tintr", 1), item.get("tintg", 1), item.get("tintb", 1), 1)
            layer = Image.merge("RGBA", [ch.point(lambda v, t=t: int(min(255, v*t))) for ch, t in zip(layer.split(), tint)])
            skin = Image.alpha_composite(skin, layer)
        return skin.transpose(Image.FLIP_TOP_BOTTOM)
    return texid(fur + json.dumps(cl, sort_keys=True), make)
def cstr(s):
    s = s.replace("#", "").strip().encode("ascii", "replace").decode()
    return json.dumps(s)

c += """typedef struct { int who, type, first, count; } Dlg;
typedef struct { int players, nobj, rocktris, ntrunks, ndlg, hostile; unsigned int sky; float size;
 int envtex[13], skin[10]; unsigned int wolves; const float *hmap, *start, *objects, *rock, *trunks; const short *kind;
 int nbox; const float *boxes; const unsigned char *shade; const Dlg *dlg; const char *const (*lines)[2]; const float *cams, *parts, *scales; const short *poses; } Level;
"""
levels = []
for li, m in enumerate(maps):
    env = m["environment"]
    # Spielfeld um die Figuren des Levels (der Editor-Kreis "radius" ist nicht die Spielgrenze)
    px = [q["coords"][0] for q in m["players"][:10]]; pz = [q["coords"][2] for q in m["players"][:10]]
    CX, CZ = (min(px)+max(px))/2, (min(pz)+max(pz))/2
    R = max(60.0, max(math.hypot(a-CX, b-CZ) for a, b in zip(px, pz)) + 45)
    x0, z0, span = CX-R-50, CZ-R-50, 2*(R+50)
    H = [sample(T, x0+span*x/n, z0+span*z/n) for z in range(n+1) for x in range(n+1)]
    lo, hi = min(H), max(H)
    def place(q): return (q[0]-x0, q[1], q[2]-z0)
    pl = m["players"][:10]
    inst = [o for o in m["objects"] if o[0] in models and abs(o[4][0]-CX) < R+50 and abs(o[4][2]-CZ) < R+50]
    for a, b in zip(inst, inst[1:]):
        if b[0] == 4: b[3] = a[3]  # Kronen: Groesse des Stamms (wie Original)
    def tilt(o): return o[2] + (o[1]*5 if o[0] == 6 else 0)
    def pos(o):
        q = place(o[4])
        return (q[0], sample(T, o[4][0], o[4][2])-.3, q[2]) if o[0] == 5 else q
    rock, trunks = [], []
    for o in inst:
        if o[0] in (6, 1, 8, 9, 11, 12):
            v, tris = models[o[0]]
            for t, uv in tris:
                q = [add(mul(ry(rx(v[i], tilt(o)), o[1]), o[3]), pos(o)) for i in t]
                rock.append(f3(*q[0], *q[1], *q[2]))
        elif o[0] == 3:
            v = [rx(q, tilt(o)) for q in models[3][0]]
            low = [math.hypot(q[0], q[2]) for q in v if q[1]*o[3] < 3] or [1.0]
            trunks.append(f3(pos(o)[0], pos(o)[2], min(max(low)*o[3], 2.0)))
    # Steinbloecke und Mauern als gedrehte Quader
    boxes = []
    for o in inst:
        if o[0] not in (0, 7): continue
        v = [mul(rx(q, tilt(o)), o[3]) for q in models[o[0]][0]]
        lo_, hi_ = [min(k) for k in zip(*v)], [max(k) for k in zip(*v)]
        ctr = add(pos(o), ry(((lo_[0]+hi_[0])/2, 0, (lo_[2]+hi_[2])/2), o[1]))
        boxes.append(f3(ctr[0], ctr[2], (hi_[0]-lo_[0])/2, (hi_[2]-lo_[2])/2, pos(o)[1]+lo_[1], pos(o)[1]+hi_[1], math.radians(o[1])))
    c += arr("float", "bx%d" % li, boxes or ["0,0,0,0,0,0,0"])
    print("Bloecke", li+1, len(boxes)) if li == 0 else None
    dlg, lines, cams, parts = [], [], [], []
    for d in m.get("dialogs") or []:
        who = d["type"] % 10
        sc = [s for s in d["scenes"] if s.get("text", "").replace("#", "").strip()]
        dlg.append("{%d,%d,%d,%d}" % (who if who < len(pl) else 0, d["type"], len(lines), len(sc)))
        for sc_ in sc:
            k = sc_.get("camera") or {}
            q = k.get("pos") or [0, 0, 0]
            cams.append(f3(q[0]-x0, q[1], q[2]-z0, math.radians(k.get("yaw", 0)), math.radians(k.get("pitch", 0))) if any(q) else "0,0,0,0,0")
        who_ = d.get("participant") or []
        for i in range(10):
            w = who_[i] if i < len(who_) and i < len(pl) else None
            q = w["pos"] if w else [0, 0, 0]
            parts.append(f3(q[0]-x0, q[1], q[2]-z0, math.radians(w["yaw"])) if any(q) else "0,0,0,0")
        lines += ["{%s,%s}" % (cstr(s["name"]), cstr(s["text"])) for s in sc]
    s = "%d" % li
    c += arr("float", "cm"+s, cams or ["0,0,0,0,0"])
    c += arr("float", "pa"+s, parts or ["0,0,0,0"])
    # Haltung: 1/2 sitzt, 3 schlaeft, ab 4 liegt; Groesse aus der Karte (Modell ist mit 0.2 berechnet)
    c += arr("short", "po"+s, [str({1: 7, 2: 7, 3: 8}.get(q.get("howactive", 0), 4 if q.get("howactive", 0) >= 4 else 0)) for q in pl])
    c += arr("float", "sc"+s, ["%.3ff" % ((q.get("scale") or 0.2)/0.2) for q in pl])
    c += arr("float", "hm"+s, ["%.2ff" % v for v in H])
    c += arr("unsigned char", "sh"+s, [str(min(255, int((v-lo)/(hi-lo+1e-6)*255))) for v in H])
    c += arr("float", "st"+s, [f3(*place(q["coords"]), q["yaw"]) for q in pl])
    c += arr("float", "ob"+s, [f3(*pos(o), o[1], tilt(o), o[3]) for o in inst] or ["0"])
    c += arr("short", "ki"+s, [str(kinds.index(o[0])) for o in inst] or ["0"])
    c += arr("float", "ro"+s, rock or ["0"])
    c += arr("float", "tr"+s, trunks or ["0"])
    c += arr("Dlg", "dl"+s, dlg or ["{0,0,0,0}"])
    c += "static const char *const ln%s[][2] = {%s};\n" % (s, ",".join(lines) or '{"",""}')
    sn, de = env == 0, env == 2
    files = ["Snow.jpg" if sn else "Sand.jpg" if de else "GrassDirt.jpg",
             "BoulderSnow.jpg" if sn else "BoulderDesert.jpg" if de else "Boulder.jpg",
             "BushSnow.png" if sn else "BushDesert.png" if de else "Bush.png",
             "SnowTree.png" if sn else "DesertTree.png" if de else "Tree.png"]
    files.append(files[3])
    files += ["SnowBox.jpg" if sn else "DesertBox.jpg" if de else "GrassBox.jpg"] * 8
    et = [texid(f, lambda f=f: load(f)) for f in files]
    sky = os.path.join(D, "Textures", "Skybox(%s)" % ("snow" if sn else "desert" if de else "grass"), "Front.jpg")
    r, g, b = Image.open(sky).convert("RGB").resize((1, 1)).getpixel((0, 0)) if os.path.exists(sky) else (150, 180, 215)
    skins = [skin_of(q) for q in pl]
    wolves = sum(1 << i for i, q in enumerate(pl) if q.get("creature") == 1)
    levels.append("{%d,%d,%d,%d,%d,%d,0x%02X%02X%02XFFu,%.3ff,{%s},{%s},%du,hm%s,st%s,ob%s,ro%s,tr%s,ki%s,%d,bx%s,sh%s,dl%s,ln%s,cm%s,pa%s,sc%s,po%s}" % (
        len(pl), len(inst), len(rock), len(trunks), len(dlg), 1 if m.get("hostile") else 0, r, g, b, span,
        ",".join(map(str, et)), ",".join(map(str, skins)), wolves, s, s, s, s, s, s, len(boxes), s, s, s, s, s, s, s, s))
    print("Level", li+1, "Figuren", len(pl), "Dialoge", len(dlg), "feindlich", m.get("hostile"))
c += "#define N %d\n#define PROFILE \"%s\"\n#define LEVELS %d\n#define MAXACTORS 10\n" % (n, label, len(levels))
c += arr("Level", "levels", levels)
c += "#define TEXTURES %d\n" % len(textures)
c += arr("unsigned short", "texData", [str(v) for t in textures for v in t])
open(out, "w").write(c)

# Banner, HOME-Icon und Menue-Schriftzug aus logo.png / icon.png im Repository
here = os.path.dirname(os.path.abspath(__file__))
def own(word):
    f = sorted(x for x in os.listdir(here) if word in x.lower() and x.lower().endswith(".png") and x != "banner.png")
    if not f: sys.exit("Bilddatei fehlt im Repository: %s.png" % word)
    return Image.open(os.path.join(here, f[0])).convert("RGBA")
logo = own("logo")
def fit(w, h):
    k = min(w / logo.width, h / logo.height)
    return logo.resize((round(logo.width*k), round(logo.height*k)), Image.LANCZOS)
def centered(size, part):
    canvas = Image.new("RGBA", size, (0, 0, 0, 0))
    x, y = (size[0]-part.width)//2, (size[1]-part.height)//2
    shade = Image.new("RGBA", part.size, (20, 8, 4, 255))
    shade.putalpha(part.getchannel("A"))
    canvas.alpha_composite(shade, (x+3, y+3))
    canvas.alpha_composite(part, (x, y))
    return canvas
centered((256, 128), fit(236, 108)).save("banner.png")
# Das Makefile nimmt icon.png aus dem Projektordner als SMDH-Icon
own("icon").convert("RGB").resize((48, 48), Image.LANCZOS).save(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(out))), "icon.png"))
big = centered((512, 256), fit(340, 110))
pix = big.load(); data = bytearray(512*256*4)
for y in range(256):
    for x in range(512):
        mm = sum((((x >> k) & 1) << (2*k)) | (((y >> k) & 1) << (2*k+1)) for k in range(3))
        o = (((y >> 3)*64 + (x >> 3))*64 + mm)*4
        r, g, b, al = pix[x, 255-y]
        data[o:o+4] = bytes((al, b, g, r))
with open(out, "a") as f:
    f.write("static const unsigned char logoTex[] = {%s};\n" % ",".join(map(str, data)))

with wave.open("banner.wav", "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050); w.writeframes(b"\0\0"*11025)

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
