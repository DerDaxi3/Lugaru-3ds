// Lugaru 3DS - Etappe 1: Gelaende aus der Original-Hoehenkarte (GPLv2+)
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "vshader_shbin.h"
#include "map.h"

#define TRANSFER_FLAGS (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | \
	GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | \
	GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

#define SIZE 100.0f
#define HEIGHT 14.0f
#define COUNT (N * N * 6)

typedef struct { float x, y, z, r, g, b; } Vertex;

static float heightAt(int x, int z)
{
	if (x < 0) x = 0;
	if (x > N) x = N;
	if (z < 0) z = 0;
	if (z > N) z = N;
	return hmap[z * (N + 1) + x] * HEIGHT / 255.0f;
}

static Vertex makeVertex(int x, int z)
{
	float h = heightAt(x, z);
	float light = 0.8f + (heightAt(x - 1, z) - heightAt(x + 1, z)) * 0.25f;
	float t = h / HEIGHT;
	if (light < 0.35f) light = 0.35f;
	if (light > 1.15f) light = 1.15f;
	Vertex v = { x * SIZE / N, h, z * SIZE / N,
		(0.25f + 0.35f * t) * light, (0.45f + 0.20f * t) * light, (0.18f + 0.30f * t) * light };
	return v;
}

#define DIR_ "sdmc:/3ds/lugaru3ds"
#define LOGO_MAX 2600
#define MAP 26
enum { MAIN, SLOTS, SETTINGS, GAME, PAUSE };
typedef struct { float x, z, yaw, pitch, above; } Save;
static struct { int speed, invert, map; } cfg = { 2, 0, 1 };
static int screen = MAIN, sel = 0, slot = 0, dirty = 1, lastMark = -1;
static const char* message = "";

static void slotPath(char* p, int i) { sprintf(p, DIR_ "/slot%d.sav", i + 1); }
static int slotUsed(int i)
{
	char p[64]; slotPath(p, i);
	FILE* f = fopen(p, "rb");
	if (!f) return 0;
	fclose(f);
	return 1;
}
static int fileIO(const char* p, void* data, size_t size, int write)
{
	FILE* f = fopen(p, write ? "wb" : "rb");
	if (!f) return 0;
	int ok = (write ? fwrite(data, size, 1, f) : fread(data, size, 1, f)) == 1;
	if (fclose(f) != 0) ok = 0;
	return ok;
}
static void go(int s) { screen = s; sel = 0; dirty = 1; message = ""; }
static int items(void) { return screen == MAIN || screen == PAUSE ? 3 : 4; }

static void label(int i, char* out)
{
	static const char* speeds[] = { "", "langsam", "mittel", "schnell" };
	if (screen == MAIN) strcpy(out, i == 0 ? "Spielen" : i == 1 ? "Einstellungen" : "Beenden");
	else if (screen == PAUSE) strcpy(out, i == 0 ? "Weiter" : i == 1 ? "Speichern" : "Hauptmenue");
	else if (i == 3) strcpy(out, "Zurueck");
	else if (screen == SLOTS) sprintf(out, "Spielstand %d: %s", i + 1, slotUsed(i) ? "laden" : "neu");
	else if (i == 0) sprintf(out, "Drehtempo: %s", speeds[cfg.speed]);
	else if (i == 1) sprintf(out, "Blick umkehren: %s", cfg.invert ? "ja" : "nein");
	else sprintf(out, "Karte: %s", cfg.map ? "an" : "aus");
}

static void drawMenu(void)
{
	char text[40];
	consoleClear();
	printf("\x1b[2;6H%s", screen == PAUSE ? "PAUSE" : screen == SLOTS ? "SPIELSTAND WAEHLEN (X: loeschen)" : screen == SETTINGS ? "EINSTELLUNGEN" : "HAUPTMENUE");
	for (int i = 0; i < items(); i++) {
		int row = 6 + i * 5;
		const char* c = i == sel ? "\x1b[30;43m" : "\x1b[30;47m";
		label(i, text);
		printf("\x1b[%d;6H%s%30s\x1b[0m", row, c, "");
		printf("\x1b[%d;6H%s  %-28s\x1b[0m", row + 1, c, text);
		printf("\x1b[%d;6H%s%30s\x1b[0m", row + 2, c, "");
	}
	printf("\x1b[28;6H%s", message);
}

static void mapCell(int c, int mark)
{
	int x = c % MAP, z = c / MAP;
	int h = hmap[(z * N / MAP) * (N + 1) + x * N / MAP];
	printf("\x1b[%d;%dH\x1b[%dm \x1b[0m", z + 2, x + 8, mark ? 41 : h < 85 ? 42 : h < 170 ? 43 : 47);
}

static void drawGameScreen(void)
{
	consoleClear();
	if (cfg.map) for (int c = 0; c < MAP * MAP; c++) mapCell(c, 0);
	printf("\x1b[29;12H\x1b[30;47m  PAUSE (START)  \x1b[0m");
	lastMark = -1;
}

static int addLogo(Vertex* v)
{
	static const unsigned char font[6][7] = {
		{16,16,16,16,16,16,31}, {17,17,17,17,17,17,14}, {14,17,16,23,17,17,14},
		{14,17,17,31,17,17,17}, {30,17,17,30,20,18,17}, {17,17,17,17,17,17,14} };
	int n = 0;
	for (int pass = 0; pass < 2; pass++)
		for (int l = 0; l < 6; l++)
			for (int y = 0; y < 7; y++)
				for (int x = 0; x < 5; x++) {
					if (!(font[l][y] & (16 >> x))) continue;
					float o = pass ? 0 : 4, px = 25 + l * 60 + x * 10 + o, py = 70 + y * 10 + o;
					float r = pass ? 1.0f : 0.1f, g = pass ? 0.85f - y * 0.08f : 0.05f, b = pass ? 0.3f : 0.05f;
					float cx[6] = {0,0,10,10,0,10}, cy[6] = {0,10,0,0,10,10};
					for (int k = 0; k < 6; k++) {
						Vertex q = { px + cx[k], py + cy[k], 0.5f, r, g, b };
						v[n++] = q;
					}
				}
	return n;
}

int main(void)
{
	gfxInitDefault();
	irrstInit(); // C-Stick (New 3DS)
	consoleInit(GFX_BOTTOM, NULL);
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);

	C3D_RenderTarget* target = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(target, GFX_TOP, GFX_LEFT, TRANSFER_FLAGS);

	DVLB_s* dvlb = DVLB_ParseFile((u32*)vshader_shbin, vshader_shbin_size);
	shaderProgram_s program;
	shaderProgramInit(&program);
	shaderProgramSetVsh(&program, &dvlb->DVLE[0]);
	C3D_BindProgram(&program);
	int uProj = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
	int uView = shaderInstanceGetUniformLocation(program.vertexShader, "modelView");

	C3D_AttrInfo* attr = C3D_GetAttrInfo();
	AttrInfo_Init(attr);
	AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);
	AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 3);

	Vertex* vbo = (Vertex*)linearAlloc((COUNT + LOGO_MAX) * sizeof(Vertex));
	int logoCount = 0;
	if (!vbo) {
		printf("Zu wenig Speicher.\nSTART: Beenden\n");
	} else {
		int i = 0;
		for (int z = 0; z < N; z++)
			for (int x = 0; x < N; x++) {
				vbo[i++] = makeVertex(x, z);
				vbo[i++] = makeVertex(x, z + 1);
				vbo[i++] = makeVertex(x + 1, z);
				vbo[i++] = makeVertex(x + 1, z);
				vbo[i++] = makeVertex(x, z + 1);
				vbo[i++] = makeVertex(x + 1, z + 1);
			}
		logoCount = addLogo(vbo + COUNT);
		GSPGPU_FlushDataCache(vbo, (COUNT + logoCount) * sizeof(Vertex));

		C3D_BufInfo* buf = C3D_GetBufInfo();
		BufInfo_Init(buf);
		BufInfo_Add(buf, vbo, sizeof(Vertex), 2, 0x10);
	}

	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	C3D_CullFace(GPU_CULL_NONE);

	mkdir("sdmc:/3ds", 0777);
	mkdir(DIR_, 0777);
	fileIO(DIR_ "/settings.sav", &cfg, sizeof(cfg), 0);
	if (cfg.speed < 1 || cfg.speed > 3) cfg.speed = 2;

	const Save start = { SIZE / 2, SIZE * 0.85f, 0.0f, 0.3f, 6.0f };
	Save p = start;
	float spin = 0.0f;
	touchPosition lastTouch = {0};
	int quit = 0;

	while (aptMainLoop() && !quit) {
		hidScanInput();
		u32 keys = hidKeysHeld(), down = hidKeysDown();
		touchPosition touch = {0};
		if (keys & KEY_TOUCH) hidTouchRead(&touch);

		if (screen != GAME) {
			int choice = -1;
			lastTouch = touch;
			if (down & KEY_DDOWN) { sel = (sel + 1) % items(); dirty = 1; }
			if (down & KEY_DUP) { sel = (sel + items() - 1) % items(); dirty = 1; }
			if (down & KEY_A) choice = sel;
			if (down & KEY_TOUCH)
				for (int i = 0; i < items(); i++) {
					int top = (5 + i * 5) * 8;
					if (touch.px >= 40 && touch.px < 280 && touch.py >= top && touch.py < top + 24) choice = i;
				}
			if ((down & KEY_X) && screen == SLOTS && sel < 3) {
				char path[64]; slotPath(path, sel); remove(path); dirty = 1;
			}
			if (down & KEY_B) {
				if (screen == PAUSE) go(GAME), drawGameScreen();
				else if (screen != MAIN) {
					if (screen == SETTINGS) fileIO(DIR_ "/settings.sav", &cfg, sizeof(cfg), 1);
					go(MAIN);
				}
			} else if (choice >= 0) {
				sel = choice; dirty = 1;
				if (screen == MAIN) {
					if (choice == 0) go(SLOTS);
					else if (choice == 1) go(SETTINGS);
					else quit = 1;
				} else if (screen == SLOTS) {
					if (choice == 3) go(MAIN);
					else {
						char path[64]; slotPath(path, choice);
						slot = choice; p = start;
						if (slotUsed(choice) && !fileIO(path, &p, sizeof(p), 0)) {
							p = start; message = "Laden fehlgeschlagen";
						} else {
							fileIO(path, &p, sizeof(p), 1);
							go(GAME); drawGameScreen();
						}
					}
				} else if (screen == SETTINGS) {
					if (choice == 0) cfg.speed = cfg.speed % 3 + 1;
					else if (choice == 1) cfg.invert = !cfg.invert;
					else if (choice == 2) cfg.map = !cfg.map;
					else { fileIO(DIR_ "/settings.sav", &cfg, sizeof(cfg), 1); go(MAIN); }
				} else {
					if (choice == 0) { go(GAME); drawGameScreen(); }
					else if (choice == 1) {
						char path[64]; slotPath(path, slot);
						message = fileIO(path, &p, sizeof(p), 1) ? "Gespeichert!" : "Speichern fehlgeschlagen";
					} else go(MAIN);
				}
			}
			if (screen != GAME && dirty) { drawMenu(); dirty = 0; }
		} else if ((down & (KEY_START | KEY_SELECT)) || ((down & KEY_TOUCH) && touch.py >= 220)) {
			go(PAUSE);
		} else {
			circlePosition pad;
			hidCircleRead(&pad);
			float fwd = abs(pad.dy) > 20 ? pad.dy / 156.0f * 0.6f : 0.0f;
			float side = abs(pad.dx) > 20 ? pad.dx / 156.0f * 0.6f : 0.0f;
			float turn = 0.018f * cfg.speed, look = (cfg.invert ? -0.012f : 0.012f) * cfg.speed;
			if (keys & (KEY_L | KEY_DLEFT | KEY_CSTICK_LEFT)) p.yaw -= turn;
			if (keys & (KEY_R | KEY_DRIGHT | KEY_CSTICK_RIGHT)) p.yaw += turn;
			if (keys & (KEY_X | KEY_CSTICK_UP)) p.pitch -= look;
			if (keys & (KEY_B | KEY_CSTICK_DOWN)) p.pitch += look;
			if (keys & KEY_TOUCH) {
				if (!(down & KEY_TOUCH)) {
					p.yaw += (touch.px - lastTouch.px) * 0.006f * cfg.speed;
					p.pitch += (touch.py - lastTouch.py) * 0.3f * look;
				}
				lastTouch = touch;
			}
			if ((keys & KEY_DUP) && p.above < 30.0f) p.above += 0.3f;
			if ((keys & KEY_DDOWN) && p.above > 1.5f) p.above -= 0.3f;
			if (p.pitch < -0.6f) p.pitch = -0.6f;
			if (p.pitch > 1.2f) p.pitch = 1.2f;
			p.x += sinf(p.yaw) * fwd + cosf(p.yaw) * side;
			p.z += -cosf(p.yaw) * fwd + sinf(p.yaw) * side;
			if (p.x < 0) p.x = 0;
			if (p.x > SIZE) p.x = SIZE;
			if (p.z < 0) p.z = 0;
			if (p.z > SIZE) p.z = SIZE;
			if (cfg.map) {
				int mx = (int)(p.x * (MAP - 1) / SIZE), mz = (int)(p.z * (MAP - 1) / SIZE);
				int mark = mz * MAP + mx;
				if (mark != lastMark) {
					if (lastMark >= 0) mapCell(lastMark, 0);
					mapCell(mark, 1);
					lastMark = mark;
				}
			}
		}

		int playing = screen == GAME || screen == PAUSE;
		spin += 0.003f;
		float camX = playing ? p.x : SIZE / 2 + sinf(spin) * 30.0f;
		float camZ = playing ? p.z : SIZE / 2 + cosf(spin) * 30.0f;
		float yaw = playing ? p.yaw : -spin;
		float pitch = playing ? p.pitch : 0.35f;
		float camY = heightAt((int)(camX * N / SIZE), (int)(camZ * N / SIZE)) + (playing ? p.above : 14.0f);

		C3D_Mtx proj, view;
		Mtx_PerspTilt(&proj, C3D_AngleFromDegrees(60.0f), C3D_AspectRatioTop, 0.5f, 250.0f, false);
		Mtx_Identity(&view);
		Mtx_RotateX(&view, pitch, true);
		Mtx_RotateY(&view, yaw, true);
		Mtx_Translate(&view, -camX, -camY, -camZ, true);

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		C3D_RenderTargetClear(target, C3D_CLEAR_ALL, 0x80B0E0FF, 0);
		C3D_FrameDrawOn(target);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
		if (vbo) C3D_DrawArrays(GPU_TRIANGLES, 0, COUNT);
		if (vbo && !playing) {
			C3D_Mtx flat, none;
			Mtx_OrthoTilt(&flat, 0.0f, 400.0f, 240.0f, 0.0f, 0.0f, 1.0f, true);
			Mtx_Identity(&none);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &flat);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &none);
			C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
			C3D_DrawArrays(GPU_TRIANGLES, COUNT, logoCount);
			C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
		}
		C3D_FrameEnd(0);
	}

	if (vbo) linearFree(vbo);
	shaderProgramFree(&program);
	DVLB_Free(dvlb);
	C3D_Fini();
	irrstExit();
	gfxExit();
	return 0;
}
