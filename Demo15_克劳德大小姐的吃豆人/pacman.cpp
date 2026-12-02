// ============================================================================
//  PAC-MAN  -  Dev-C++ (TDM-GCC 4.9.2) + EasyX   是Claude Sonnet 5.5 制作的 
//
//  Build (command line):
//    g++ -std=c++11 -O2 pacman.cpp -o pacman.exe -leasyx -lgdi32 -lwinmm -lole32 -limm32 -mwindows
//  Or just run build.bat.   In Dev-C++: add "-leasyx -lgdi32 -lwinmm" to the linker.
//
//  Controls:  Arrow keys / WASD = move,  P = pause,  ESC = menu / quit,
//             ENTER / SPACE = start
//
//  Features: classic 28x31 maze, 4 ghosts with the original personalities
//  (Blinky / Pinky / Inky / Clyde), scatter + chase waves, power pellets with
//  ghost-eating chain (200/400/800/1600), warp tunnel, fruit bonus, Cruise Elroy,
//  ghost-house release logic, level progression, extra life at 10000,
//  persistent high score, pixel-exact grid movement at a fixed 60 Hz timestep.
// ============================================================================
#include <graphics.h>
#include <windows.h>
#include <tchar.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

// ----------------------------------------------------------------------------
//  Constants
// ----------------------------------------------------------------------------
const int    T       = 20;                 // tile size in pixels
const int    COLS    = 28;
const int    ROWS    = 31;
const int    HUD_TOP = 46;
const int    HUD_BOT = 40;
const int    SCR_W   = COLS * T;           // 560
const int    SCR_H   = HUD_TOP + ROWS * T + HUD_BOT;
const double PI      = 3.14159265358979;

const int DX[4] = { 1, 0, -1, 0 };         // 0 = right, 1 = down, 2 = left, 3 = up
const int DY[4] = { 0, 1,  0, -1 };

const int HOME_X  = 13 * T + T / 2;        // 270 : column the ghosts use to leave the house
const int DOOR_Y  = 11 * T + T / 2;        // 230 : row just above the door
const int HOUSE_Y = 14 * T + T / 2;        // 290 : row in the middle of the house
const int PAC_X0  = 13 * T + T / 2;
const int PAC_Y0  = 23 * T + T / 2;
const int FRUIT_X = 14 * T;
const int FRUIT_Y = 17 * T + T / 2;

static const char* MAP_T[ROWS] = {
"############################",
"#............##............#",
"#.####.#####.##.#####.####.#",
"#o####.#####.##.#####.####o#",
"#.####.#####.##.#####.####.#",
"#..........................#",
"#.####.##.########.##.####.#",
"#.####.##.########.##.####.#",
"#......##....##....##......#",
"######.##### ## #####.######",
"######.##### ## #####.######",
"######.##          ##.######",
"######.## ###--### ##.######",
"######.## #      # ##.######",
"      .   #      #   .      ",
"######.## #      # ##.######",
"######.## ######## ##.######",
"######.##          ##.######",
"######.## ######## ##.######",
"######.## ######## ##.######",
"#............##............#",
"#.####.#####.##.#####.####.#",
"#.####.#####.##.#####.####.#",
"#o..##.......  .......##..o#",
"###.##.##.########.##.##.###",
"###.##.##.########.##.##.###",
"#......##....##....##......#",
"#.##########.##.##########.#",
"#.##########.##.##########.#",
"#..........................#",
"############################"
};

enum { G_HOUSE, G_LEAVE, G_NORMAL, G_EATEN, G_ENTER };
enum { S_MENU, S_READY, S_PLAY, S_DYING, S_CLEAR, S_OVER };

struct Ghost {
    int   x, y, dir, state;
    bool  fright;
    float acc;
};

static const COLORREF GHOST_COL[4] = {
    RGB(255, 0, 0), RGB(255, 184, 255), RGB(0, 255, 255), RGB(255, 184, 82)
};
static const int FRUIT_SCORE[6] = { 100, 300, 500, 700, 1000, 5000 };
static const int FRIGHT_SEC[18] = { 6, 5, 4, 3, 2, 5, 2, 2, 1, 5, 2, 1, 1, 3, 1, 1, 0, 1 };
static const int MODE_SCHEDULE[8] = { 420, 1200, 420, 1200, 300, 1200, 300, -1 };

// ----------------------------------------------------------------------------
//  Game state
// ----------------------------------------------------------------------------
static char  grid[ROWS][COLS + 1];
static Ghost gh[4];

static int   px, py, pdir, want;
static float pacAcc, pacAnim;
static bool  pacMoving;

static int   state, stateTimer, readyLen, tick;
static int   score, hiScore, lives, level;
static int   dotsLeft, dotsLife, dotsLevel, noEat;
static int   modeIdx, modeTimer;
static bool  chase;
static int   frightTimer, chain, freezeT, popGhost = -1;
static int   popT, popVal, popX, popY;
static COLORREF popCol;
static int   fruitTimer;
static bool  paused, extraLife, quitFlag, focused;

static IMAGE mazeBlue, mazeWhite;
static HWND  hWnd;

// ----------------------------------------------------------------------------
//  Small helpers
// ----------------------------------------------------------------------------
static inline int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
static inline int tileX(int x) { int c = fdiv(x, T); return ((c % COLS) + COLS) % COLS; }
static inline int tileY(int y) { return fdiv(y, T); }
static inline bool atCenter(int x, int y) {
    return (((x % T) + T) % T == T / 2) && (((y % T) + T) % T == T / 2);
}
static bool isWall(int c, int r) {
    if (r < 0 || r >= ROWS) return true;
    c = ((c % COLS) + COLS) % COLS;
    char ch = grid[r][c];
    return ch == '#' || ch == '-';
}
static void wrapX(int& x) {
    if (x <= -T / 2) x += COLS * T + T;
    else if (x >= COLS * T + T / 2) x -= COLS * T + T;
}
static int steps(float& acc, float pxPerSec) {
    acc += pxPerSec / 60.0f;
    int n = (int)acc;
    acc -= n;
    return n;
}
static int levelIdx(int cap) { int i = level - 1; return i > cap ? cap : i; }

static void loadHi() {
    FILE* f = fopen("pacman_hi.dat", "r");
    if (f) { if (fscanf(f, "%d", &hiScore) != 1) hiScore = 0; fclose(f); }
}
static void saveHi() {
    FILE* f = fopen("pacman_hi.dat", "w");
    if (f) { fprintf(f, "%d\n", hiScore); fclose(f); }
}
static void addScore(int n) {
    score += n;
    if (!extraLife && score >= 10000) { extraLife = true; lives++; }
    if (score > hiScore) hiScore = score;
}

// ----------------------------------------------------------------------------
//  Level / round setup
// ----------------------------------------------------------------------------
static void initLevel() {
    dotsLeft = 0;
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            grid[r][c] = MAP_T[r][c];
            if (grid[r][c] == '.' || grid[r][c] == 'o') dotsLeft++;
        }
        grid[r][COLS] = 0;
    }
    dotsLevel = 0;
    fruitTimer = 0;
}

static void initPositions() {
    px = PAC_X0; py = PAC_Y0; pdir = 2; want = 2;
    pacAcc = 0; pacAnim = 0; pacMoving = false;

    gh[0].x = HOME_X;  gh[0].y = DOOR_Y;  gh[0].dir = 2; gh[0].state = G_NORMAL;
    gh[1].x = 280;     gh[1].y = HOUSE_Y; gh[1].dir = 3; gh[1].state = G_HOUSE;
    gh[2].x = 240;     gh[2].y = HOUSE_Y; gh[2].dir = 3; gh[2].state = G_HOUSE;
    gh[3].x = 320;     gh[3].y = HOUSE_Y; gh[3].dir = 3; gh[3].state = G_HOUSE;
    for (int i = 0; i < 4; i++) { gh[i].fright = false; gh[i].acc = 0; }

    modeIdx = 0; modeTimer = MODE_SCHEDULE[0]; chase = false;
    frightTimer = 0; chain = 0; freezeT = 0; popGhost = -1; popT = 0;
    dotsLife = 0; noEat = 0;
    paused = false;
    state = S_READY; stateTimer = 0;
}

static void startGame() {
    score = 0; lives = 3; level = 1; extraLife = false;
    initLevel();
    initPositions();
    readyLen = 170;
}

static void toMenu() {
    saveHi();
    state = S_MENU; stateTimer = 0;
}

// ----------------------------------------------------------------------------
//  Pac-Man movement
// ----------------------------------------------------------------------------
static void startFright() {
    chain = 0;
    int sec = FRIGHT_SEC[levelIdx(17)];
    for (int i = 0; i < 4; i++) {
        Ghost& g = gh[i];
        if (g.state == G_EATEN || g.state == G_ENTER) continue;
        if (g.state == G_NORMAL) g.dir = (g.dir + 2) % 4;   // ghosts reverse
        if (sec > 0) g.fright = true;
    }
    if (sec > 0) frightTimer = sec * 60;
}

static void eatAt(int tx, int ty) {
    char ch = grid[ty][tx];
    if (ch == '.' || ch == 'o') {
        grid[ty][tx] = ' ';
        dotsLeft--; dotsLife++; dotsLevel++; noEat = 0;
        if (ch == '.') addScore(10);
        else { addScore(50); startFright(); }
        if ((dotsLevel == 70 || dotsLevel == 170) && fruitTimer <= 0) fruitTimer = 600;
    }
}

static bool blockedDir(int tx, int ty, int d) {
    return isWall(tx + DX[d], ty + DY[d]);
}

static void pacStep() {
    if (atCenter(px, py)) {
        int tx = tileX(px), ty = tileY(py);
        eatAt(tx, ty);
        if (want >= 0 && !blockedDir(tx, ty, want)) pdir = want;
        if (blockedDir(tx, ty, pdir)) return;               // stopped against a wall
    } else if (want == (pdir + 2) % 4) {
        pdir = want;                                         // instant U-turn
    }
    px += DX[pdir]; py += DY[pdir];
    wrapX(px);
    pacMoving = true;
}

// ----------------------------------------------------------------------------
//  Ghost AI
// ----------------------------------------------------------------------------
static void scatterTarget(int id, int& tx, int& ty) {
    switch (id) {
        case 0: tx = 25; ty = -2; break;
        case 1: tx = 2;  ty = -2; break;
        case 2: tx = 27; ty = 32; break;
        default: tx = 0; ty = 32; break;
    }
}

static void targetOf(int id, int& tx, int& ty) {
    Ghost& g = gh[id];
    if (g.state == G_EATEN) { tx = 13; ty = DOOR_Y / T; return; }
    bool elroy = (id == 0 && dotsLeft <= 20);
    if (!chase && !elroy) { scatterTarget(id, tx, ty); return; }

    int ptx = tileX(px), pty = tileY(py);
    switch (id) {
        case 0: tx = ptx; ty = pty; break;
        case 1:
            tx = ptx + 4 * DX[pdir]; ty = pty + 4 * DY[pdir];
            if (pdir == 3) tx -= 4;                          // original overflow bug
            break;
        case 2: {
            int ax = ptx + 2 * DX[pdir], ay = pty + 2 * DY[pdir];
            if (pdir == 3) ax -= 2;
            int bx = tileX(gh[0].x), by = tileY(gh[0].y);
            tx = 2 * ax - bx; ty = 2 * ay - by;
            break;
        }
        default: {
            int gx = tileX(g.x), gy = tileY(g.y);
            int d2 = (gx - ptx) * (gx - ptx) + (gy - pty) * (gy - pty);
            if (d2 > 64) { tx = ptx; ty = pty; } else scatterTarget(3, tx, ty);
        }
    }
}

static void chooseDir(int id) {
    Ghost& g = gh[id];
    static const int ORDER[4] = { 3, 2, 1, 0 };             // tie-break: up, left, down, right
    int tx = tileX(g.x), ty = tileY(g.y);
    int cand[4], n = 0;
    for (int k = 0; k < 4; k++) {
        int d = ORDER[k];
        if (d == (g.dir + 2) % 4) continue;
        if (isWall(tx + DX[d], ty + DY[d])) continue;
        cand[n++] = d;
    }
    if (n == 0) { g.dir = (g.dir + 2) % 4; return; }
    if (g.fright && g.state == G_NORMAL) { g.dir = cand[rand() % n]; return; }

    int gx, gy;
    targetOf(id, gx, gy);
    long best = 1L << 30; int bd = cand[0];
    for (int k = 0; k < n; k++) {
        int d = cand[k];
        long dx = tx + DX[d] - gx, dy = ty + DY[d] - gy;
        long dist = dx * dx + dy * dy;
        if (dist < best) { best = dist; bd = d; }
    }
    g.dir = bd;
}

static void ghostStep(int id) {
    Ghost& g = gh[id];
    switch (g.state) {
        case G_LEAVE:
            if (g.x < HOME_X) { g.x++; g.dir = 0; }
            else if (g.x > HOME_X) { g.x--; g.dir = 2; }
            else {
                g.dir = 3; g.y--;
                if (g.y <= DOOR_Y) { g.y = DOOR_Y; g.state = G_NORMAL; g.dir = 2; }
            }
            return;
        case G_ENTER:
            g.dir = 1;
            if (g.y < HOUSE_Y) g.y++;
            else { g.fright = false; g.state = G_LEAVE; }
            return;
        case G_NORMAL:
        case G_EATEN:
            if (atCenter(g.x, g.y)) {
                if (g.state == G_EATEN && tileX(g.x) == 13 && tileY(g.y) == DOOR_Y / T) {
                    g.x = HOME_X; g.y = DOOR_Y; g.state = G_ENTER; g.dir = 1;
                    return;
                }
                chooseDir(id);
            }
            g.x += DX[g.dir]; g.y += DY[g.dir];
            wrapX(g.x);
            return;
        default: return;
    }
}

static float ghostSpeed(int id) {
    Ghost& g = gh[id];
    switch (g.state) {
        case G_HOUSE: return 0;
        case G_LEAVE: case G_ENTER: return 85;
        case G_EATEN: return 320;
        default: break;
    }
    int tx = tileX(g.x), ty = tileY(g.y);
    if (ty == 14 && (tx < 6 || tx > 21)) return 70;          // tunnel slow-down
    if (g.fright) return 80;
    float sp = 132.0f + 4.0f * levelIdx(10);
    if (id == 0) {                                           // Cruise Elroy
        if (dotsLeft <= 10) sp += 14; else if (dotsLeft <= 20) sp += 7;
    }
    return sp;
}

static int releaseLimit(int id) {
    if (level == 1) return id == 1 ? 0 : (id == 2 ? 30 : 60);
    if (level == 2) return id == 3 ? 50 : 0;
    return 0;
}

static void releaseGhosts() {
    for (int id = 1; id < 4; id++) {
        if (gh[id].state != G_HOUSE) continue;
        if (dotsLife >= releaseLimit(id)) { gh[id].state = G_LEAVE; continue; }
        if (noEat >= 240) { gh[id].state = G_LEAVE; noEat = 0; }
        break;
    }
}

static void animateHouse() {
    for (int i = 1; i < 4; i++)
        if (gh[i].state == G_HOUSE)
            gh[i].y = HOUSE_Y + (int)(sin((tick + i * 22) * 0.13) * 5.0);
}

static void advanceMode() {
    if (modeIdx < 7) modeIdx++;
    modeTimer = MODE_SCHEDULE[modeIdx];
    chase = (modeIdx % 2 == 1);
    for (int i = 0; i < 4; i++)
        if (gh[i].state == G_NORMAL) gh[i].dir = (gh[i].dir + 2) % 4;
}

// ----------------------------------------------------------------------------
//  Per-frame game update
// ----------------------------------------------------------------------------
static void killPac() {
    state = S_DYING; stateTimer = 0;
}

static void updatePlay() {
    if (freezeT > 0) {
        if (--freezeT == 0) popGhost = -1;
        return;
    }
    animateHouse();

    // timers
    if (frightTimer > 0) {
        if (--frightTimer == 0)
            for (int i = 0; i < 4; i++) gh[i].fright = false;
    } else if (modeTimer > 0) {
        if (--modeTimer == 0) advanceMode();
    }
    noEat++;
    releaseGhosts();

    // Pac-Man
    float ps = (frightTimer > 0 ? 168.0f : 150.0f) + 3.0f * levelIdx(5);
    int n = steps(pacAcc, ps);
    pacMoving = false;
    for (int i = 0; i < n; i++) pacStep();
    if (pacMoving) pacAnim += n;

    // ghosts
    for (int id = 0; id < 4; id++) {
        int m = steps(gh[id].acc, ghostSpeed(id));
        for (int i = 0; i < m; i++) ghostStep(id);
    }

    // fruit
    if (fruitTimer > 0) {
        fruitTimer--;
        int dx = px - FRUIT_X, dy = py - FRUIT_Y;
        if (dx * dx + dy * dy < 14 * 14) {
            int v = FRUIT_SCORE[levelIdx(5)];
            addScore(v);
            fruitTimer = 0;
            popT = 70; popVal = v; popX = FRUIT_X; popY = FRUIT_Y; popCol = RGB(255, 184, 255);
        }
    }

    // pac / ghost collision
    for (int id = 0; id < 4; id++) {
        Ghost& g = gh[id];
        if (g.state != G_NORMAL && g.state != G_LEAVE) continue;
        int dx = g.x - px, dy = g.y - py;
        if (dx * dx + dy * dy >= 13 * 13) continue;
        if (g.fright) {
            int v = 200 << chain; if (chain < 3) chain++;
            addScore(v);
            g.fright = false; g.state = G_EATEN;
            popT = 45; popVal = v; popX = g.x; popY = g.y; popCol = RGB(0, 255, 255);
            popGhost = id; freezeT = 45;
            return;
        }
        killPac();
        return;
    }

    if (dotsLeft <= 0) { state = S_CLEAR; stateTimer = 0; }
}

static void afterDeath() {
    lives--;
    if (lives <= 0) {
        saveHi();
        state = S_OVER; stateTimer = 0;
    } else {
        initPositions();
        readyLen = 120;
    }
}

static void nextLevel() {
    level++;
    initLevel();
    initPositions();
    readyLen = 120;
}

// ----------------------------------------------------------------------------
//  Input
// ----------------------------------------------------------------------------
static bool prevKey[256];
static bool pressed(int vk) {
    bool d = focused && (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool r = d && !prevKey[vk];
    prevKey[vk] = d;
    return r;
}

static void update() {
    tick++; stateTimer++;
    focused = (GetForegroundWindow() == hWnd);

    bool kU = pressed(VK_UP), kD = pressed(VK_DOWN), kL = pressed(VK_LEFT), kR = pressed(VK_RIGHT);
    kU |= pressed('W'); kD |= pressed('S'); kL |= pressed('A'); kR |= pressed('D');
    bool kEnter = pressed(VK_RETURN), kSpace = pressed(VK_SPACE);
    bool kP = pressed('P'), kEsc = pressed(VK_ESCAPE);

    if (kR) want = 0; else if (kD) want = 1; else if (kL) want = 2; else if (kU) want = 3;

    switch (state) {
        case S_MENU:
            if (kEnter || kSpace) startGame();
            if (kEsc) quitFlag = true;
            break;
        case S_READY:
            animateHouse();
            if (kEsc) { toMenu(); break; }
            if (stateTimer >= readyLen) { state = S_PLAY; stateTimer = 0; }
            break;
        case S_PLAY:
            if (kEsc) { toMenu(); break; }
            if (kP) paused = !paused;
            if (!paused) updatePlay();
            break;
        case S_DYING:
            if (stateTimer >= 150) afterDeath();
            break;
        case S_CLEAR:
            if (stateTimer >= 170) nextLevel();
            break;
        case S_OVER:
            if ((kEnter || kSpace) && stateTimer > 60) toMenu();
            break;
    }
    if (popT > 0 && !(state == S_PLAY && paused)) popT--;
}

// ----------------------------------------------------------------------------
//  Rendering helpers
// ----------------------------------------------------------------------------
static void drawText(const TCHAR* s, int x, int y, int h, COLORREF col, int align = 0) {
    settextstyle(h, 0, _T("Consolas"), 0, 0, 700, false, false, false);
    settextcolor(col);
    int w = textwidth(s);
    if (align == 1) x -= w / 2; else if (align == 2) x -= w;
    outtextxy(x, y, s);
}

static bool openTile(int c, int r) {                 // in-bounds and not a wall block
    if (c < 0 || c >= COLS || r < 0 || r >= ROWS) return false;
    return MAP_T[r][c] != '#';
}
static bool solidTile(int c, int r) {                // out of bounds counts as solid
    if (c < 0 || c >= COLS || r < 0 || r >= ROWS) return true;
    return MAP_T[r][c] == '#';
}

static void buildMaze(IMAGE& img, COLORREF edge) {
    img.Resize(SCR_W, ROWS * T);
    SetWorkingImage(&img);
    setbkcolor(BLACK);
    cleardevice();
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            int x0 = c * T, y0 = r * T;
            char ch = MAP_T[r][c];
            if (ch == '-') {
                setfillcolor(RGB(255, 184, 222));
                solidrectangle(x0, y0 + T / 2 - 2, x0 + T - 1, y0 + T / 2 + 1);
                continue;
            }
            if (ch != '#') continue;
            setfillcolor(RGB(5, 5, 34));
            solidrectangle(x0, y0, x0 + T - 1, y0 + T - 1);
            setfillcolor(edge);
            if (openTile(c, r - 1)) solidrectangle(x0, y0, x0 + T - 1, y0 + 1);
            if (openTile(c, r + 1)) solidrectangle(x0, y0 + T - 2, x0 + T - 1, y0 + T - 1);
            if (openTile(c - 1, r)) solidrectangle(x0, y0, x0 + 1, y0 + T - 1);
            if (openTile(c + 1, r)) solidrectangle(x0 + T - 2, y0, x0 + T - 1, y0 + T - 1);
            // concave corners
            for (int sx = -1; sx <= 1; sx += 2) {
                for (int sy = -1; sy <= 1; sy += 2) {
                    if (solidTile(c + sx, r) && solidTile(c, r + sy) && openTile(c + sx, r + sy)) {
                        int cx = sx < 0 ? x0 : x0 + T - 2;
                        int cy = sy < 0 ? y0 : y0 + T - 2;
                        solidrectangle(cx, cy, cx + 1, cy + 1);
                    }
                }
            }
        }
    }
    SetWorkingImage(NULL);
}

static void drawPac(int cx, int cy, int dir, double mouth) {
    static const double ANG[4] = { 0.0, 3.0 * PI / 2.0, PI, PI / 2.0 };
    double a = ANG[dir];
    setfillcolor(RGB(255, 233, 0));
    if (mouth < 0.04) mouth = 0.04;
    if (mouth >= PI) return;
    solidpie(cx - 11, cy - 11, cx + 11, cy + 11, a + mouth, a + 2.0 * PI - mouth);
}

static void drawGhost(int cx, int cy, int id, int dir, bool fright, bool flash, bool eyesOnly) {
    const int R = 11;
    int frame = (tick / 8) & 1;
    if (!eyesOnly) {
        COLORREF body = GHOST_COL[id];
        if (fright) body = flash ? RGB(255, 255, 255) : RGB(33, 33, 255);
        POINT p[24];
        int n = 0;
        for (int k = 0; k <= 12; k++) {                      // head: half circle, left -> right
            double th = PI - PI * k / 12.0;
            p[n].x = cx + (int)floor(R * cos(th) + 0.5);
            p[n].y = cy - (int)floor(R * sin(th) + 0.5);
            n++;
        }
        for (int k = 0; k <= 6; k++) {                       // skirt: right -> left
            p[n].x = cx + R - (int)floor(2.0 * R * k / 6.0 + 0.5);
            p[n].y = ((k + frame) % 2 == 0) ? cy + R : cy + R - 4;
            n++;
        }
        setfillcolor(body);
        solidpolygon(p, n);
    }
    if (fright && !eyesOnly) {
        COLORREF f = flash ? RGB(255, 0, 0) : RGB(255, 184, 151);
        setfillcolor(f);
        solidrectangle(cx - 5, cy - 4, cx - 3, cy - 2);
        solidrectangle(cx + 3, cy - 4, cx + 5, cy - 2);
        setlinecolor(f);
        setlinestyle(PS_SOLID, 2);
        int zx = cx - 7;
        for (int k = 0; k < 6; k++) {
            line(zx + k * 3, cy + 4 + (k % 2 ? -2 : 1), zx + k * 3 + 3, cy + 4 + (k % 2 ? 1 : -2));
        }
        setlinestyle(PS_SOLID, 1);
    } else {
        int ox = DX[dir] * 2, oy = DY[dir] * 2;
        setfillcolor(WHITE);
        solidellipse(cx - 7, cy - 7, cx - 1, cy + 1);
        solidellipse(cx + 1, cy - 7, cx + 7, cy + 1);
        setfillcolor(RGB(30, 30, 255));
        solidcircle(cx - 4 + ox, cy - 3 + oy, 2);
        solidcircle(cx + 4 + ox, cy - 3 + oy, 2);
    }
}

static void drawFruit(int cx, int cy, int idx) {
    setlinestyle(PS_SOLID, 2);
    switch (idx) {
        case 0:                                               // cherry
            setlinecolor(RGB(80, 200, 60));
            line(cx - 4, cy + 3, cx + 2, cy - 8);
            line(cx + 4, cy + 4, cx + 2, cy - 8);
            setfillcolor(RGB(235, 30, 40));
            solidcircle(cx - 4, cy + 4, 4);
            solidcircle(cx + 4, cy + 5, 4);
            break;
        case 1:                                               // strawberry
            setfillcolor(RGB(235, 30, 60));
            solidcircle(cx, cy + 1, 7);
            setfillcolor(RGB(80, 200, 60));
            solidrectangle(cx - 4, cy - 8, cx + 4, cy - 5);
            setfillcolor(RGB(255, 240, 160));
            solidrectangle(cx - 3, cy, cx - 2, cy + 1);
            solidrectangle(cx + 2, cy + 2, cx + 3, cy + 3);
            solidrectangle(cx - 1, cy + 4, cx, cy + 5);
            break;
        case 2:                                               // orange
            setfillcolor(RGB(255, 150, 20));
            solidcircle(cx, cy + 1, 7);
            setfillcolor(RGB(80, 200, 60));
            solidrectangle(cx - 1, cy - 8, cx + 3, cy - 5);
            break;
        case 3:                                               // apple
            setfillcolor(RGB(230, 20, 30));
            solidcircle(cx, cy + 1, 7);
            setfillcolor(RGB(120, 70, 20));
            solidrectangle(cx - 1, cy - 9, cx, cy - 5);
            setfillcolor(RGB(80, 200, 60));
            solidrectangle(cx + 1, cy - 8, cx + 4, cy - 6);
            break;
        case 4:                                               // melon
            setfillcolor(RGB(80, 200, 90));
            solidcircle(cx, cy + 1, 7);
            setfillcolor(RGB(180, 255, 180));
            solidrectangle(cx - 4, cy - 2, cx - 3, cy + 5);
            solidrectangle(cx, cy - 4, cx + 1, cy + 7);
            solidrectangle(cx + 4, cy - 2, cx + 5, cy + 5);
            break;
        default:                                              // key
            setfillcolor(RGB(255, 233, 0));
            solidcircle(cx, cy - 4, 4);
            solidrectangle(cx - 1, cy - 2, cx, cy + 8);
            solidrectangle(cx, cy + 4, cx + 3, cy + 5);
            solidrectangle(cx, cy + 7, cx + 3, cy + 8);
            setfillcolor(BLACK);
            solidcircle(cx, cy - 4, 1);
            break;
    }
    setlinestyle(PS_SOLID, 1);
}

static void drawPanel(int x0, int y0, int x1, int y1, COLORREF border) {
    setfillcolor(BLACK);
    solidrectangle(x0, y0, x1, y1);
    setlinecolor(border);
    setlinestyle(PS_SOLID, 2);
    rectangle(x0, y0, x1, y1);
    setlinestyle(PS_SOLID, 1);
}

// ----------------------------------------------------------------------------
//  Screens
// ----------------------------------------------------------------------------
static void drawHUD() {
    TCHAR buf[64];
    drawText(_T("1UP"), 28, 2, 18, WHITE, 0);
    _stprintf(buf, _T("%d"), score);
    drawText(buf, 28, 22, 20, WHITE, 0);
    drawText(_T("HIGH SCORE"), SCR_W / 2, 2, 18, WHITE, 1);
    _stprintf(buf, _T("%d"), hiScore);
    drawText(buf, SCR_W / 2, 22, 20, WHITE, 1);
    drawText(_T("LEVEL"), SCR_W - 28, 2, 18, WHITE, 2);
    _stprintf(buf, _T("%d"), level);
    drawText(buf, SCR_W - 28, 22, 20, WHITE, 2);

    int by = HUD_TOP + ROWS * T;
    setlinecolor(RGB(33, 33, 255));
    line(0, by + 2, SCR_W, by + 2);
    for (int i = 0; i < lives - 1 && i < 6; i++)
        drawPac(30 + i * 30, by + 22, 2, 0.6);
    int shown = level < 6 ? level : 6;
    for (int i = 0; i < shown; i++) {
        int idx = level - 1 - i; if (idx > 5) idx = 5;
        drawFruit(SCR_W - 30 - i * 28, by + 22, idx);
    }
}

static void drawMenu() {
    drawText(_T("PAC-MAN"), SCR_W / 2 + 3, 123, 78, RGB(255, 120, 0), 1);
    drawText(_T("PAC-MAN"), SCR_W / 2, 120, 78, RGB(255, 233, 0), 1);

    int u = tick % 1300;
    int cy = 300;
    int pxx; bool right;
    if (u < 650) { right = true;  pxx = -40 + u * (SCR_W + 300) / 650; }
    else         { right = false; pxx = SCR_W + 260 - (u - 650) * (SCR_W + 300) / 650; }
    for (int i = 0; i < 4; i++) {
        int gx = pxx - 48 * (i + 1);                         // ghosts trail behind (chasing) or run ahead (scared)
        drawGhost(gx, cy, i, right ? 0 : 2, !right, !right && ((tick / 10) & 1) && (u > 1100), false);
    }
    drawPac(pxx, cy, right ? 0 : 2, 0.04 + 0.76 * fabs(sin(tick * 0.25)));

    drawText(_T("BLINKY  - shadow"),  150, 380, 20, GHOST_COL[0], 0);
    drawText(_T("PINKY   - speedy"),  150, 406, 20, GHOST_COL[1], 0);
    drawText(_T("INKY    - bashful"), 150, 432, 20, GHOST_COL[2], 0);
    drawText(_T("CLYDE   - pokey"),   150, 458, 20, GHOST_COL[3], 0);

    if ((tick / 30) & 1) drawText(_T("PRESS ENTER TO START"), SCR_W / 2, 520, 26, WHITE, 1);
    drawText(_T("ARROWS / WASD : MOVE"), SCR_W / 2, 570, 18, RGB(180, 180, 255), 1);
    drawText(_T("P : PAUSE     ESC : MENU / QUIT"), SCR_W / 2, 594, 18, RGB(180, 180, 255), 1);
}

static void drawGame() {
    bool whiteFlash = (state == S_CLEAR && stateTimer >= 40 && ((stateTimer - 40) / 16) % 2 == 0);
    putimage(0, HUD_TOP, whiteFlash ? &mazeWhite : &mazeBlue);

    // dots & pellets
    bool blink = ((tick / 14) & 1) == 0;
    setfillcolor(RGB(255, 184, 174));
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) {
            char ch = grid[r][c];
            int cx = c * T + T / 2, cy = HUD_TOP + r * T + T / 2;
            if (ch == '.') solidrectangle(cx - 2, cy - 2, cx + 1, cy + 1);
            else if (ch == 'o' && (blink || paused)) solidcircle(cx, cy, 6);
        }
    }

    if (fruitTimer > 0) drawFruit(FRUIT_X, HUD_TOP + FRUIT_Y, levelIdx(5));

    bool hideGhosts = (state == S_CLEAR) || (state == S_DYING && stateTimer > 40);
    bool showPac = true;

    // Pac-Man
    if (state == S_DYING) {
        if (stateTimer <= 40) drawPac(px, HUD_TOP + py, pdir, 0.5);
        else {
            double p = (stateTimer - 40) / 80.0;
            if (p < 1.0) {
                // death animation: mouth opens until the body disappears (always facing up)
                static const double UP = PI / 2.0;
                setfillcolor(RGB(255, 233, 0));
                double m = 0.2 + p * (PI - 0.2);
                solidpie(px - 11, HUD_TOP + py - 11, px + 11, HUD_TOP + py + 11, UP + m, UP + 2.0 * PI - m);
            }
        }
        showPac = false;
    }
    if (showPac) {
        double mouth = 0.04 + 0.76 * fabs(sin(pacAnim * 0.12));
        if (state == S_PLAY && freezeT > 0) showPac = false;       // pac vanishes while a ghost is eaten
        if (showPac) drawPac(px, HUD_TOP + py, pdir, mouth);
    }

    // ghosts
    if (!hideGhosts) {
        for (int i = 3; i >= 0; i--) {
            Ghost& g = gh[i];
            if (i == popGhost && freezeT > 0) continue;
            bool eyes = (g.state == G_EATEN || g.state == G_ENTER);
            bool flash = g.fright && frightTimer < 130 && ((frightTimer / 13) & 1) == 0;
            drawGhost(g.x, HUD_TOP + g.y, i, g.dir, g.fright && !eyes, flash, eyes);
        }
    }

    // score popup
    if (popT > 0) {
        TCHAR buf[16];
        _stprintf(buf, _T("%d"), popVal);
        drawText(buf, popX, HUD_TOP + popY - 8, 16, popCol, 1);
    }

    // overlays
    int midY = HUD_TOP + 17 * T;
    if (state == S_READY) {
        drawText(_T("READY!"), SCR_W / 2, midY - 1, 22, RGB(255, 233, 0), 1);
    } else if (state == S_PLAY && paused) {
        drawPanel(SCR_W / 2 - 120, midY - 40, SCR_W / 2 + 120, midY + 70, RGB(255, 233, 0));
        drawText(_T("PAUSED"), SCR_W / 2, midY - 28, 32, RGB(255, 233, 0), 1);
        drawText(_T("P : RESUME"), SCR_W / 2, midY + 14, 18, WHITE, 1);
        drawText(_T("ESC : MENU"), SCR_W / 2, midY + 38, 18, WHITE, 1);
    } else if (state == S_OVER) {
        TCHAR buf[64];
        drawPanel(SCR_W / 2 - 150, midY - 50, SCR_W / 2 + 150, midY + 100, RGB(255, 0, 0));
        drawText(_T("GAME OVER"), SCR_W / 2, midY - 38, 36, RGB(255, 0, 0), 1);
        _stprintf(buf, _T("SCORE  %d"), score);
        drawText(buf, SCR_W / 2, midY + 10, 22, WHITE, 1);
        if (score > 0 && score >= hiScore)
            drawText(_T("NEW HIGH SCORE!"), SCR_W / 2, midY + 38, 20, RGB(255, 233, 0), 1);
        if ((tick / 30) & 1) drawText(_T("PRESS ENTER"), SCR_W / 2, midY + 68, 18, WHITE, 1);
    }
}

static void render() {
    setbkcolor(BLACK);
    cleardevice();
    setbkmode(TRANSPARENT);
    drawHUD();
    if (state == S_MENU) drawMenu(); else drawGame();
}

// ----------------------------------------------------------------------------
//  main
// ----------------------------------------------------------------------------
int main() {
    srand((unsigned)time(NULL));

    // ask Windows for 1 ms timer resolution (loaded dynamically, no extra link flag needed)
    typedef UINT (WINAPI *TimePeriodFn)(UINT);
    HMODULE winmm = LoadLibraryA("winmm.dll");
    if (winmm) {
        TimePeriodFn tbp = (TimePeriodFn)GetProcAddress(winmm, "timeBeginPeriod");
        if (tbp) tbp(1);
    }

    hWnd = initgraph(SCR_W, SCR_H);
    SetWindowText(hWnd, _T("Pac-Man"));
    setbkmode(TRANSPARENT);

    loadHi();
    buildMaze(mazeBlue, RGB(40, 60, 255));
    buildMaze(mazeWhite, RGB(255, 255, 255));
    initLevel();
    initPositions();
    level = 1; score = 0; lives = 3;
    state = S_MENU; stateTimer = 0;

    BeginBatchDraw();

    LARGE_INTEGER fq, last, now;
    QueryPerformanceFrequency(&fq);
    QueryPerformanceCounter(&last);
    double acc = 0;
    const double DT = 1.0 / 60.0;

    while (!quitFlag) {
        if (!IsWindow(hWnd)) break;
        QueryPerformanceCounter(&now);
        acc += (double)(now.QuadPart - last.QuadPart) / (double)fq.QuadPart;
        last = now;
        if (acc > 0.25) acc = 0.25;

        bool updated = false;
        while (acc >= DT && !quitFlag) {
            update();
            acc -= DT;
            updated = true;
        }
        if (updated) {
            render();
            FlushBatchDraw();
        }
        Sleep(1);
    }

    saveHi();
    EndBatchDraw();
    closegraph();
    return 0;
}
