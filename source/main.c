// ============================================================================
//  SONIC DEMAKE v2 - projeto de fa (sem fins lucrativos, tudo feito do zero)
//  Citro2D | 3D estereoscopico | audio sintetizado | 2 atos | rank
//  Controles: ver tela de baixo.
// ============================================================================
#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCREEN_W 400.0f
#define SCREEN_H 240.0f
#define SIZE 20.0f
#define COLW 8
#define MAXCOL 1200
#define PIT 9999.0f
#define TAU 6.2831853f

// Fisica (pixels por frame a 60 fps)
#define ACC 0.046875f
#define DEC 0.5f
#define FRC 0.046875f
#define SLIDE_FRC 0.012f
#define TOP_SPEED 6.0f
#define BOOST_SPEED 11.0f
#define GRAVITY 0.21875f
#define JUMP_FORCE 6.5f
#define JUMP_CUT 4.0f
#define SLOPE 0.35f
#define HOME_SPEED 9.0f
#define STOMP_SPEED 11.0f

#define MAX_RINGS 320
#define MAX_ENEMIES 40
#define MAX_OBJ 24
#define MAX_PARTS 110

typedef struct { float x, y; bool got; } Ring;
typedef struct { float x, y, minx, maxx, dir, ph; int type; bool alive; } Enemy;
typedef struct { float x, y, vx, vy, sz; int life, max; int r, g, b; float grav; bool on; } Part;
typedef struct {
    u32 skyTop, skyBot, sun, mount, hill, cloud, grass, grassHi, dirtA, dirtB,
        dirtBot, hazard, hazardHi, mill, roof, flower,
        sandA, sandB, sandBot, stoneA, stoneB, stoneJ, stoneBot,
        wall, wallSh, roofT, roofD, winC, seaTop, seaBot, wood;
} Pal;
enum { ST_TITLE, ST_PLAY, ST_PAUSE, ST_CLEAR, ST_GAMEOVER, ST_END };

// ----------------------------------------------------------------------------
//  Estado global
// ----------------------------------------------------------------------------
static int NCOL = 1100;
static float LEVEL_W, GOAL_X;
static float gtop[MAXCOL];
static unsigned char gzone[MAXCOL];   // 0 costa, 1 vila, 2 aqueduto, 3 colina
static int curZone = -1, zoneT = 0;
static Ring rings[MAX_RINGS];
static int nRings;
static Enemy enemies[MAX_ENEMIES];
static int nEnemies;
static int springC[MAX_OBJ], nSpr;
static int padC[MAX_OBJ], nPad;
static int spikeC[MAX_OBJ], nSpk;
static float dashX[MAX_OBJ], dashY[MAX_OBJ];
static int nDash;
static float cpX[MAX_OBJ];
static int nCp;
static Part parts[MAX_PARTS];
static int partCur = 0;
static Pal pal;

static int act = 1, state = ST_TITLE, lives = 3;
static float px, py, vx, vy, camx, camy, shake, shX, shY, boostFlash, meter;
static bool onGround, jumped, homed, sliding, stomping, prevDown, wasBoost;
static int homeT, inv, facing = 1, ringCount, ringsGot, cpIndex, dashCD, kills, lastRingSfx;
static u32 frames;
static int totalScore, actScore;
static char rankCh = 'C';
static float trailX[6], trailY[6];
static int trailI;
static float titleScroll;
static bool quitGame = false;

static float gEye = 1.0f, gSlider = 0.0f;
static C2D_TextBuf tbuf;

// ----------------------------------------------------------------------------
//  Utilidades
// ----------------------------------------------------------------------------
static u32 rngState = 12345u;
static float frand(void) {
    rngState = rngState * 1664525u + 1013904223u;
    return ((rngState >> 8) & 0xFFFF) / 65535.0f;
}
static unsigned hashi(int n) {
    unsigned h = (unsigned)n * 2654435761u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return h;
}
static u32 col_a(u32 c, u8 a) { return (c & 0x00FFFFFFu) | ((u32)a << 24); }
static float EO(float d) { return gEye * gSlider * d; }
static float X(float wx, float d) { return wx - camx + EO(d) + shX; }
static float Y(float wy) { return wy - camy + shY; }

static float ground_at(float worldX) {
    int c = (int)(worldX / COLW);
    if (c < 0) c = 0;
    if (c >= NCOL) c = NCOL - 1;
    return gtop[c];
}

static int zone_at(float wx) {
    int c = (int)(wx / COLW);
    if (c < 0) c = 0;
    if (c >= NCOL) c = NCOL - 1;
    return gzone[c];
}

// ----------------------------------------------------------------------------
//  Audio (sintetizado em codigo: precisa do dspfirm.cdc no cartao SD)
// ----------------------------------------------------------------------------
#define SR 22050
enum { SFX_JUMP, SFX_RING, SFX_SPRING, SFX_HIT, SFX_KILL, SFX_BOOST, SFX_GOAL,
       SFX_HOME, SFX_DASH, SFX_CP, N_SFX };
static bool audioOK = false, muted = false;
static s16 *sfxBuf[N_SFX];
static u32 sfxLen[N_SFX];
static ndspWaveBuf sfxWB[N_SFX];
static s16 *musBuf = NULL;
static u32 musLen = 0;
static ndspWaveBuf musWB;

static void make_sfx(int id, float dur, float f0, float f1, int wave, float vol) {
    static const float nf[4] = {523.0f, 659.0f, 784.0f, 1047.0f};
    u32 n = (u32)(SR * dur);
    s16 *b = (s16 *)linearAlloc(n * sizeof(s16));
    sfxBuf[id] = b; sfxLen[id] = 0;
    if (!b) return;
    float ph = 0.0f;
    for (u32 i = 0; i < n; i++) {
        float t = (float)i / (float)n;
        float f = f0 + (f1 - f0) * t;
        if (wave == 3) { int k = (int)(t * 4.0f); if (k > 3) k = 3; f = nf[k]; }
        ph += f / SR; ph -= floorf(ph);
        float v;
        if (wave == 0 || wave == 3) v = (ph < 0.5f) ? 1.0f : -1.0f;
        else if (wave == 1) v = 4.0f * fabsf(ph - 0.5f) - 1.0f;
        else v = frand() * 2.0f - 1.0f;
        float env = (wave == 3) ? (1.0f - 0.7f * t) : (1.0f - t) * (1.0f - t);
        b[i] = (s16)(v * vol * env * 30000.0f);
    }
    DSP_FlushDataCache(b, n * sizeof(s16));
    sfxLen[id] = n;
}

static float midi_hz(int n) { return 440.0f * powf(2.0f, (n - 69) / 12.0f); }

static void make_music(void) {
    static const int mel[64] = {
        72,76,79,76,72,76,79,81,  71,74,79,74,71,74,79,83,
        69,72,76,72,69,72,76,81,  77,72,77,81,77,72,69,72,
        72,76,79,84,79,76,79,76,  74,79,83,79,74,79,83,86,
        77,81,84,81,77,81,72,77,  79, 0,79,83,86,83,79,74 };
    static const int bass[8] = {36, 43, 45, 41, 36, 43, 41, 43};
    u32 per = (u32)(SR * 0.1875f);
    musLen = per * 64;
    musBuf = (s16 *)linearAlloc(musLen * sizeof(s16));
    if (!musBuf) { musLen = 0; return; }
    float pl = 0.0f, pb = 0.0f;
    for (int n = 0; n < 64; n++) {
        float fm = mel[n] ? midi_hz(mel[n]) : 0.0f;
        float fb = midi_hz(bass[n / 8] + ((n % 2) ? 12 : 0));
        for (u32 i = 0; i < per; i++) {
            float t = (float)i / (float)per;
            float lead = 0.0f;
            if (fm > 0.0f) {
                pl += fm / SR; pl -= floorf(pl);
                lead = ((pl < 0.25f) ? 1.0f : -1.0f) * (1.0f - t * 0.7f) * 0.16f;
            }
            pb += fb / SR; pb -= floorf(pb);
            float bs = (4.0f * fabsf(pb - 0.5f) - 1.0f) * 0.22f;
            float hat = 0.0f;
            if ((n % 2) == 1 && t < 0.16f) hat = (frand() * 2.0f - 1.0f) * 0.05f * (1.0f - t * 6.0f);
            musBuf[n * per + i] = (s16)((lead + bs + hat) * 30000.0f);
        }
    }
    DSP_FlushDataCache(musBuf, musLen * sizeof(s16));
}

static void audio_init(void) {
    if (R_FAILED(ndspInit())) return;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    audioOK = true;
    for (int ch = 0; ch <= N_SFX; ch++) {
        ndspChnReset(ch);
        ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
        ndspChnSetRate(ch, (float)SR);
        ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
        float mix[12];
        memset(mix, 0, sizeof(mix));
        mix[0] = mix[1] = (ch == 0) ? 0.30f : 0.55f;
        ndspChnSetMix(ch, mix);
    }
    make_sfx(SFX_JUMP, 0.16f, 320.0f, 640.0f, 0, 0.35f);
    make_sfx(SFX_RING, 0.12f, 1250.0f, 1800.0f, 0, 0.30f);
    make_sfx(SFX_SPRING, 0.28f, 200.0f, 950.0f, 1, 0.55f);
    make_sfx(SFX_HIT, 0.30f, 0.0f, 0.0f, 2, 0.60f);
    make_sfx(SFX_KILL, 0.20f, 900.0f, 180.0f, 0, 0.35f);
    make_sfx(SFX_BOOST, 0.35f, 150.0f, 500.0f, 2, 0.35f);
    make_sfx(SFX_GOAL, 0.80f, 0.0f, 0.0f, 3, 0.35f);
    make_sfx(SFX_HOME, 0.14f, 500.0f, 1600.0f, 0, 0.30f);
    make_sfx(SFX_DASH, 0.30f, 400.0f, 1100.0f, 1, 0.50f);
    make_sfx(SFX_CP, 0.25f, 700.0f, 1000.0f, 3, 0.25f);
    make_music();
    if (musBuf && musLen) {
        memset(&musWB, 0, sizeof(musWB));
        musWB.data_vaddr = musBuf;
        musWB.nsamples = musLen;
        musWB.looping = true;
        ndspChnWaveBufAdd(0, &musWB);
    }
}

static void sfx(int id) {
    if (!audioOK || muted || !sfxBuf[id] || !sfxLen[id]) return;
    ndspChnWaveBufClear(1 + id);
    memset(&sfxWB[id], 0, sizeof(ndspWaveBuf));
    sfxWB[id].data_vaddr = sfxBuf[id];
    sfxWB[id].nsamples = sfxLen[id];
    ndspChnWaveBufAdd(1 + id, &sfxWB[id]);
}

static void set_mute(bool m) {
    muted = m;
    if (audioOK) ndspChnSetPaused(0, m);
}

// ----------------------------------------------------------------------------
//  Particulas
// ----------------------------------------------------------------------------
static void spawn(float x, float y, float pvx, float pvy, float sz, int life, int r, int g, int b, float grav) {
    int idx = -1;
    for (int i = 0; i < MAX_PARTS; i++) if (!parts[i].on) { idx = i; break; }
    if (idx < 0) { idx = partCur; partCur = (partCur + 1) % MAX_PARTS; }
    Part *p = &parts[idx];
    p->x = x; p->y = y; p->vx = pvx; p->vy = pvy; p->sz = sz;
    p->life = life; p->max = life; p->r = r; p->g = g; p->b = b; p->grav = grav; p->on = true;
}
static void burst(float x, float y, int n, float spd, int r, int g, int b) {
    for (int i = 0; i < n; i++) {
        float a = frand() * TAU, s = spd * (0.4f + frand() * 0.6f);
        spawn(x, y, cosf(a) * s, sinf(a) * s - 1.0f, 2.0f + frand() * 2.0f, 20 + (int)(frand() * 15), r, g, b, 0.15f);
    }
}
static void dust(float x, float y, int n) {
    for (int i = 0; i < n; i++)
        spawn(x + (frand() - 0.5f) * 10.0f, y, (frand() - 0.5f) * 2.5f, -0.3f - frand() * 0.8f,
              2.5f + frand() * 2.0f, 16 + (int)(frand() * 10), 230, 215, 180, 0.0f);
}
static void update_parts(void) {
    for (int i = 0; i < MAX_PARTS; i++) {
        Part *p = &parts[i];
        if (!p->on) continue;
        p->x += p->vx; p->y += p->vy; p->vy += p->grav;
        if (--p->life <= 0) p->on = false;
    }
}

// ----------------------------------------------------------------------------
//  Paletas e fases
// ----------------------------------------------------------------------------
static void set_palette(int a) {
    if (a == 1) {
        pal.skyTop = C2D_Color32(50, 130, 235, 255);  pal.skyBot = C2D_Color32(175, 228, 255, 255);
        pal.sun = C2D_Color32(255, 250, 200, 255);    pal.mount = C2D_Color32(125, 165, 215, 255);
        pal.hill = C2D_Color32(80, 178, 100, 255);    pal.cloud = C2D_Color32(255, 255, 255, 235);
        pal.grass = C2D_Color32(60, 190, 60, 255);    pal.grassHi = C2D_Color32(95, 218, 75, 255);
        pal.dirtA = C2D_Color32(155, 102, 52, 255);   pal.dirtB = C2D_Color32(138, 90, 44, 255);
        pal.dirtBot = C2D_Color32(95, 60, 30, 255);   pal.hazard = C2D_Color32(40, 120, 220, 255);
        pal.hazardHi = C2D_Color32(150, 205, 255, 255);
        pal.mill = C2D_Color32(238, 228, 212, 255);   pal.roof = C2D_Color32(205, 60, 60, 255);
        pal.flower = C2D_Color32(255, 255, 255, 255);
        pal.sandA = C2D_Color32(242, 220, 158, 255);  pal.sandB = C2D_Color32(228, 200, 135, 255);
        pal.sandBot = C2D_Color32(165, 130, 82, 255);
        pal.stoneA = C2D_Color32(228, 218, 198, 255); pal.stoneB = C2D_Color32(208, 196, 172, 255);
        pal.stoneJ = C2D_Color32(150, 135, 110, 255); pal.stoneBot = C2D_Color32(118, 100, 80, 255);
        pal.wall = C2D_Color32(247, 239, 224, 255);   pal.wallSh = C2D_Color32(226, 210, 186, 255);
        pal.roofT = C2D_Color32(208, 104, 62, 255);   pal.roofD = C2D_Color32(172, 78, 48, 255);
        pal.winC = C2D_Color32(55, 90, 150, 255);
        pal.seaTop = C2D_Color32(75, 172, 236, 255);  pal.seaBot = C2D_Color32(30, 112, 202, 255);
        pal.wood = C2D_Color32(125, 82, 48, 255);
    } else {
        pal.skyTop = C2D_Color32(60, 30, 115, 255);   pal.skyBot = C2D_Color32(255, 145, 65, 255);
        pal.sun = C2D_Color32(255, 225, 125, 255);    pal.mount = C2D_Color32(115, 50, 105, 255);
        pal.hill = C2D_Color32(78, 48, 88, 255);      pal.cloud = C2D_Color32(255, 175, 125, 200);
        pal.grass = C2D_Color32(110, 150, 50, 255);   pal.grassHi = C2D_Color32(145, 175, 62, 255);
        pal.dirtA = C2D_Color32(125, 72, 56, 255);    pal.dirtB = C2D_Color32(108, 62, 50, 255);
        pal.dirtBot = C2D_Color32(62, 36, 36, 255);   pal.hazard = C2D_Color32(232, 72, 20, 255);
        pal.hazardHi = C2D_Color32(255, 205, 70, 255);
        pal.mill = C2D_Color32(62, 36, 62, 255);      pal.roof = C2D_Color32(42, 22, 48, 255);
        pal.flower = C2D_Color32(255, 205, 85, 255);
        pal.sandA = C2D_Color32(232, 178, 120, 255);  pal.sandB = C2D_Color32(212, 156, 100, 255);
        pal.sandBot = C2D_Color32(130, 90, 72, 255);
        pal.stoneA = C2D_Color32(214, 176, 164, 255); pal.stoneB = C2D_Color32(190, 150, 146, 255);
        pal.stoneJ = C2D_Color32(120, 85, 98, 255);   pal.stoneBot = C2D_Color32(88, 58, 76, 255);
        pal.wall = C2D_Color32(242, 202, 176, 255);   pal.wallSh = C2D_Color32(200, 150, 142, 255);
        pal.roofT = C2D_Color32(172, 72, 74, 255);    pal.roofD = C2D_Color32(132, 52, 62, 255);
        pal.winC = C2D_Color32(255, 214, 120, 255);
        pal.seaTop = C2D_Color32(214, 112, 104, 255); pal.seaBot = C2D_Color32(110, 56, 112, 255);
        pal.wood = C2D_Color32(100, 62, 52, 255);
    }
}

static void seg_zone(int a, int b, int z) { for (int c = a; c < b && c < MAXCOL; c++) gzone[c] = (unsigned char)z; }

static void seg_flat(int a, int b, float y) { for (int c = a; c < b && c < MAXCOL; c++) gtop[c] = y; }
static void seg_pit(int a, int b) { for (int c = a; c < b && c < MAXCOL; c++) gtop[c] = PIT; }
static void seg_sine(int a, int b, float base, float amp, float period) {
    for (int c = a; c < b && c < MAXCOL; c++) gtop[c] = base - amp * sinf((c - a) * TAU / period);
}
static void seg_ramp(int a, int b, float y0, float y1) {
    for (int c = a; c < b && c < MAXCOL; c++) {
        float t = (float)(c - a) / (float)(b - a);
        t = t * t * (3.0f - 2.0f * t);
        gtop[c] = y0 + (y1 - y0) * t;
    }
}
static void add_ring(float x, float y) {
    if (nRings < MAX_RINGS) { rings[nRings].x = x; rings[nRings].y = y; rings[nRings].got = false; nRings++; }
}
static void rings_line(int c0, int c1, int step, float dy) {
    for (int c = c0; c < c1; c += step) if (gtop[c] < PIT) add_ring(c * COLW + 4, gtop[c] - dy);
}
static void rings_arc(int c0, int c1, float baseY, float h) {
    int n = (c1 - c0) / 3;
    if (n < 1) n = 1;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / (float)n;
        add_ring((c0 + (c1 - c0) * t) * COLW, baseY - h * sinf(t * 3.14159f));
    }
}
static void add_enemy(int col, int type) {
    if (nEnemies >= MAX_ENEMIES) return;
    Enemy *e = &enemies[nEnemies++];
    float x = col * COLW, r = type ? 72.0f : 48.0f;
    e->minx = x - r; e->maxx = x + r; e->type = type; e->ph = frand() * 6.0f;
}
static void add_spring(int c) { if (nSpr < MAX_OBJ) springC[nSpr++] = c; }
static void add_pad(int c) { if (nPad < MAX_OBJ) padC[nPad++] = c; }
static void add_spike(int c) { if (nSpk < MAX_OBJ) spikeC[nSpk++] = c; }
static void add_dash(int c, float y) { if (nDash < MAX_OBJ) { dashX[nDash] = c * COLW; dashY[nDash] = y; nDash++; } }
static void add_cp(int c) { if (nCp < MAX_OBJ) cpX[nCp++] = c * COLW; }

static void build_level(int a) {
    nRings = nEnemies = nSpr = nPad = nSpk = nDash = nCp = 0;
    set_palette(a);
    NCOL = 1100;
    if (a == 1) {
        // Zonas: costa -> vila -> aqueduto -> colina dos moinhos
        seg_zone(0, 250, 0); seg_zone(250, 560, 1); seg_zone(560, 830, 2); seg_zone(830, 1100, 3);
        seg_flat(0, 30, 190); seg_sine(30, 130, 190, 14, 50); seg_flat(130, 170, 190); seg_pit(170, 182);
        seg_flat(182, 290, 190); seg_ramp(290, 330, 190, 160); seg_flat(330, 400, 160);
        seg_ramp(400, 440, 160, 190); seg_flat(440, 470, 190); seg_pit(470, 486); seg_flat(486, 560, 190);
        seg_ramp(560, 600, 190, 150); seg_flat(600, 640, 150); seg_pit(640, 660); seg_flat(660, 720, 150);
        seg_pit(720, 736); seg_flat(736, 780, 150); seg_ramp(780, 830, 150, 190);
        seg_sine(830, 930, 190, 28, 100); seg_sine(930, 1010, 190, 20, 80); seg_flat(1010, 1100, 190);
        cpX[nCp++] = 50.0f; add_cp(240); add_cp(540); add_cp(680);
        int pd[] = {20, 150, 260, 360, 500, 610, 745, 1020};
        for (int i = 0; i < 8; i++) add_pad(pd[i]);
        int sp[] = {215, 275, 380, 530, 700};
        for (int i = 0; i < 5; i++) add_spring(sp[i]);
        add_dash(172, 130); add_dash(478, 135); add_dash(650, 100); add_dash(728, 108); add_dash(905, 130);
        int sk[] = {450, 515, 625, 706, 960, 1040, 1055};
        for (int i = 0; i < 7; i++) add_spike(sk[i]);
        int w[] = {60, 140, 210, 270, 360, 450, 520, 620, 690, 760, 960, 1040};
        for (int i = 0; i < 12; i++) add_enemy(w[i], 0);
        int f[] = {90, 190, 300, 420, 560, 650, 800, 870, 990};
        for (int i = 0; i < 9; i++) add_enemy(f[i], 1);
        rings_line(15, 1070, 10, 26);
        rings_arc(166, 186, 160, 42); rings_arc(466, 490, 160, 45);
        rings_arc(636, 664, 130, 45); rings_arc(716, 740, 130, 42);
    } else {
        seg_zone(0, 206, 3); seg_zone(206, 370, 1); seg_zone(370, 600, 0); seg_zone(600, 800, 2); seg_zone(800, 1100, 3);
        seg_flat(0, 30, 190); seg_sine(30, 190, 190, 30, 80); seg_pit(190, 206);
        seg_flat(206, 260, 185); seg_ramp(260, 300, 185, 225); seg_flat(300, 340, 225);
        seg_pit(340, 370); seg_flat(370, 440, 200); seg_sine(440, 600, 200, 32, 80);
        seg_pit(600, 625); seg_flat(625, 700, 190); seg_ramp(700, 740, 190, 150);
        seg_flat(740, 760, 150); seg_pit(760, 800); seg_flat(800, 860, 190);
        seg_sine(860, 1020, 190, 35, 80); seg_flat(1020, 1100, 190);
        cpX[nCp++] = 50.0f; add_cp(210); add_cp(375); add_cp(805);
        add_pad(15); add_pad(215); add_pad(320); add_pad(640); add_pad(810);
        add_spring(230); add_spring(660);
        add_dash(338, 150); add_dash(615, 140); add_dash(780, 115);
        int s2[] = {225, 400, 412, 650, 670, 880, 900, 960};
        for (int i = 0; i < 8; i++) add_spike(s2[i]);
        int w2[] = {70, 120, 235, 310, 410, 470, 540, 660, 840, 900, 980};
        for (int i = 0; i < 11; i++) add_enemy(w2[i], 0);
        int f2[] = {90, 180, 280, 450, 520, 570, 680, 850, 930, 1000};
        for (int i = 0; i < 10; i++) add_enemy(f2[i], 1);
        rings_line(12, 1070, 9, 26);
        rings_arc(188, 208, 150, 40); rings_arc(338, 372, 165, 50);
        rings_arc(598, 627, 150, 50); rings_arc(758, 802, 120, 50);
    }
    LEVEL_W = (float)(NCOL * COLW);
    GOAL_X = 1080.0f * COLW;
}

static void reset_objects(void) {
    for (int i = 0; i < nRings; i++) rings[i].got = false;
    for (int i = 0; i < nEnemies; i++) {
        Enemy *e = &enemies[i];
        e->alive = true; e->dir = 1.0f;
        e->x = (e->minx + e->maxx) / 2.0f;
        e->y = e->type ? 120.0f : ground_at(e->x + 8.0f) - 16.0f;
    }
    for (int i = 0; i < MAX_PARTS; i++) parts[i].on = false;
}

static void snap_camera(void) {
    camx = px - 160.0f;
    if (camx < 0) camx = 0;
    if (camx > LEVEL_W - SCREEN_W) camx = LEVEL_W - SCREEN_W;
    camy = (py + 10.0f) - 170.0f;
    if (camy < -90.0f) camy = -90.0f;
    if (camy > 20.0f) camy = 20.0f;
}

static void respawn(void) {
    px = cpX[cpIndex];
    py = ground_at(px + SIZE / 2) - SIZE;
    vx = vy = 0;
    onGround = true; jumped = homed = sliding = stomping = false;
    homeT = 0; inv = 60; ringCount = 0; facing = 1; dashCD = 0;
    snap_camera();
}

static void start_act(int a) {
    act = a;
    build_level(a);
    reset_objects();
    cpIndex = 0; meter = 0; frames = 0; kills = 0; ringsGot = 0; shake = 0; curZone = -1; zoneT = 0;
    for (int i = 0; i < 6; i++) { trailX[i] = 0; trailY[i] = 0; }
    respawn();
    inv = 0;
    state = ST_PLAY;
}

static void lose_life(void) {
    lives--;
    sfx(SFX_HIT);
    if (lives < 0) { state = ST_GAMEOVER; return; }
    respawn();
}

static void hurt(void) {
    if (inv > 0) return;
    if (ringCount > 0) {
        int n = ringCount > 12 ? 12 : ringCount;
        for (int i = 0; i < n; i++) {
            float a = frand() * TAU;
            spawn(px + 10, py + 10, cosf(a) * 3.0f, sinf(a) * 3.0f - 2.0f, 3.0f, 45, 255, 215, 0, 0.18f);
        }
        ringCount = 0; inv = 120; vy = -4.0f; vx = -facing * 3.0f;
        onGround = false; jumped = false; stomping = false; homeT = 0;
        shake = 8.0f; sfx(SFX_HIT);
    } else {
        lose_life();
    }
}

static void kill_enemy(Enemy *e) {
    e->alive = false; kills++;
    burst(e->x + 8, e->y + 8, 12, 3.2f, 255, 200, 60);
    sfx(SFX_KILL);
    meter += 12.0f; if (meter > 100.0f) meter = 100.0f;
}

static void clear_act(void) {
    int secs = (int)(frames / 60);
    int tb = 5000 - secs * 40;
    if (tb < 0) tb = 0;
    actScore = ringsGot * 50 + kills * 200 + tb;
    totalScore += actScore;
    rankCh = (actScore >= 9000) ? 'S' : (actScore >= 7000) ? 'A' : (actScore >= 5000) ? 'B' : 'C';
    sfx(SFX_GOAL);
    for (int i = 0; i < 40; i++) {
        float a = frand() * TAU, s = 1.0f + frand() * 4.0f;
        spawn(px + 10, py, cosf(a) * s, sinf(a) * s - 3.0f, 3.0f, 60, 120 + (int)(frand() * 135), 120 + (int)(frand() * 135), 255, 0.1f);
    }
    state = ST_CLEAR;
}

// ----------------------------------------------------------------------------
//  Atualizacao do jogo
// ----------------------------------------------------------------------------
static void update_play(u32 down, u32 held, circlePosition cp) {
    frames++;
    if (inv > 0) inv--;
    if (dashCD > 0) dashCD--;
    { int zn = zone_at(px + 10.0f); if (zn != curZone) { curZone = zn; zoneT = 130; } if (zoneT > 0) zoneT--; }
    if (boostFlash > 0) boostFlash--;
    if (shake > 0) { shake *= 0.85f; if (shake < 0.3f) shake = 0; }

    bool right = (held & KEY_DRIGHT) || cp.dx > 25;
    bool left = (held & KEY_DLEFT) || cp.dx < -25;
    bool downKey = (held & KEY_DDOWN) || cp.dy < -40;
    bool downPress = downKey && !prevDown;
    prevDown = downKey;
    if (right && !left) facing = 1;
    else if (left && !right) facing = -1;

    // Boost
    bool boosting = (held & (KEY_B | KEY_R)) && meter > 0.0f;
    if (boosting) {
        meter -= 0.7f; if (meter < 0) meter = 0;
        if (fabsf(vx) < BOOST_SPEED) vx += facing * 0.35f;
        if (!wasBoost) sfx(SFX_BOOST);
        if (frames % 2 == 0)
            spawn(px + 10 - facing * 12, py + 6 + frand() * 10, -facing * (1.5f + frand()), (frand() - 0.5f),
                  4.0f, 14, 80 + (int)(frand() * 120), 200, 255, 0.0f);
    }
    wasBoost = boosting;

    // Deslizar
    if (!onGround) sliding = false;
    else if (downKey && fabsf(vx) > 1.5f) sliding = true;
    else if (!downKey || fabsf(vx) < 0.6f) sliding = false;

    // Movimento horizontal
    float acc = onGround ? ACC : ACC * 2.0f;
    float dec = onGround ? DEC : 0.1f;
    if (sliding) {
        if (vx > 0) vx -= SLIDE_FRC; else if (vx < 0) vx += SLIDE_FRC;
        if (frames % 3 == 0) dust(px + 10, py + SIZE, 1);
    } else if (left && !right) {
        if (vx > 0) vx -= dec; else if (vx > -TOP_SPEED) vx -= acc;
        if (onGround && vx > 3.0f && frames % 3 == 0) dust(px + 10, py + SIZE, 1);
    } else if (right && !left) {
        if (vx < 0) vx += dec; else if (vx < TOP_SPEED) vx += acc;
        if (onGround && vx < -3.0f && frames % 3 == 0) dust(px + 10, py + SIZE, 1);
    } else if (onGround && !boosting) {
        if (vx > 0) { vx -= FRC; if (vx < 0) vx = 0; }
        else if (vx < 0) { vx += FRC; if (vx > 0) vx = 0; }
    }
    if (!boosting && onGround && !sliding && fabsf(vx) > TOP_SPEED) vx *= 0.985f;

    float cx = px + SIZE / 2;
    if (onGround) {
        float a = ground_at(cx - 8), b = ground_at(cx + 8);
        if (a < PIT && b < PIT) vx += SLOPE * (sliding ? 1.6f : 1.0f) * ((b - a) / 16.0f);
    }

    // Pulo / homing
    if (down & KEY_A) {
        if (onGround) {
            vy = -JUMP_FORCE; onGround = false; jumped = true; homed = false; sliding = false;
            sfx(SFX_JUMP); dust(px + 10, py + SIZE, 3);
        } else if (!homed && homeT == 0 && !stomping) {
            int best = -1; float bestD = 130.0f;
            for (int i = 0; i < nEnemies; i++) {
                if (!enemies[i].alive) continue;
                float dx = (enemies[i].x + 8) - cx, dy = (enemies[i].y + 8) - (py + SIZE / 2);
                float d = sqrtf(dx * dx + dy * dy);
                if (d < bestD) { bestD = d; best = i; }
            }
            if (best >= 0) {
                float dx = (enemies[best].x + 8) - cx, dy = (enemies[best].y + 8) - (py + SIZE / 2);
                vx = dx / bestD * HOME_SPEED; vy = dy / bestD * HOME_SPEED;
                if (dx > 1) facing = 1; else if (dx < -1) facing = -1;
                homeT = 12; homed = true; jumped = true;
                sfx(SFX_HOME);
            }
        }
    }
    // Stomp
    if (downPress && !onGround && !stomping && homeT == 0) {
        stomping = true; vy = STOMP_SPEED; vx *= 0.4f; sfx(SFX_HOME);
    }
    if (!onGround && jumped && homeT == 0 && !stomping && !(held & KEY_A) && vy < -JUMP_CUT) vy = -JUMP_CUT;
    if (homeT > 0) homeT--;
    else if (stomping) vy = STOMP_SPEED;
    else if (!onGround) { vy += GRAVITY; if (vy > 12.0f) vy = 12.0f; }

    px += vx; py += vy;
    if (px < 0) { px = 0; vx = 0; }
    if (px > LEVEL_W - SIZE) { px = LEVEL_W - SIZE; vx = 0; }

    // Colisao com o chao
    cx = px + SIZE / 2;
    float gt = ground_at(cx);
    float feet = py + SIZE;
    if (onGround) {
        if (gt < PIT && gt - feet <= 6.0f + fabsf(vx)) py = gt - SIZE;
        else onGround = false;
    } else if (gt < PIT && feet >= gt) {
        if (vy >= 0 && feet - gt <= 14.0f + vy) {
            float lvy = vy;
            bool wasStomp = stomping;
            py = gt - SIZE; vy = 0; onGround = true; jumped = false; homed = false; homeT = 0; stomping = false;
            if (wasStomp) {
                shake = 7.0f; dust(px + 10, py + SIZE, 10); burst(px + 10, py + SIZE, 8, 3.0f, 255, 255, 255);
                sfx(SFX_SPRING);
                for (int i = 0; i < nEnemies; i++) {
                    Enemy *e = &enemies[i];
                    if (e->alive && fabsf((e->x + 8) - cx) < 42.0f && fabsf((e->y + 8) - (py + 10)) < 34.0f) kill_enemy(e);
                }
            } else if (lvy > 4.0f) dust(px + 10, py + SIZE, 4);
        } else {
            px -= vx; vx = 0;
        }
    }
    if (py > SCREEN_H + 60.0f) { lose_life(); return; }

    cx = px + SIZE / 2;
    float cy = py + SIZE / 2;

    // Boost pads
    for (int i = 0; i < nPad; i++) {
        float bx = padC[i] * COLW + 4;
        if (onGround && fabsf(cx - bx) < 14.0f && vx < 10.5f) {
            vx = 11.0f; facing = 1; boostFlash = 25; sfx(SFX_BOOST);
            burst(px + 10, py + SIZE, 8, 3.5f, 255, 170, 40);
        }
    }
    // Molas
    for (int i = 0; i < nSpr; i++) {
        float sx = springC[i] * COLW + 4;
        float sy = ground_at(sx) - 6.0f;
        float f = py + SIZE;
        if (fabsf(cx - sx) < 14.0f && f >= sy - 4.0f && f <= sy + 14.0f && vy >= 0) {
            vy = -11.0f; onGround = false; jumped = true; homed = false; stomping = false;
            sfx(SFX_SPRING); burst(sx, sy, 8, 3.0f, 255, 240, 80);
        }
    }
    // Dash rings
    for (int i = 0; i < nDash; i++) {
        if (dashCD == 0 && fabsf(cx - dashX[i]) < 18.0f && fabsf(cy - dashY[i]) < 18.0f) {
            vx = 9.0f; vy = -5.0f; homeT = 14; jumped = true; onGround = false;
            homed = false; stomping = false; facing = 1; dashCD = 20;
            sfx(SFX_DASH); burst(dashX[i], dashY[i], 14, 4.0f, 255, 160, 40);
        }
    }
    // Espinhos
    for (int i = 0; i < nSpk; i++) {
        float sx = spikeC[i] * COLW;
        float g = ground_at(sx + 8.0f);
        if (g < PIT && cx > sx - 4.0f && cx < sx + 20.0f && (py + SIZE) > g - 10.0f && py < g) { hurt(); if (state != ST_PLAY) return; }
    }
    // Aneis
    for (int i = 0; i < nRings; i++) {
        if (rings[i].got) continue;
        if (fabsf(rings[i].x - cx) < 14.0f && fabsf(rings[i].y - cy) < 14.0f) {
            rings[i].got = true; ringCount++; ringsGot++;
            meter += 6.0f; if (meter > 100.0f) meter = 100.0f;
            burst(rings[i].x, rings[i].y, 4, 1.8f, 255, 235, 120);
            if ((int)frames - lastRingSfx > 3) { sfx(SFX_RING); lastRingSfx = (int)frames; }
        }
    }
    // Inimigos
    bool attacking = (!onGround && jumped) || homeT > 0 || sliding || stomping;
    for (int i = 0; i < nEnemies; i++) {
        Enemy *e = &enemies[i];
        if (!e->alive) continue;
        e->ph += 0.08f;
        e->x += e->dir * (e->type ? 0.9f : 0.6f);
        if (e->x > e->maxx) e->dir = -1.0f;
        if (e->x < e->minx) e->dir = 1.0f;
        if (e->type) e->y = 120.0f + sinf(e->ph) * 18.0f;
        else {
            float g = ground_at(e->x + 8.0f);
            if (g >= PIT) { e->dir = -e->dir; e->x += e->dir * 3.0f; }
            else e->y = g - 16.0f;
        }
        if (fabsf(cx - (e->x + 8)) < 16.0f && fabsf(cy - (e->y + 8)) < 16.0f) {
            if (attacking) {
                kill_enemy(e);
                if (!onGround) { vy = -4.5f; homeT = 0; homed = false; stomping = false; jumped = true; }
            } else {
                hurt();
                if (state != ST_PLAY) return;
            }
        }
    }
    // Checkpoints e meta
    for (int i = 1; i < nCp; i++)
        if (px > cpX[i] && cpIndex < i) { cpIndex = i; sfx(SFX_CP); burst(px + 10, py, 10, 3.0f, 100, 220, 255); }
    if (px > GOAL_X) clear_act();

    // Rastro de velocidade
    trailX[trailI] = px; trailY[trailI] = py;
    trailI = (trailI + 1) % 6;
}

static void update_camera(void) {
    float tx = px - 160.0f + vx * 12.0f;
    if (tx < 0) tx = 0;
    if (tx > LEVEL_W - SCREEN_W) tx = LEVEL_W - SCREEN_W;
    camx += (tx - camx) * 0.12f;
    float ty = (py + 10.0f) - 170.0f;
    if (ty < -90.0f) ty = -90.0f;
    if (ty > 20.0f) ty = 20.0f;
    camy += (ty - camy) * 0.08f;
    if (shake > 0) { shX = (frand() - 0.5f) * shake; shY = (frand() - 0.5f) * shake; }
    else { shX = 0; shY = 0; }
}

// ----------------------------------------------------------------------------
//  Desenho
// ----------------------------------------------------------------------------
static void text_at(const char *s, float x, float y, float sc, u32 clr, bool center) {
    C2D_Text t;
    C2D_TextParse(&t, tbuf, s);
    C2D_TextOptimize(&t);
    float w = 0, h = 0;
    C2D_TextGetDimensions(&t, sc, sc, &w, &h);
    if (center) x -= w / 2.0f;
    C2D_DrawText(&t, C2D_WithColor, x + 1.0f, y + 1.0f, 0, sc, sc, C2D_Color32(0, 0, 0, 200));
    C2D_DrawText(&t, C2D_WithColor, x, y, 0, sc, sc, clr);
}

static void draw_windmill(float wx, float base, float s) {
    float th = 74.0f * s;
    C2D_DrawTriangle(wx - 16 * s, base, pal.mill, wx + 16 * s, base, pal.mill, wx - 9 * s, base - th, pal.mill, 0);
    C2D_DrawTriangle(wx + 16 * s, base, pal.mill, wx + 9 * s, base - th, pal.mill, wx - 9 * s, base - th, pal.mill, 0);
    C2D_DrawTriangle(wx - 13 * s, base - th, pal.roof, wx + 13 * s, base - th, pal.roof, wx, base - th - 18 * s, pal.roof, 0);
    C2D_DrawRectSolid(wx - 4 * s, base - 14 * s, 0, 8 * s, 14 * s, pal.roof);
    float hyy = base - th + 2 * s;
    for (int i = 0; i < 4; i++) {
        float a = frames * 0.025f + i * TAU / 4.0f;
        C2D_DrawLine(wx, hyy, pal.roof, wx + cosf(a) * 38.0f * s, hyy + sinf(a) * 38.0f * s, pal.roof, 4.0f * s + 1.0f, 0);
    }
    C2D_DrawCircleSolid(wx, hyy, 0, 5 * s, pal.mill);
}

static void draw_house(float x, float base, float w, float h, int k) {
    C2D_DrawRectSolid(x, base - h, 0, w, h, pal.wall);
    C2D_DrawRectSolid(x + w * 0.72f, base - h, 0, w * 0.28f, h, pal.wallSh);
    C2D_DrawRectSolid(x + w * 0.2f, base - h - 22, 0, 8, 14, pal.wallSh);
    C2D_DrawTriangle(x - 5, base - h, pal.roofT, x + w / 2, base - h - 22, pal.roofT, x + w / 2, base - h, pal.roofT, 0);
    C2D_DrawTriangle(x + w / 2, base - h - 22, pal.roofD, x + w + 5, base - h, pal.roofD, x + w / 2, base - h, pal.roofD, 0);
    int n = 2 + (k & 1);
    for (int i = 0; i < n; i++) {
        float wx = x + 8 + i * (w - 16) / n;
        C2D_DrawRectSolid(wx, base - h + 16, 0, 8, 12, pal.winC);
        C2D_DrawCircleSolid(wx + 4, base - h + 16, 0, 4, pal.winC);
    }
    C2D_DrawRectSolid(x + w / 2 - 6, base - 20, 0, 12, 20, pal.wood);
    C2D_DrawCircleSolid(x + w / 2, base - 20, 0, 6, pal.wood);
}

static void draw_tower(float x, float base, float h) {
    C2D_DrawRectSolid(x, base - h, 0, 26, h, pal.wall);
    C2D_DrawRectSolid(x + 19, base - h, 0, 7, h, pal.wallSh);
    C2D_DrawTriangle(x - 4, base - h, pal.roofT, x + 30, base - h, pal.roofD, x + 13, base - h - 26, pal.roofT, 0);
    C2D_DrawRectSolid(x + 8, base - h + 10, 0, 10, 16, pal.winC);
    C2D_DrawCircleSolid(x + 13, base - h + 10, 0, 5, pal.winC);
}

static void draw_aqueduct(float x, float base) {
    C2D_DrawRectSolid(x, base - 90, 0, 121, 90, pal.stoneB);
    C2D_DrawRectSolid(x + 70, base - 90, 0, 51, 90, pal.stoneJ);
    C2D_DrawCircleSolid(x + 60, base - 36, 0, 34, pal.seaTop);
    C2D_DrawRectSolid(x + 26, base - 36, 0, 68, 36, pal.seaTop);
    C2D_DrawRectSolid(x - 2, base - 98, 0, 125, 9, pal.stoneA);
}

static void draw_cypress(float x, float base) {
    u32 g1 = C2D_Color32(35, 105, 60, 255), g2 = C2D_Color32(50, 130, 70, 255);
    C2D_DrawTriangle(x - 9, base, g1, x + 9, base, g1, x, base - 56, g2, 0);
    C2D_DrawRectSolid(x - 1.5f, base - 4, 0, 3, 6, pal.wood);
}

static void draw_boat(float x, float y) {
    u32 white = C2D_Color32(255, 255, 255, 255);
    C2D_DrawTriangle(x, y, pal.wood, x + 32, y, pal.wood, x + 24, y + 7, pal.roofD, 0);
    C2D_DrawTriangle(x + 4, y, pal.wood, x + 20, y + 7, pal.roofD, x + 24, y + 7, pal.roofD, 0);
    C2D_DrawRectSolid(x + 15, y - 28, 0, 1.5f, 28, pal.wood);
    C2D_DrawTriangle(x + 16, y - 28, white, x + 16, y - 2, white, x + 30, y - 2, C2D_Color32(225, 235, 250, 255), 0);
    C2D_DrawTriangle(x + 14, y - 22, white, x + 14, y - 2, white, x + 3, y - 2, C2D_Color32(225, 235, 250, 255), 0);
}

static void draw_background(void) {
    C2D_DrawRectangle(-30, 0, 0, 460, SCREEN_H, pal.skyTop, pal.skyTop, pal.skyBot, pal.skyBot);
    float hy = 150.0f - camy * 0.3f;
    // sol
    float sx = ((act == 1) ? 310.0f : 120.0f) + EO(-9.0f);
    float sy = ((act == 1) ? 55.0f : hy - 30.0f) - camy * 0.05f;
    C2D_DrawCircleSolid(sx, sy, 0, 40, col_a(pal.sun, 50));
    C2D_DrawCircleSolid(sx, sy, 0, 30, col_a(pal.sun, 110));
    C2D_DrawCircleSolid(sx, sy, 0, 21, pal.sun);
    // ilhas e montanhas distantes
    int k0 = (int)floorf(camx * 0.1f / 220.0f);
    for (int j = -1; j < 3; j++) {
        int k = k0 + j;
        float bx = k * 220.0f - camx * 0.1f + EO(-7.0f);
        float h = 40.0f + (float)(hashi(k) % 40);
        C2D_DrawTriangle(bx, hy + 8, pal.mount, bx + 120, hy + 8 - h, pal.mount, bx + 240, hy + 8, pal.mount, 0);
    }
    // nuvens
    int c0 = (int)floorf(camx * 0.22f / 190.0f);
    for (int j = -1; j < 4; j++) {
        int k = c0 + j;
        float cx = k * 190.0f + (float)(hashi(k + 77) % 60) - camx * 0.22f + EO(-5.0f);
        float cy = 18.0f + (float)(hashi(k + 5) % 60) - camy * 0.05f;
        C2D_DrawCircleSolid(cx, cy, 0, 14, pal.cloud);
        C2D_DrawCircleSolid(cx + 16, cy - 5, 0, 17, pal.cloud);
        C2D_DrawCircleSolid(cx + 34, cy, 0, 13, pal.cloud);
        C2D_DrawRectSolid(cx, cy, 0, 34, 13, pal.cloud);
    }
    // mar
    C2D_DrawRectangle(-30, hy, 0, 460, 56, pal.seaTop, pal.seaTop, pal.seaBot, pal.seaBot);
    C2D_DrawRectSolid(-30, hy + 55, 0, 460, 300, pal.seaBot);
    for (int i = 0; i < 14; i++) {
        float bx = fmodf(i * 53.0f - camx * 0.12f, 440.0f);
        if (bx < 0) bx += 440.0f;
        u8 al = (u8)(150.0f + 90.0f * sinf(frames * 0.08f + i));
        C2D_DrawRectSolid(bx - 20 + EO(-6.0f), hy + 6 + (float)((i * 13) % 40), 0, 8.0f + (i % 3) * 4, 1.5f, C2D_Color32(255, 255, 255, al));
    }
    // barcos (costa)
    int b0 = (int)floorf(camx * 0.25f / 300.0f);
    for (int j = -1; j < 3; j++) {
        int k = b0 + j;
        float L = k * 300.0f + 60.0f + (float)(hashi(k + 3) % 120);
        if (zone_at((L - 200.0f) / 0.25f) != 0) continue;
        draw_boat(L - camx * 0.25f + EO(-5.0f), hy + 24.0f + sinf(frames * 0.05f + k) * 1.5f);
    }
    // cidade / aqueduto / moinhos (camada do meio)
    int t0 = (int)floorf(camx * 0.4f / 120.0f);
    for (int j = -1; j < 5; j++) {
        int k = t0 + j;
        float L = k * 120.0f;
        int z = zone_at((L - 200.0f) / 0.4f);
        float base = hy + 46.0f;
        float x = L - camx * 0.4f + EO(-4.0f);
        unsigned hh = hashi(k);
        if (z == 1) {
            if (k % 5 == 0) draw_tower(x + 40, base, 90.0f + (float)(hh % 20));
            else draw_house(x + (float)(hh % 18), base, 64.0f + (float)(hh % 34), 52.0f + (float)(hh % 34), k);
        } else if (z == 2) {
            draw_aqueduct(x, base);
        } else if (z == 3) {
            if (hh % 3 == 0) draw_windmill(x + 50, base, 1.0f);
            else draw_cypress(x + 40, base);
        } else if (k % 7 == 0) {
            draw_windmill(x + 50, base, 0.9f);
        }
    }
    // camada proxima
    int n0 = (int)floorf(camx * 0.55f / 150.0f);
    for (int j = -1; j < 5; j++) {
        int k = n0 + j;
        float L = k * 150.0f + (float)(hashi(k) % 30);
        int z = zone_at((L - 200.0f) / 0.55f);
        float x = L - camx * 0.55f + EO(-2.5f);
        if (z == 3) C2D_DrawCircleSolid(x + 70, hy + 78.0f, 0, 70.0f + (float)(hashi(k + 9) % 35), pal.hill);
        else if (z == 0) C2D_DrawCircleSolid(x + 60, hy + 92.0f, 0, 52.0f + (float)(hashi(k + 9) % 20), pal.sandB);
        else if (z == 1) {
            C2D_DrawRectSolid(x, hy + 22, 0, 120, 30, pal.stoneB);
            C2D_DrawRectSolid(x - 3, hy + 18, 0, 126, 6, pal.stoneA);
            C2D_DrawCircleSolid(x + 20, hy + 19, 0, 9, C2D_Color32(60, 160, 80, 255));
            C2D_DrawCircleSolid(x + 98, hy + 19, 0, 8, C2D_Color32(70, 170, 85, 255));
        }
    }
}

static void draw_palm(float x, float gy) {
    u32 trunk = C2D_Color32(120, 80, 40, 255);
    u32 leaf = (act == 1) ? C2D_Color32(40, 150, 60, 255) : C2D_Color32(70, 100, 50, 255);
    C2D_DrawLine(x, gy + 2, trunk, x + 6, gy - 28, trunk, 5.0f, 0);
    C2D_DrawLine(x + 6, gy - 28, trunk, x + 2, gy - 52, trunk, 4.0f, 0);
    float tx = x + 2, ty = gy - 52;
    for (int i = 0; i < 5; i++) {
        float a = -3.14159f + i * 3.14159f / 4.0f;
        float ex = tx + cosf(a) * 26.0f, ey = ty + sinf(a) * 10.0f + 12.0f;
        C2D_DrawTriangle(tx, ty - 3, leaf, tx, ty + 3, leaf, ex, ey, leaf, 0);
    }
}

static void draw_olive(float x, float gy) {
    u32 leaf = (act == 1) ? C2D_Color32(110, 155, 85, 255) : C2D_Color32(95, 110, 70, 255);
    C2D_DrawLine(x, gy + 2, pal.wood, x + 2, gy - 20, pal.wood, 4.0f, 0);
    C2D_DrawCircleSolid(x + 2, gy - 27, 0, 11, leaf);
    C2D_DrawCircleSolid(x - 7, gy - 20, 0, 8, leaf);
    C2D_DrawCircleSolid(x + 11, gy - 20, 0, 8, leaf);
}
static void draw_lamp(float x, float gy) {
    u32 iron = C2D_Color32(40, 40, 55, 255);
    C2D_DrawRectSolid(x + 3, gy - 46, 0, 2.5f, 48, iron);
    C2D_DrawRectSolid(x - 1, gy - 56, 0, 10, 10, C2D_Color32(255, 225, 130, 255));
    C2D_DrawCircleSolid(x + 4, gy - 51, 0, 13, col_a(C2D_Color32(255, 225, 130, 255), (act == 1) ? 40 : 90));
}
static void draw_barrel(float x, float gy) {
    C2D_DrawRectSolid(x, gy - 14, 0, 13, 15, pal.wood);
    C2D_DrawRectSolid(x, gy - 11, 0, 13, 1.5f, C2D_Color32(60, 40, 25, 255));
    C2D_DrawRectSolid(x, gy - 4, 0, 13, 1.5f, C2D_Color32(60, 40, 25, 255));
}
static void draw_pot(float x, float gy) {
    C2D_DrawTriangle(x, gy - 12, pal.roofT, x + 11, gy - 12, pal.roofT, x + 3, gy + 1, pal.roofD, 0);
    C2D_DrawTriangle(x + 11, gy - 12, pal.roofT, x + 8, gy + 1, pal.roofD, x + 3, gy + 1, pal.roofD, 0);
    C2D_DrawCircleSolid(x + 5, gy - 16, 0, 6, C2D_Color32(60, 160, 80, 255));
    C2D_DrawCircleSolid(x + 7, gy - 19, 0, 2.2f, pal.flower);
}

static void draw_ground_col(int c, float sx, float gy, int z) {
    bool alt = ((c / 3) & 1) != 0;
    float h = SCREEN_H - (gy + 5.0f);
    if (z == 0) {
        C2D_DrawRectSolid(sx, gy, 0, COLW + 1, 4, alt ? pal.sandA : pal.sandB);
        if (h > 0) C2D_DrawRectangle(sx, gy + 4, 0, COLW + 1, h + 1, pal.sandB, pal.sandB, pal.sandBot, pal.sandBot);
    } else if (z == 1) {
        C2D_DrawRectSolid(sx, gy, 0, COLW + 1, 5, alt ? pal.stoneA : pal.stoneB);
        if (h > 0) {
            C2D_DrawRectangle(sx, gy + 5, 0, COLW + 1, h, pal.stoneB, pal.stoneB, pal.stoneBot, pal.stoneBot);
            C2D_DrawRectSolid(sx, gy + 13, 0, COLW + 1, 1, pal.stoneJ);
            C2D_DrawRectSolid(sx, gy + 25, 0, COLW + 1, 1, pal.stoneJ);
            C2D_DrawRectSolid(sx + ((c & 1) ? 0.0f : 4.0f), gy + 5, 0, 1, 8, pal.stoneJ);
            C2D_DrawRectSolid(sx + ((c & 1) ? 4.0f : 0.0f), gy + 14, 0, 1, 11, pal.stoneJ);
        }
    } else if (z == 2) {
        float by = gy + 16.0f;
        if (by < SCREEN_H) {
            C2D_DrawRectangle(sx, by, 0, COLW + 1, SCREEN_H - by, col_a(pal.seaTop, 190), col_a(pal.seaTop, 190), pal.seaBot, pal.seaBot);
            if ((c % 6) < 2) C2D_DrawRectangle(sx, by, 0, COLW + 1, SCREEN_H - by, pal.stoneB, pal.stoneB, pal.stoneBot, pal.stoneBot);
        }
        C2D_DrawRectSolid(sx, gy, 0, COLW + 1, 4, pal.stoneA);
        C2D_DrawRectSolid(sx, gy + 4, 0, COLW + 1, 12, pal.stoneB);
        C2D_DrawRectSolid(sx, gy + 10, 0, COLW + 1, 1, pal.stoneJ);
        if ((c & 3) == 0) C2D_DrawRectSolid(sx, gy + 4, 0, 1, 6, pal.stoneJ);
    } else {
        C2D_DrawRectSolid(sx, gy, 0, COLW + 1, 5, alt ? pal.grass : pal.grassHi);
        if (h > 0) C2D_DrawRectangle(sx, gy + 5, 0, COLW + 1, h, alt ? pal.dirtA : pal.dirtB,
                                     alt ? pal.dirtA : pal.dirtB, pal.dirtBot, pal.dirtBot);
    }
}

static void draw_sonic(float x, float y) {
    float cx = X(x + SIZE / 2, 2.0f), cy = Y(y + SIZE / 2);
    float f = (float)facing;
    u32 blue = C2D_Color32(30, 85, 225, 255), blue2 = C2D_Color32(15, 50, 165, 255);
    u32 light = C2D_Color32(80, 135, 255, 255), peach = C2D_Color32(250, 205, 150, 255);
    u32 white = C2D_Color32(255, 255, 255, 255), red = C2D_Color32(225, 35, 35, 255);
    u32 black = C2D_Color32(10, 10, 20, 255);
    bool ball = (!onGround && jumped) || homeT > 0 || stomping;
    if (ball) {
        float a = frames * 0.6f;
        for (int i = 0; i < 6; i++) {
            float a0 = a + i * TAU / 6.0f;
            C2D_DrawTriangle(cx + cosf(a0 - 0.4f) * 7, cy + sinf(a0 - 0.4f) * 7, blue2,
                             cx + cosf(a0 + 0.4f) * 7, cy + sinf(a0 + 0.4f) * 7, blue2,
                             cx + cosf(a0) * 14, cy + sinf(a0) * 14, blue2, 0);
        }
        C2D_DrawCircleSolid(cx, cy, 0, 9, blue);
        C2D_DrawCircleSolid(cx - 2, cy - 3, 0, 4, light);
        if (stomping) C2D_DrawTriangle(cx - 6, cy - 6, C2D_Color32(255, 255, 255, 160), cx + 6, cy - 6, C2D_Color32(255, 255, 255, 160), cx, cy - 26, C2D_Color32(255, 255, 255, 0), 0);
    } else if (sliding) {
        float by = cy + 4;
        C2D_DrawTriangle(cx - f * 5, by - 6, blue2, cx - f * 17, by - 4, blue2, cx - f * 5, by + 2, blue2, 0);
        C2D_DrawCircleSolid(cx, by, 0, 8, blue);
        C2D_DrawCircleSolid(cx + f * 5, by + 1, 0, 4, peach);
        C2D_DrawCircleSolid(cx + f * 4, by - 2, 0, 2.5f, white);
        C2D_DrawCircleSolid(cx + f * 9, by + 6, 0, 4, red);
        C2D_DrawCircleSolid(cx + f * 1, by + 7, 0, 3.5f, red);
    } else {
        C2D_DrawTriangle(cx - f * 5, cy - 8, blue2, cx - f * 17, cy - 11, blue2, cx - f * 5, cy - 1, blue2, 0);
        C2D_DrawTriangle(cx - f * 5, cy - 3, blue2, cx - f * 18, cy + 2, blue2, cx - f * 5, cy + 5, blue2, 0);
        C2D_DrawTriangle(cx - f * 5, cy + 2, blue2, cx - f * 15, cy + 10, blue2, cx - f * 3, cy + 7, blue2, 0);
        C2D_DrawCircleSolid(cx, cy, 0, 9, blue);
        C2D_DrawCircleSolid(cx - f * 2, cy - 4, 0, 4, light);
        C2D_DrawCircleSolid(cx + f * 5, cy + 3, 0, 5.5f, peach);
        C2D_DrawCircleSolid(cx + f * 3, cy - 3, 0, 4.2f, white);
        C2D_DrawCircleSolid(cx + f * 4.5f, cy - 3, 0, 2.0f, black);
        C2D_DrawCircleSolid(cx + f * 9, cy + 1, 0, 1.6f, black);
        if (fabsf(vx) > 9.0f) {
            float a = frames * 0.9f;
            C2D_DrawCircleSolid(cx, cy + 9, 0, 6, red);
            C2D_DrawLine(cx + cosf(a) * 6, cy + 9 + sinf(a) * 6, white, cx - cosf(a) * 6, cy + 9 - sinf(a) * 6, white, 2.0f, 0);
        } else {
            float ph = frames * 0.05f * fabsf(vx) * 1.6f;
            if (onGround && fabsf(vx) < 0.2f) ph = 0;
            for (int i = 0; i < 2; i++) {
                float p = ph + i * 3.14159f;
                float fx = cx + (i ? -3.0f : 3.0f) + sinf(p) * 5.0f;
                float fy = cy + 9.0f - fmaxf(0.0f, cosf(p)) * 3.5f;
                C2D_DrawCircleSolid(fx, fy, 0, 3.8f, red);
                C2D_DrawRectSolid(fx - 3, fy - 1, 0, 6, 1.5f, white);
            }
        }
    }
}

static void draw_world(bool actors) {
    draw_background();
    int first = (int)(camx / COLW) - 1;
    if (first < 0) first = 0;
    int last = first + 54;
    if (last > NCOL - 1) last = NCOL - 1;

    // decoracao (atras do chao)
    for (int c = first; c <= last; c++) {
        if (gtop[c] >= PIT) continue;
        int z = gzone[c];
        unsigned hh = hashi(c);
        float dxp = X(c * COLW, -1.0f), dyp = Y(gtop[c]);
        if (z == 0 && hh % 41 == 0) draw_palm(dxp, dyp);
        else if (z == 3 && hh % 47 == 0) draw_olive(dxp, dyp);
        else if (z == 1) {
            if (hh % 29 == 0) draw_lamp(dxp, dyp);
            else if (hh % 17 == 3) draw_barrel(dxp, dyp);
            else if (hh % 19 == 5) draw_pot(dxp, dyp);
        }
    }
    // chao
    for (int c = first; c <= last; c++) {
        float g = gtop[c];
        float sx = X(c * COLW, 0);
        if (g >= PIT) {
            float hy = Y(228.0f) + sinf(frames * 0.1f + c * 0.7f) * 1.5f;
            C2D_DrawRectSolid(sx, hy, 0, COLW + 1, SCREEN_H, pal.hazard);
            C2D_DrawRectSolid(sx, hy, 0, COLW + 1, 2, pal.hazardHi);
            continue;
        }
        float gy = Y(g);
        if (gy > SCREEN_H) continue;
        draw_ground_col(c, sx, gy, gzone[c]);
        if (gzone[c] == 3 && hashi(c) % 7 == 0) C2D_DrawCircleSolid(sx + 4, gy - 2, 0, 2, pal.flower);
    }
    // meta: moinho gigante + bandeira
    {
        float wx = X(GOAL_X + 90.0f, 0), wb = Y(ground_at(GOAL_X) + 6.0f);
        if (wx > -90 && wx < SCREEN_W + 90) draw_windmill(wx, wb, 1.7f);
        float gx = X(GOAL_X, 0), gy = Y(ground_at(GOAL_X));
        if (gx > -40 && gx < SCREEN_W + 40) {
            C2D_DrawRectSolid(gx, gy - 64, 0, 5, 64, C2D_Color32(235, 235, 235, 255));
            bool flip = ((frames / 10) % 2) == 0;
            C2D_DrawRectSolid(gx + 5, gy - 64, 0, 26, 18, flip ? C2D_Color32(220, 40, 40, 255) : C2D_Color32(40, 80, 230, 255));
            C2D_DrawCircleSolid(gx + 18, gy - 55, 0, 5, C2D_Color32(255, 255, 255, 255));
        }
    }
    // pads, molas, aneis de impulso, espinhos
    for (int i = 0; i < nPad; i++) {
        float bx = X(padC[i] * COLW, 0), by = Y(ground_at(padC[i] * COLW + 4));
        if (bx < -30 || bx > SCREEN_W + 30) continue;
        C2D_DrawRectSolid(bx - 8, by - 3, 0, 24, 3, C2D_Color32(255, 140, 0, 255));
        bool b = ((frames / 6) % 2) == 0;
        u32 ch = b ? C2D_Color32(255, 240, 80, 255) : C2D_Color32(255, 200, 40, 255);
        C2D_DrawTriangle(bx - 4, by - 3, ch, bx - 4, by - 9, ch, bx + 2, by - 3, ch, 0);
        C2D_DrawTriangle(bx + 6, by - 3, ch, bx + 6, by - 9, ch, bx + 12, by - 3, ch, 0);
    }
    for (int i = 0; i < nSpr; i++) {
        float sx = X(springC[i] * COLW + 4, 0), sy = Y(ground_at(springC[i] * COLW + 4));
        if (sx < -30 || sx > SCREEN_W + 30) continue;
        if (zone_at(springC[i] * COLW) == 1) {
            // toldo de feira que serve de mola
            C2D_DrawRectSolid(sx - 11, sy - 12, 0, 2, 12, pal.wood);
            C2D_DrawRectSolid(sx + 9, sy - 12, 0, 2, 12, pal.wood);
            for (int k = 0; k < 6; k++)
                C2D_DrawRectSolid(sx - 12 + k * 4.0f, sy - 17, 0, 4, 6, (k & 1) ? C2D_Color32(250, 250, 250, 255) : C2D_Color32(215, 50, 50, 255));
            for (int k = 0; k < 6; k++)
                C2D_DrawCircleSolid(sx - 10 + k * 4.0f, sy - 11, 0, 2.2f, (k & 1) ? C2D_Color32(250, 250, 250, 255) : C2D_Color32(215, 50, 50, 255));
        } else {
            C2D_DrawRectSolid(sx - 9, sy - 4, 0, 18, 4, C2D_Color32(120, 120, 130, 255));
            C2D_DrawRectSolid(sx - 7, sy - 8, 0, 14, 4, C2D_Color32(220, 40, 40, 255));
            C2D_DrawRectSolid(sx - 9, sy - 12, 0, 18, 4, C2D_Color32(250, 235, 70, 255));
        }
    }
    for (int i = 0; i < nDash; i++) {
        float dx = X(dashX[i], 0), dy = Y(dashY[i]);
        if (dx < -30 || dx > SCREEN_W + 30) continue;
        float pulse = 1.0f + sinf(frames * 0.15f) * 0.12f;
        for (int k = 0; k < 12; k++) {
            float a = k * TAU / 12.0f;
            C2D_DrawCircleSolid(dx + cosf(a) * 15 * pulse, dy + sinf(a) * 15 * pulse, 0, 3.4f,
                                (k % 2) ? C2D_Color32(255, 150, 30, 255) : C2D_Color32(255, 230, 90, 255));
        }
    }
    for (int i = 0; i < nSpk; i++) {
        float sx = X(spikeC[i] * COLW, 0), g = ground_at(spikeC[i] * COLW + 8);
        if (sx < -30 || sx > SCREEN_W + 30 || g >= PIT) continue;
        float sy = Y(g);
        for (int k = 0; k < 2; k++) {
            float bx = sx + k * 8;
            C2D_DrawTriangle(bx, sy, C2D_Color32(150, 155, 170, 255), bx + 8, sy, C2D_Color32(110, 115, 130, 255),
                             bx + 4, sy - 13, C2D_Color32(235, 240, 250, 255), 0);
        }
    }
    // aneis
    for (int i = 0; i < nRings; i++) {
        if (rings[i].got) continue;
        float rx = X(rings[i].x, 0);
        if (rx < -12 || rx > SCREEN_W + 12) continue;
        float ry = Y(rings[i].y);
        float wob = fabsf(cosf(frames * 0.08f + i)) * 0.6f + 0.4f;
        C2D_DrawCircleSolid(rx, ry, 0, 6.0f * wob + 0.8f, C2D_Color32(255, 205, 0, 255));
        C2D_DrawCircleSolid(rx, ry, 0, 3.4f * wob, C2D_Color32(210, 150, 0, 255));
        C2D_DrawCircleSolid(rx - 1.5f * wob, ry - 2, 0, 1.2f, C2D_Color32(255, 255, 220, 255));
    }
    if (!actors) return;

    // inimigos
    for (int i = 0; i < nEnemies; i++) {
        Enemy *e = &enemies[i];
        if (!e->alive) continue;
        float ex = X(e->x, 0), ey = Y(e->y);
        if (ex < -30 || ex > SCREEN_W + 30) continue;
        if (e->type == 0) {
            C2D_DrawCircleSolid(ex + 8, ey + 8, 0, 8, C2D_Color32(225, 40, 40, 255));
            C2D_DrawCircleSolid(ex + 8 + e->dir * 3, ey + 4, 0, 3, C2D_Color32(255, 255, 255, 255));
            C2D_DrawCircleSolid(ex + 9 + e->dir * 4, ey + 4, 0, 1.4f, C2D_Color32(0, 0, 0, 255));
            C2D_DrawCircleSolid(ex + 3, ey + 6, 0, 1.8f, C2D_Color32(20, 20, 20, 255));
            C2D_DrawCircleSolid(ex + 8, ey + 14, 0, 4.5f, C2D_Color32(40, 40, 50, 255));
            C2D_DrawCircleSolid(ex + 8, ey + 14, 0, 1.8f, C2D_Color32(160, 160, 170, 255));
        } else {
            float flap = sinf(frames * 0.5f + e->ph) * 7.0f;
            u32 wing = C2D_Color32(210, 230, 255, 200);
            C2D_DrawTriangle(ex + 8, ey + 4, wing, ex - 4, ey - 4 + flap, wing, ex + 3, ey + 9, wing, 0);
            C2D_DrawTriangle(ex + 8, ey + 4, wing, ex + 20, ey - 4 + flap, wing, ex + 13, ey + 9, wing, 0);
            C2D_DrawCircleSolid(ex + 8, ey + 8, 0, 7.5f, C2D_Color32(250, 150, 30, 255));
            C2D_DrawRectSolid(ex + 2, ey + 8, 0, 12, 2.5f, C2D_Color32(30, 30, 30, 255));
            C2D_DrawCircleSolid(ex + 8 + e->dir * 3, ey + 5, 0, 2.2f, C2D_Color32(0, 0, 0, 255));
        }
    }
    // rastro / imagens residuais
    if (fabsf(vx) > 8.0f || boostFlash > 0) {
        for (int i = 1; i <= 5; i++) {
            int idx = (trailI - 1 - i * 1 + 12) % 6;
            float a = 150.0f - i * 26.0f;
            if (a < 10) a = 10;
            C2D_DrawCircleSolid(X(trailX[idx] + 10, 1.0f), Y(trailY[idx] + 10), 0, 8.5f - i * 0.5f, C2D_Color32(80, 160, 255, (u8)a));
        }
    }
    // Sonic
    if (!(inv > 0 && (frames / 4) % 2 == 0)) draw_sonic(px, py);

    // particulas
    for (int i = 0; i < MAX_PARTS; i++) {
        Part *p = &parts[i];
        if (!p->on) continue;
        float k = (float)p->life / (float)p->max;
        C2D_DrawCircleSolid(X(p->x, 1.5f), Y(p->y), 0, p->sz * (0.35f + 0.65f * k), C2D_Color32(p->r, p->g, p->b, (u8)(255.0f * k)));
    }
    // linhas de velocidade (na frente)
    if (fabsf(vx) > 7.0f) {
        for (int i = 0; i < 6; i++) {
            float bx = fmodf(i * 113.0f - frames * vx * 1.6f, 440.0f);
            if (bx < 0) bx += 440.0f;
            float ly = 20.0f + (float)((i * 37) % 200);
            float len = 22.0f + fabsf(vx) * 2.0f;
            C2D_DrawLine(bx - 20 + EO(5.0f), ly, C2D_Color32(255, 255, 255, 0),
                         bx - 20 + len * (vx > 0 ? 1 : -1) + EO(5.0f), ly, C2D_Color32(255, 255, 255, 140), 1.5f, 0);
        }
    }
}

static void draw_hud(void) {
    char buf[64];
    float o = EO(6.0f);
    C2D_DrawCircleSolid(14 + o, 14, 0, 6.5f, C2D_Color32(255, 205, 0, 255));
    C2D_DrawCircleSolid(14 + o, 14, 0, 3.6f, C2D_Color32(210, 150, 0, 255));
    snprintf(buf, sizeof(buf), "%d", ringCount);
    text_at(buf, 25 + o, 1, 0.65f, C2D_Color32(255, 255, 255, 255), false);
    int secs = (int)(frames / 60);
    snprintf(buf, sizeof(buf), "%02d:%02d", secs / 60, secs % 60);
    text_at(buf, 180 + o, 1, 0.65f, C2D_Color32(255, 255, 255, 255), false);
    snprintf(buf, sizeof(buf), "%d", totalScore + ringsGot * 50 + kills * 200);
    text_at(buf, 300 + o, 1, 0.65f, C2D_Color32(255, 240, 150, 255), false);
    C2D_DrawCircleSolid(14 + o, 226, 0, 6, C2D_Color32(30, 85, 225, 255));
    snprintf(buf, sizeof(buf), "x%d", lives < 0 ? 0 : lives);
    text_at(buf, 24 + o, 214, 0.55f, C2D_Color32(255, 255, 255, 255), false);
    // barra de boost
    float bx = 300 + o, by = 224;
    C2D_DrawRectSolid(bx - 2, by - 2, 0, 94, 12, C2D_Color32(10, 10, 20, 220));
    C2D_DrawRectSolid(bx, by, 0, 90, 8, C2D_Color32(40, 50, 80, 255));
    if (meter > 0) C2D_DrawRectangle(bx, by, 0, 90.0f * meter / 100.0f, 8, C2D_Color32(0, 190, 255, 255),
                                     C2D_Color32(170, 245, 255, 255), C2D_Color32(0, 150, 230, 255), C2D_Color32(120, 225, 255, 255));
    text_at("BOOST", bx, by - 17, 0.45f, C2D_Color32(150, 230, 255, 255), false);
    // titulo do ato
    if (state == ST_PLAY && frames < 150) {
        u8 a = (u8)(frames < 110 ? 255 : 255 - (frames - 110) * 6);
        snprintf(buf, sizeof(buf), "ATO %d", act);
        text_at(buf, 200, 70, 1.1f, C2D_Color32(255, 255, 255, a), true);
        text_at(act == 1 ? "Ilha dos Moinhos" : "Entardecer em Chamas", 200, 112, 0.7f, C2D_Color32(255, 240, 160, a), true);
    }
    if (state == ST_PLAY && frames >= 150 && zoneT > 0 && curZone >= 0) {
        static const char *zn[4] = {"Costa", "Vila", "Aqueduto", "Colina dos Moinhos"};
        int za = zoneT > 90 ? 255 : zoneT * 255 / 90;
        text_at(zn[curZone], 200, 34, 0.7f, C2D_Color32(255, 255, 255, (u8)za), true);
    }
}

static void draw_overlay(void) {
    char buf[96];
    if (state == ST_TITLE) {
        C2D_DrawRectSolid(0, 40, 0, 400, 100, C2D_Color32(0, 0, 0, 90));
        text_at("SONIC DEMAKE", 200, 46, 1.3f, C2D_Color32(80, 170, 255, 255), true);
        text_at("Projeto de fa - feito do zero para 3DS", 200, 98, 0.5f, C2D_Color32(255, 255, 255, 255), true);
        if ((frames / 30) % 2 == 0) text_at("Pressione A", 200, 170, 0.9f, C2D_Color32(255, 240, 150, 255), true);
    } else if (state == ST_PAUSE) {
        C2D_DrawRectSolid(0, 0, 0, 400, 240, C2D_Color32(0, 0, 0, 150));
        text_at("PAUSADO", 200, 60, 1.1f, C2D_Color32(255, 255, 255, 255), true);
        text_at("START: continuar", 200, 110, 0.6f, C2D_Color32(255, 255, 255, 255), true);
        text_at("X: sair do jogo", 200, 135, 0.6f, C2D_Color32(255, 255, 255, 255), true);
        text_at("SELECT: ligar/desligar som", 200, 160, 0.6f, C2D_Color32(255, 255, 255, 255), true);
    } else if (state == ST_CLEAR) {
        C2D_DrawRectSolid(50, 30, 0, 300, 180, C2D_Color32(0, 0, 0, 170));
        snprintf(buf, sizeof(buf), "ATO %d COMPLETO!", act);
        text_at(buf, 200, 36, 0.9f, C2D_Color32(255, 240, 150, 255), true);
        int secs = (int)(frames / 60);
        int tb = 5000 - secs * 40; if (tb < 0) tb = 0;
        snprintf(buf, sizeof(buf), "Aneis %d x50 = %d", ringsGot, ringsGot * 50);
        text_at(buf, 200, 72, 0.55f, C2D_Color32(255, 255, 255, 255), true);
        snprintf(buf, sizeof(buf), "Inimigos %d x200 = %d", kills, kills * 200);
        text_at(buf, 200, 92, 0.55f, C2D_Color32(255, 255, 255, 255), true);
        snprintf(buf, sizeof(buf), "Tempo %02d:%02d  bonus %d", secs / 60, secs % 60, tb);
        text_at(buf, 200, 112, 0.55f, C2D_Color32(255, 255, 255, 255), true);
        snprintf(buf, sizeof(buf), "Pontos %d   RANK %c", actScore, rankCh);
        text_at(buf, 200, 138, 0.75f, C2D_Color32(120, 220, 255, 255), true);
        text_at(act == 1 ? "A: proximo ato" : "A: ver resultado final", 200, 178, 0.6f, C2D_Color32(255, 240, 150, 255), true);
    } else if (state == ST_GAMEOVER) {
        C2D_DrawRectSolid(0, 0, 0, 400, 240, C2D_Color32(0, 0, 0, 180));
        text_at("FIM DE JOGO", 200, 70, 1.2f, C2D_Color32(255, 90, 90, 255), true);
        text_at("A: voltar ao titulo", 200, 150, 0.7f, C2D_Color32(255, 255, 255, 255), true);
    } else if (state == ST_END) {
        C2D_DrawRectSolid(0, 0, 0, 400, 240, C2D_Color32(0, 0, 0, 170));
        text_at("FIM DA DEMO!", 200, 40, 1.2f, C2D_Color32(255, 240, 150, 255), true);
        snprintf(buf, sizeof(buf), "Pontuacao total: %d", totalScore);
        text_at(buf, 200, 100, 0.8f, C2D_Color32(120, 220, 255, 255), true);
        text_at("Obrigado por jogar!", 200, 135, 0.6f, C2D_Color32(255, 255, 255, 255), true);
        text_at("A: voltar ao titulo", 200, 175, 0.6f, C2D_Color32(255, 255, 255, 255), true);
    }
}

static void draw_top(C3D_RenderTarget *t, float eye) {
    gEye = eye;
    C2D_TargetClear(t, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(t);
    C2D_TextBufClear(tbuf);
    draw_world(state != ST_TITLE);
    if (state != ST_TITLE) draw_hud();
    draw_overlay();
}

static void draw_bottom(C3D_RenderTarget *t) {
    char buf[64];
    C2D_TargetClear(t, C2D_Color32(14, 18, 40, 255));
    C2D_SceneBegin(t);
    C2D_TextBufClear(tbuf);
    u32 white = C2D_Color32(255, 255, 255, 255), cyan = C2D_Color32(150, 230, 255, 255);
    if (state == ST_TITLE) {
        text_at("SONIC DEMAKE v3", 160, 20, 0.8f, cyan, true);
        text_at("2 atos | rank | boost | homing | stomp", 160, 60, 0.5f, white, true);
        text_at("Efeito 3D: use o controle deslizante", 160, 85, 0.5f, white, true);
        text_at("Som precisa do dspfirm.cdc no cartao SD", 160, 110, 0.45f, C2D_Color32(200, 200, 200, 255), true);
        text_at("START: sair | SELECT: som", 160, 190, 0.5f, white, true);
        return;
    }
    // mini-mapa
    float mx = 10.0f, mw = 300.0f, my = 50.0f;
    C2D_DrawRectSolid(mx - 4, my - 6, 0, mw + 8, 62, C2D_Color32(25, 32, 70, 255));
    for (int c = 0; c < NCOL - 6; c += 6) {
        float g0 = gtop[c], g1 = gtop[c + 6];
        float x0 = mx + c * mw / NCOL, x1 = mx + (c + 6) * mw / NCOL;
        if (g0 >= PIT || g1 >= PIT) { C2D_DrawRectSolid(x0, my + 38, 0, 3, 8, C2D_Color32(230, 70, 30, 255)); continue; }
        C2D_DrawLine(x0, my + (g0 - 130) * 0.38f, white, x1, my + (g1 - 130) * 0.38f, white, 2.0f, 0);
    }
    for (int i = 1; i < nCp; i++) C2D_DrawRectSolid(mx + cpX[i] * mw / LEVEL_W, my - 2, 0, 2, 50, C2D_Color32(100, 220, 255, 255));
    C2D_DrawRectSolid(mx + GOAL_X * mw / LEVEL_W, my - 4, 0, 3, 52, C2D_Color32(255, 80, 80, 255));
    float dx = mx + px * mw / LEVEL_W;
    float dg = ground_at(px + 10);
    C2D_DrawCircleSolid(dx, my + ((dg >= PIT ? 190.0f : dg) - 130) * 0.38f - 5, 0, 4.5f, C2D_Color32(40, 110, 255, 255));
    snprintf(buf, sizeof(buf), "ATO %d  -  vidas %d", act, lives < 0 ? 0 : lives);
    text_at(buf, 160, 4, 0.6f, cyan, true);
    snprintf(buf, sizeof(buf), "Aneis %d   Inimigos %d", ringsGot, kills);
    text_at(buf, 160, 122, 0.55f, white, true);
    text_at("A: pular (A no ar: homing)", 160, 148, 0.45f, white, true);
    text_at("B/R: boost  |  Baixo no ar: stomp", 160, 164, 0.45f, white, true);
    text_at("Baixo no chao: deslizar", 160, 180, 0.45f, white, true);
    text_at("START: pausa  |  SELECT: som", 160, 196, 0.45f, white, true);
}

// ----------------------------------------------------------------------------
//  Principal
// ----------------------------------------------------------------------------
int main(int argc, char *argv[]) {
    (void)argc; (void)argv;
    gfxInitDefault();
    gfxSet3D(true);
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(12000);
    C2D_Prepare();
    C3D_RenderTarget *topL = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *topR = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    tbuf = C2D_TextBufNew(2048);
    audio_init();

    build_level(1);
    reset_objects();
    state = ST_TITLE;
    px = 50; py = 100;

    while (aptMainLoop() && !quitGame) {
        hidScanInput();
        u32 down = hidKeysDown(), held = hidKeysHeld();
        circlePosition cp;
        hidCircleRead(&cp);
        if (down & KEY_SELECT) set_mute(!muted);

        switch (state) {
        case ST_TITLE:
            frames++;
            titleScroll += 1.6f;
            if (titleScroll > LEVEL_W - SCREEN_W) titleScroll = 0;
            camx = titleScroll; camy = 0; shX = shY = 0;
            if (down & KEY_START) quitGame = true;
            if (down & KEY_A) { lives = 3; totalScore = 0; start_act(1); }
            break;
        case ST_PLAY:
            update_parts();
            if (down & KEY_START) { state = ST_PAUSE; break; }
            update_play(down, held, cp);
            if (state == ST_PLAY || state == ST_CLEAR) update_camera();
            break;
        case ST_PAUSE:
            if (down & KEY_START) state = ST_PLAY;
            if (down & KEY_X) quitGame = true;
            break;
        case ST_CLEAR:
            update_parts();
            if (down & KEY_A) {
                if (act == 1) start_act(2);
                else state = ST_END;
            }
            break;
        case ST_GAMEOVER:
        case ST_END:
            if (down & KEY_A) { titleScroll = 0; build_level(1); reset_objects(); state = ST_TITLE; }
            break;
        }

        gSlider = osGet3DSliderState();
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        draw_top(topL, 1.0f);
        if (gSlider > 0.0f) draw_top(topR, -1.0f);
        draw_bottom(bot);
        C3D_FrameEnd(0);
    }

    if (audioOK) {
        ndspChnWaveBufClear(0);
        ndspExit();
    }
    C2D_TextBufDelete(tbuf);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
