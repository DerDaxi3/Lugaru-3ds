// Lugaru 3DS - Etappe 1: Gelaende aus der Original-Hoehenkarte (GPLv2+)
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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

int main(void)
{
	gfxInitDefault();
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

	Vertex* vbo = (Vertex*)linearAlloc(COUNT * sizeof(Vertex));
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
		GSPGPU_FlushDataCache(vbo, COUNT * sizeof(Vertex));

		C3D_BufInfo* buf = C3D_GetBufInfo();
		BufInfo_Init(buf);
		BufInfo_Add(buf, vbo, sizeof(Vertex), 2, 0x10);

		printf("LUGARU 3DS - Gelaende-Test\n%s\n\n", PROFILE);
		printf("Schiebepad: laufen/seitwaerts\nL / R: drehen\nSteuerkreuz hoch/runter: Hoehe\nSTART: Beenden\n");
	}

	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	C3D_CullFace(GPU_CULL_NONE);

	float camX = SIZE / 2, camZ = SIZE * 0.85f, yaw = 0.0f, above = 6.0f;

	while (aptMainLoop()) {
		hidScanInput();
		u32 keys = hidKeysHeld();
		if (hidKeysDown() & KEY_START) break;

		circlePosition pad;
		hidCircleRead(&pad);
		float fwd = abs(pad.dy) > 20 ? pad.dy / 156.0f * 0.6f : 0.0f;
		float side = abs(pad.dx) > 20 ? pad.dx / 156.0f * 0.6f : 0.0f;
		if (keys & KEY_L) yaw -= 0.035f;
		if (keys & KEY_R) yaw += 0.035f;
		if ((keys & KEY_DUP) && above < 30.0f) above += 0.3f;
		if ((keys & KEY_DDOWN) && above > 1.5f) above -= 0.3f;
		camX += sinf(yaw) * fwd + cosf(yaw) * side;
		camZ += -cosf(yaw) * fwd + sinf(yaw) * side;
		if (camX < 0) camX = 0;
		if (camX > SIZE) camX = SIZE;
		if (camZ < 0) camZ = 0;
		if (camZ > SIZE) camZ = SIZE;
		float camY = heightAt((int)(camX * N / SIZE), (int)(camZ * N / SIZE)) + above;

		C3D_Mtx proj, view;
		Mtx_PerspTilt(&proj, C3D_AngleFromDegrees(60.0f), C3D_AspectRatioTop, 0.5f, 250.0f, false);
		Mtx_Identity(&view);
		Mtx_RotateX(&view, 0.3f, true);
		Mtx_RotateY(&view, yaw, true);
		Mtx_Translate(&view, -camX, -camY, -camZ, true);

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		C3D_RenderTargetClear(target, C3D_CLEAR_ALL, 0x80B0E0FF, 0);
		C3D_FrameDrawOn(target);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
		if (vbo) C3D_DrawArrays(GPU_TRIANGLES, 0, COUNT);
		C3D_FrameEnd(0);
	}

	if (vbo) linearFree(vbo);
	shaderProgramFree(&program);
	DVLB_Free(dvlb);
	C3D_Fini();
	gfxExit();
	return 0;
}
