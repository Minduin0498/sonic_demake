// Sonic Demake - ATO 1 (fase de teste) | Citro2D | topo = jogo, baixo = ajuda
// Tudo criado do zero (sem assets da Sega).
#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#define SCREEN_W 400.0f
#define SCREEN_H 240.0f
#define SIZE 20.0f
#define COLW 8
#define NCOL 900
#define LEVEL_W ((float)(NCOL * COLW))
#define GOAL_X (880.0f * COLW)
#define PIT 9999.0f

// Fisica (pixels por frame a 60 fps), baseada no Sonic Physics Guide
#define ACC 0.046875f
#define DEC 0.5f
#define FRC 0.046875f
#define TOP_SPEED 6.0f
#define BOOST_SPEED 11.0f
#define GRAVITY 0.21875f
#define JUMP_FORCE 6.5f
#define JUMP_CUT 4.0f
#define SLOPE 0.35f
#define HOME_SPEED 9.0f

#define MAX_RINGS 200
#define MAX_ENEMIES 8
#define N_SPRINGS 3
#define N_PADS 3
#define N_CP 3

typedef struct { float x, y; bool got; } Ring;
typedef struct { float x, y, minx, maxx, dir; bool alive; } Enemy;

static float gtop[NCOL];
static Ring rings[MAX_RINGS];
static int nRings = 0;
static Enemy enemies[MAX_ENEMIES];

static const int springCol[N_SPRINGS] = {245, 520, 700};
static const int padCol[N_PADS] = {20, 285, 625};
static const float cpX[N_CP] = {50.0f, 3000.0f, 4700.0f};
static const int enemyCol[MAX_ENEMIES] = {60, 150, 330, 430, 540, 660, 740, 800};

// Estado do jogador
static float px, py, vx, vy;
static bool onGround, jumped, homed, finished;
static int homeT, inv, facing, ringCount, cpIndex;
static float meter;
static u32 frames;

static float ground_at(float worldX) {
    int c = (int)(worldX / COLW);
    if (c < 0) c = 0;
    if (c >= NCOL) c = NCOL - 1;
    return gtop[c];
}

static void build_level(void) {
    const float TAU = 6.2831853f;
    for (int c = 0; c < NCOL; c++) {
        float t = 190.0f;
        if (c >= 40 && c < 240) t = 190.0f - 28.0f * sinf((c - 40) * TAU / 100.0f);
        else if (c >= 380 && c < 580) t = 190.0f - 40.0f * sinf((c - 380) * TAU / 200.0f);
        else if (c >= 620 && c < 860) t = 190.0f - 20.0f * sinf((c - 620) * TAU / 80.0f);
        gtop[c] = t;
    }
    for (int c = 260; c < 280; c++) gtop[c] = PIT;
    for (int c = 600; c < 616; c++) gtop[c] = PIT;

    nRings = 0;
    for (int c = 15; c < 870 && nRings < MAX_RINGS; c += 10) {
        if (gtop[c] < PIT) {
            rings[nRings].x = c * COLW + 4;
            rings[nRings].y = gtop[c] - 26.0f;
            rings[nRings].got = false;
            nRings++;
        }
    }
    for (int c = 258; c <= 282 && nRings < MAX_RINGS; c += 3) {
        rings[nRings].x = c * COLW; rings[nRings].y = 135.0f; rings[nRings].got = false; nRings++;
    }
    for (int c = 598; c <= 618 && nRings < MAX_RINGS; c += 3) {
        rings[nRings].x = c * COLW; rings[nRings].y = 135.0f; rings[nRings].got = false; nRings++;
    }

    for (int i = 0; i < MAX_ENEMIES; i++) {
        float ex = enemyCol[i] * COLW;
        enemies[i].minx = ex - 48.0f;
        enemies[i].maxx = ex + 48.0f;
    }
}

static void respawn(void) {
    px = cpX[cpIndex];
    py = ground_at(px + SIZE / 2) - SIZE;
    vx = vy = 0;
    onGround = true; jumped = false; homed = false; homeT = 0;
    inv = 0; ringCount = 0; facing = 1;
}

static void reset_game(void) {
    for (int i = 0; i < nRings; i++) rings[i].got = false;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemies[i].alive = true;
        enemies[i].dir = 1.0f;
        enemies[i].x = (enemies[i].minx + enemies[i].maxx) / 2;
        enemies[i].y = ground_at(enemies[i].x + 8) - 16.0f;
    }
    cpIndex = 0; meter = 0; frames = 0; finished = false;
    respawn();
}

static void die(void) { respawn(); }

static void update(u32 down, u32 held, bool left, bool right) {
    frames++;
    if (inv > 0) inv--;
    if (right && !left) facing = 1;
    else if (left && !right) facing = -1;

    bool boosting = (held & KEY_B) && meter > 0.0f;
    if (boosting) {
        meter -= 0.7f; if (meter < 0) meter = 0;
        if (fabsf(vx) < BOOST_SPEED) vx += facing * 0.35f;
    }

    float acc = onGround ? ACC : ACC * 2.0f;
    float dec = onGround ? DEC : 0.1f;
    if (left && !right) {
        if (vx > 0) vx -= dec;
        else if (vx > -TOP_SPEED) vx -= acc;
    } else if (right && !left) {
        if (vx < 0) vx += dec;
        else if (vx < TOP_SPEED) vx += acc;
    } else if (onGround && !boosting) {
        if (vx > 0) { vx -= FRC; if (vx < 0) vx = 0; }
        else if (vx < 0) { vx += FRC; if (vx > 0) vx = 0; }
    }
    if (!boosting && onGround && fabsf(vx) > TOP_SPEED) vx *= 0.985f;

    float cx = px + SIZE / 2;
    if (onGround) {
        float a = ground_at(cx - 8), b = ground_at(cx + 8);
        if (a < PIT && b < PIT) vx += SLOPE * ((b - a) / 16.0f);
    }

    // Pulo / homing attack
    if (down & KEY_A) {
        if (onGround) {
            vy = -JUMP_FORCE; onGround = false; jumped = true; homed = false;
        } else if (!homed && homeT == 0) {
            int best = -1; float bestD = 110.0f;
            for (int i = 0; i < MAX_ENEMIES; i++) {
                if (!enemies[i].alive) continue;
                float dx = (enemies[i].x + 8) - cx, dy = (enemies[i].y + 8) - (py + SIZE / 2);
                float d = sqrtf(dx * dx + dy * dy);
                if (d < bestD) { bestD = d; best = i; }
            }
            if (best >= 0) {
                float dx = (enemies[best].x + 8) - cx, dy = (enemies[best].y + 8) - (py + SIZE / 2);
                vx = dx / bestD * HOME_SPEED; vy = dy / bestD * HOME_SPEED;
                homeT = 12; homed = true; jumped = true;
            }
        }
    }
    if (!onGround && jumped && homeT == 0 && !(held & KEY_A) && vy < -JUMP_CUT) vy = -JUMP_CUT;
    if (homeT > 0) homeT--;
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
            py = gt - SIZE; vy = 0; onGround = true; jumped = false; homed = false; homeT = 0;
        } else {
            px -= vx; vx = 0; // bateu na lateral de um morro
        }
    }
    if (py > SCREEN_H + 40.0f) { die(); return; }

    cx = px + SIZE / 2;
    float cy = py + SIZE / 2;

    // Boost pads (empurram para a direita)
    for (int i = 0; i < N_PADS; i++) {
        float bx = padCol[i] * COLW + 4;
        if (onGround && fabsf(cx - bx) < 14.0f) { vx = 10.0f; facing = 1; }
    }
    // Molas
    for (int i = 0; i < N_SPRINGS; i++) {
        float sx = springCol[i] * COLW + 4;
        float sy = ground_at(sx) - 6.0f;
        float f = py + SIZE;
        if (fabsf(cx - sx) < 14.0f && f >= sy - 4.0f && f <= sy + 14.0f && vy >= 0) {
            vy = -11.0f; onGround = false; jumped = true; homed = false;
        }
    }
    // Aneis
    for (int i = 0; i < nRings; i++) {
        if (rings[i].got) continue;
        if (fabsf(rings[i].x - cx) < 14.0f && fabsf(rings[i].y - cy) < 14.0f) {
            rings[i].got = true; ringCount++;
            meter += 6.0f; if (meter > 100.0f) meter = 100.0f;
        }
    }
    // Inimigos
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &enemies[i];
        if (!e->alive) continue;
        e->x += e->dir * 0.6f;
        if (e->x > e->maxx) e->dir = -1.0f;
        if (e->x < e->minx) e->dir = 1.0f;
        e->y = ground_at(e->x + 8) - 16.0f;
        if (fabsf(cx - (e->x + 8)) < 16.0f && fabsf(cy - (e->y + 8)) < 16.0f) {
            if ((!onGround && jumped) || homeT > 0) {
                e->alive = false; vy = -4.5f; homeT = 0; homed = false;
                onGround = false; jumped = true;
                meter += 10.0f; if (meter > 100.0f) meter = 100.0f;
            } else if (inv == 0) {
                if (ringCount > 0) {
                    ringCount = 0; inv = 120; vy = -3.0f; vx = -facing * 3.0f;
                    onGround = false; jumped = false;
                } else { die(); return; }
            }
        }
    }
    // Checkpoints e fim da fase
    for (int i = 1; i < N_CP; i++)
        if (px > cpX[i] && cpIndex < i) cpIndex = i;
    if (px > GOAL_X) finished = true;
}

int main(int argc, char *argv[]) {
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    C2D_TextBuf tbuf = C2D_TextBufNew(512);

    u32 clrSky = C2D_Color32(110, 190, 255, 255);
    u32 clrCloud = C2D_Color32(255, 255, 255, 255);
    u32 clrGrass = C2D_Color32(70, 190, 70, 255);
    u32 clrDirt = C2D_Color32(140, 90, 40, 255);
    u32 clrSonic = C2D_Color32(20, 70, 230, 255);
    u32 clrFace = C2D_Color32(250, 210, 160, 255);
    u32 clrEye = C2D_Color32(0, 0, 0, 255);
    u32 clrRing = C2D_Color32(255, 215, 0, 255);
    u32 clrEnemy = C2D_Color32(220, 40, 40, 255);
    u32 clrSpring = C2D_Color32(240, 240, 60, 255);
    u32 clrPad = C2D_Color32(255, 140, 0, 255);
    u32 clrWhite = C2D_Color32(255, 255, 255, 255);
    u32 clrBlack = C2D_Color32(0, 0, 0, 255);
    u32 clrMeter = C2D_Color32(0, 200, 255, 255);

    build_level();
    reset_game();

    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown(), held = hidKeysHeld();
        if (down & KEY_START) break;
        circlePosition cp;
        hidCircleRead(&cp);
        bool right = (held & KEY_DRIGHT) || cp.dx > 25;
        bool left = (held & KEY_DLEFT) || cp.dx < -25;

        if (finished) { if (down & KEY_A) reset_game(); }
        else update(down, held, left, right);

        float camx = px - 160.0f;
        if (camx < 0) camx = 0;
        if (camx > LEVEL_W - SCREEN_W) camx = LEVEL_W - SCREEN_W;

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

        // ----- Tela de cima -----
        C2D_TargetClear(top, clrSky);
        C2D_SceneBegin(top);
        for (int i = 0; i < 6; i++) {
            float cxp = fmodf(i * 190.0f - camx * 0.3f, 760.0f);
            if (cxp < 0) cxp += 760.0f;
            C2D_DrawRectSolid(cxp - 120.0f, 25.0f + (i % 3) * 25.0f, 0, 80, 16, clrCloud);
        }
        int first = (int)(camx / COLW);
        for (int c = first; c <= first + 52 && c < NCOL; c++) {
            if (gtop[c] >= PIT) continue;
            float sx = c * COLW - camx, g = gtop[c];
            C2D_DrawRectSolid(sx, g, 0, COLW + 1, 4, clrGrass);
            if (g + 4 < SCREEN_H) C2D_DrawRectSolid(sx, g + 4, 0, COLW + 1, SCREEN_H - g - 4, clrDirt);
        }
        // Meta
        float gx = GOAL_X - camx;
        C2D_DrawRectSolid(gx, ground_at(GOAL_X) - 60, 0, 6, 60, clrWhite);
        C2D_DrawRectSolid(gx + 6, ground_at(GOAL_X) - 60, 0, 22, 14, clrEnemy);
        for (int i = 0; i < N_PADS; i++) {
            float bx = padCol[i] * COLW - camx;
            C2D_DrawRectSolid(bx - 6, ground_at(bx + camx) - 3, 0, 20, 3, clrPad);
        }
        for (int i = 0; i < N_SPRINGS; i++) {
            float sx = springCol[i] * COLW + 4;
            C2D_DrawRectSolid(sx - 8 - camx, ground_at(sx) - 8, 0, 16, 8, clrSpring);
        }
        for (int i = 0; i < nRings; i++) {
            if (rings[i].got) continue;
            C2D_DrawCircleSolid(rings[i].x - camx, rings[i].y, 0, 5, clrRing);
        }
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (!enemies[i].alive) continue;
            C2D_DrawRectSolid(enemies[i].x - camx, enemies[i].y, 0, 16, 16, clrEnemy);
        }
        // Sonic (pisca quando machucado)
        if (!(inv > 0 && (frames / 4) % 2 == 0)) {
            float sx = px - camx;
            if (!onGround && jumped) {
                C2D_DrawCircleSolid(sx + SIZE / 2, py + SIZE / 2, 0, SIZE / 2, clrSonic);
            } else {
                C2D_DrawRectSolid(sx, py, 0, SIZE, SIZE, clrSonic);
                float fx = (facing > 0) ? sx + 10 : sx + 2;
                C2D_DrawRectSolid(fx, py + 6, 0, 8, 10, clrFace);
                C2D_DrawRectSolid(fx + (facing > 0 ? 4 : 1), py + 8, 0, 3, 3, clrEye);
            }
        }
        // HUD
        C2D_DrawRectSolid(6, 26, 0, 104, 8, clrBlack);
        C2D_DrawRectSolid(8, 28, 0, meter, 4, clrMeter);
        C2D_TextBufClear(tbuf);
        C2D_Text t1, t2;
        char hud[64];
        int secs = (int)(frames / 60);
        snprintf(hud, sizeof(hud), "ANEIS %d   TEMPO %02d:%02d", ringCount, secs / 60, secs % 60);
        C2D_TextParse(&t1, tbuf, hud);
        C2D_TextOptimize(&t1);
        C2D_DrawText(&t1, C2D_WithColor, 6, 4, 0, 0.6f, 0.6f, clrBlack);
        if (finished) {
            C2D_TextParse(&t2, tbuf, "ATO 1 COMPLETO!\nA = jogar de novo | START = sair");
            C2D_TextOptimize(&t2);
            C2D_DrawText(&t2, C2D_WithColor, 70, 90, 0, 0.8f, 0.8f, clrBlack);
        }

        // ----- Tela de baixo -----
        C2D_TargetClear(bot, clrBlack);
        C2D_SceneBegin(bot);
        C2D_Text t3;
        C2D_TextParse(&t3, tbuf,
            "SONIC DEMAKE - ATO 1 (teste)\n\n"
            "D-Pad / Circle Pad: mover\n"
            "A: pular  (A no ar: homing)\n"
            "B: boost (gasta a barra azul)\n"
            "Aneis e inimigos enchem a barra\n"
            "START: sair");
        C2D_TextOptimize(&t3);
        C2D_DrawText(&t3, C2D_WithColor, 10, 20, 0, 0.55f, 0.55f, clrWhite);

        C3D_FrameEnd(0);
    }

    C2D_TextBufDelete(tbuf);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
