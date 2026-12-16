#include <GL/freeglut.h>
#include <iostream>
#include <fstream>
#include <vector>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <string>
#include <stdint.h>

using namespace std;

static const int W = 1200, H = 800;
static const float PI = 3.14159265f;
int winW = W, winH = H;

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
unsigned char clampColor(int v) { return (unsigned char)(v < 0 ? 0 : (v > 255 ? 255 : v)); }
float frand() { return (float)rand() / (float)RAND_MAX; }
float lerpf(float a, float b, float t) { return a + (b - a) * t; }

uint32_t readInt(const unsigned char* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

string exeDirectory(const char* argv0) {

    string full = argv0 ? argv0 : "";
    size_t slash = full.find_last_of("/\\");
    if (slash == string::npos) return ".";
    if (slash == 0) return full.substr(0, 1);
    return full.substr(0, slash);
}

bool loadBMP(const string& filename, vector<unsigned char>& out) {
    ifstream file(filename.c_str(), ios::binary);
    if (!file.is_open()) return false;

    unsigned char header[54];
    file.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!file || header[0] != 'B' || header[1] != 'M' ||
            readInt(&header[14]) < 40) {
        cout << "Invalid BMP file: " << filename << endl;
        return false;
    }

    int32_t width = static_cast<int32_t>(readInt(&header[18]));
    int32_t height = static_cast<int32_t>(readInt(&header[22]));
    uint32_t offset = readInt(&header[10]);
    int planes = header[26] | (header[27] << 8);
    int bits = header[28] | (header[29] << 8);
    uint32_t compression = readInt(&header[30]);
    if (width <= 0 || width > 8192 || height == 0 ||
        height < -8192 || height > 8192 || planes != 1 ||
        (bits != 24 && bits != 32) || compression != 0 || offset < 54) {
        cout << "Unsupported BMP: " << filename
             << " (use an uncompressed 24-bit or 32-bit BMP)." << endl;
        return false;
    }

    const int sourceH = height < 0 ? -height : height;
    const int bpp = bits / 8;
    const size_t rowSize = (size_t(width) * bpp + 3u) & ~size_t(3u);
    vector<unsigned char> row(rowSize);
    vector<unsigned char> image(size_t(width) * sourceH * 3);

    file.seekg(offset, ios::beg);
    for (int y = 0; y < sourceH; ++y) {
        file.read(reinterpret_cast<char*>(&row[0]), rowSize);
        if (!file) {
            cout << "Incomplete BMP file: " << filename << endl;
            return false;
        }
        int destY = height > 0 ? y : sourceH - 1 - y;
        for (int x = 0; x < width; ++x) {
            size_t srcIndex = size_t(x) * bpp;
            size_t dstIndex = (size_t(destY) * width + x) * 3;
            image[dstIndex] = row[srcIndex + 2];
            image[dstIndex + 1] = row[srcIndex + 1];
            image[dstIndex + 2] = row[srcIndex];
        }
    }

    if (width == W && sourceH == H) {
        out.swap(image);
    } else {
        out.resize(W * H * 3);
        for (int y = 0; y < H; ++y) {
            int sy = y * sourceH / H;
            for (int x = 0; x < W; ++x) {
                int sx = x * width / W;
                size_t from = (size_t(sy) * width + sx) * 3;
                size_t to = (size_t(y) * W + x) * 3;
                memcpy(&out[to], &image[from], 3);
            }
        }
    }
    cout << filename << " loaded (" << width << " x " << sourceH << ")." << endl;
    return true;
}

bool loadSceneImage(const char* name, const string& exeDir,
                    vector<unsigned char>& out) {
    const string paths[] = {
        exeDir + "/" + name,
        string(name),
        string("bin/Debug/") + name,
        string("bin/Release/") + name,
        exeDir + "/../../" + name,
        exeDir + "/../Debug/" + name,
        exeDir + "/../Release/" + name
    };
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        if (loadBMP(paths[i], out)) return true;
    }
    cerr << "Cannot load " << name << ". Put a valid BMP beside the executable." << endl;
    return false;
}

void getRGB(const vector<unsigned char>& img, int x, int y, int& r, int& g, int& b) {
    if (x < 0 || x >= W || y < 0 || y >= H) { r = g = b = 0; return; }
    int idx = (y * W + x) * 3; r = img[idx]; g = img[idx + 1]; b = img[idx + 2];
}
void setRGB(vector<unsigned char>& img, int x, int y, int r, int g, int b) {
    if (x < 0 || x >= W || y < 0 || y >= H) return;
    int idx = (y * W + x) * 3; img[idx] = clampColor(r); img[idx + 1] = clampColor(g); img[idx + 2] = clampColor(b);
}
int topCoord(int y) { return H - 1 - y; }
float glY(float topY) { return (float)H - topY; }

vector<unsigned char> orig[3];
vector<unsigned char> animCur;
vector<unsigned char> animPrev;
vector<unsigned char> animShow;

int curScene = 0, nextScene = 0;
float fadeT = 1.0f;
bool paused = false, autoCycle = false, fullscreenOn = false;
float timeValue = 0.0f, sceneTime = 0.0f, autoTimer = 0.0f;

const char* SCENE_TITLE[3] = { "Scene 1 / 3  -  Valley Flash Flood", "Scene 2 / 3  -  Breaking Bridge", "Scene 3 / 3  -  The Building That Held On" };
const char* SCENE_SUB[3] = { "A mountain village is swallowed as the river rises", "A suspension bridge gives way to the raging water", "Gutted by the flood, one building still stands" };

bool inRect(int x, int topY, int x0, int t0, int x1, int t1) { return x >= x0 && x < x1 && topY >= t0 && topY < t1; }

bool isWater0(int x, int topY) {
    return inRect(x, topY, 560, 330, 1200, 800) || inRect(x, topY, 60, 560, 560, 800);
}
bool isWater1(int x, int topY) {
    return inRect(x, topY, 0, 600, 1200, 800);
}
bool isMist1(int x, int topY) {
    if (topY > 230) return false;
    int r, g, b; getRGB(orig[1], x, H - 1 - topY, r, g, b);
    return r > 165 && g > 165 && b > 165 && abs(r - b) < 40;
}
bool isWater2(int x, int topY) {
    if (inRect(x, topY, 0, 560, 230, 700)) return true;
    if (topY >= 680 && topY < 800 && !(x >= 995 && x < 1200)) return true;
    return false;
}

bool findNearbyWater(bool (*pred)(int, int), int sx, int sTop, int& outX, int& outTop) {
    for (int radius = 0; radius <= 6; radius++)
        for (int dy = -radius; dy <= radius; dy++)
            for (int dx = -radius; dx <= radius; dx++) {
                int nx = sx + dx, nt = sTop + dy;
                if (nx >= 0 && nx < W && nt >= 0 && nt < H && pred(nx, nt)) { outX = nx; outTop = nt; return true; }
            }
    return false;
}

void applyWaterWarp(vector<unsigned char>& dst, const vector<unsigned char>& src, bool (*pred)(int, int), float t, float strength) {
    for (int y = 0; y < H; y++) {
        int topY = topCoord(y);
        for (int x = 0; x < W; x++) {
            if (!pred(x, topY)) continue;
            float wave1 = 8.0f * strength * sinf(0.020f * topY + t * 4.0f);
            float wave2 = 5.0f * strength * sinf(0.018f * x + t * 5.5f);
            float wave3 = 3.0f * strength * sinf(0.040f * (x + topY) + t * 6.0f);
            int sx = (int)clampf(x + wave1 + wave2, 0, W - 1);
            int sTop = (int)clampf(topY + wave3, 0, H - 1);
            int srcX = sx, srcTop = sTop;
            if (!pred(srcX, srcTop)) { if (!findNearbyWater(pred, sx, sTop, srcX, srcTop)) { srcX = x; srcTop = topY; } }
            int r, g, b; getRGB(src, srcX, H - 1 - srcTop, r, g, b);
            float shimmer = 1.0f + 0.10f * sinf(t * 8.0f + x * 0.05f + topY * 0.04f);
            int nr = (int)(r * shimmer), ng = (int)(g * shimmer), nb = (int)(b * shimmer);
            if (r > 150 && g > 140 && b > 120) {
                float sparkle = 18.0f * (0.5f + 0.5f * sinf(t * 10.0f + x * 0.07f));
                nr += (int)sparkle; ng += (int)sparkle; nb += (int)sparkle;
            }
            setRGB(dst, x, H - 1 - topY, nr, ng, nb);
        }
    }
}
void applyMistDrift(vector<unsigned char>& dst, const vector<unsigned char>& src, float t) {
    for (int y = 0; y < H; y++) {
        int topY = topCoord(y);
        for (int x = 0; x < W; x++) {
            if (!isMist1(x, topY)) continue;
            float drift = t * 9.0f;
            int sx = x - (int)drift; while (sx < 0) sx += W; while (sx >= W) sx -= W;
            int r, g, b; getRGB(src, isMist1(sx, topY) ? sx : x, H - 1 - topY, r, g, b);
            setRGB(dst, x, H - 1 - topY, r, g, b);
        }
    }
}

void updateImage() {
    animCur = orig[curScene];
    float t = timeValue;
    if (curScene == 0) applyWaterWarp(animCur, orig[0], isWater0, t, 1.0f);
    else if (curScene == 1) { applyMistDrift(animCur, orig[1], t); applyWaterWarp(animCur, orig[1], isWater1, t, 1.3f); }
    else applyWaterWarp(animCur, orig[2], isWater2, t, 0.8f);
}

enum PType { P_SPLASH, P_RAIN, P_RIPPLE, P_SPARK };
struct Particle { float x, topY, vx, vtop, life, maxLife, r, g, b, size; PType type; bool used; };
vector<Particle> parts;
void spawnPart(PType ty, float x, float topY, float vx, float vtop, float life, float r, float g, float b, float size) {
    if (parts.size() > 900) return;
    Particle p; p.type = ty; p.x = x; p.topY = topY; p.vx = vx; p.vtop = vtop; p.life = life; p.maxLife = life; p.r = r; p.g = g; p.b = b; p.size = size; p.used = true;
    parts.push_back(p);
}
void burstSplash(float x, float topY, int n) {
    for (int i = 0; i < n; i++) { float a = frand() * 2 * PI, sp = 1.2f + frand() * 2.6f;
        spawnPart(P_SPLASH, x, topY, cosf(a) * sp * 18, -(1.0f + frand() * 2.2f) * 18, 0.5f + frand() * 0.4f, 0.80f, 0.70f, 0.55f, 3 + frand() * 3); }
}
void updateParticles(float dt) {
    for (size_t i = 0; i < parts.size();) {
        Particle& p = parts[i];
        p.life -= dt;
        if (p.life <= 0) { p = parts.back(); parts.pop_back(); continue; }
        if (p.type == P_SPLASH) { p.vtop += 55.0f * dt; p.x += p.vx * dt; p.topY += p.vtop * dt; }
        else if (p.type == P_RAIN) { p.topY += p.vtop * dt; p.x += p.vx * dt; if (p.topY > 800) p.life = 0; }
        else if (p.type == P_RIPPLE) {   }
        i++;
    }
}
void drawParticles() {
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDisable(GL_LIGHTING);
    for (size_t i = 0; i < parts.size(); i++) {
        Particle& p = parts[i]; float a = clampf(p.life / p.maxLife, 0, 1); float gx = p.x, gy = glY(p.topY);
        if (p.type == P_RIPPLE) {
            float f = 1.0f - a, rad = 6.0f + f * 46.0f;
            glColor4f(1, 1, 1, a * 0.55f); glLineWidth(2.0f);
            glBegin(GL_LINE_LOOP); for (int k = 0; k < 28; k++) { float ang = k * 2 * PI / 28; glVertex2f(gx + cosf(ang) * rad, gy + sinf(ang) * rad * 0.42f); } glEnd();
        } else if (p.type == P_RAIN) {
            glColor4f(0.75f, 0.82f, 0.88f, 0.55f * a); glLineWidth(1.4f);
            glBegin(GL_LINES); glVertex2f(gx, gy); glVertex2f(gx - 3, gy + 20); glEnd();
        } else {
            glColor4f(p.r, p.g, p.b, a); glPointSize(p.size);
            glBegin(GL_POINTS); glVertex2f(gx, gy); glEnd();
        }
    }
    glDisable(GL_BLEND);
}

struct Debris { float x, topY, speed, phase, w, h; int cr, cg, cb; };
vector<Debris> debris;
void initDebris() {
    debris.clear();
    for (int i = 0; i < 10; i++) { Debris d; d.x = frand() * W; d.topY = 540 + frand() * 230; d.speed = 26 + frand() * 24; d.phase = frand() * 10;
        d.w = 22 + frand() * 20; d.h = 7 + frand() * 4; d.cr = 70 + rand() % 50; d.cg = 46 + rand() % 34; d.cb = 24 + rand() % 18; debris.push_back(d); }
}
void updateDebris(float dt, bool leftToRight) {
    for (size_t i = 0; i < debris.size(); i++) {
        Debris& d = debris[i]; d.x += (leftToRight ? 1 : -1) * d.speed * dt;
        if (leftToRight && d.x > W + 40) d.x = -40;
        if (!leftToRight && d.x < -40) d.x = W + 40;
    }
}

void drawLog(float cx, float cy, float w, float h, float ang, int r, int g, int b) {
    const int SEG = 18;
    glPushMatrix(); glTranslatef(cx, cy, 0); glRotatef(ang, 0, 0, 1);

    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.08f, 0.07f, 0.05f, 0.22f);
    glBegin(GL_TRIANGLE_FAN); glVertex2f(0, -h * 0.35f);
    for (int k = 0; k <= SEG; k++) { float a = k * 2 * PI / SEG; glVertex2f(cosf(a) * w * 0.56f, -h * 0.35f + sinf(a) * h * 0.85f); }
    glEnd();
    glDisable(GL_BLEND);

    glShadeModel(GL_SMOOTH);
    glBegin(GL_TRIANGLE_FAN);
    glColor3ub((unsigned char)clampf(r + 45, 0, 255), (unsigned char)clampf(g + 35, 0, 255), (unsigned char)clampf(b + 22, 0, 255));
    glVertex2f(0, 0);
    glColor3ub((unsigned char)(r * 0.55f), (unsigned char)(g * 0.55f), (unsigned char)(b * 0.55f));
    for (int k = 0; k <= SEG; k++) { float a = k * 2 * PI / SEG; glVertex2f(cosf(a) * w * 0.5f, sinf(a) * h * 0.5f); }
    glEnd();
    glShadeModel(GL_FLAT);

    glColor3ub((unsigned char)(r * 0.4f), (unsigned char)(g * 0.4f), (unsigned char)(b * 0.4f));
    glLineWidth(1.4f);
    glBegin(GL_LINES); glVertex2f(-w * 0.42f, 0); glVertex2f(w * 0.42f, 0); glEnd();
    for (int s = -1; s <= 1; s += 2) {
        glBegin(GL_LINE_LOOP); for (int k = 0; k < 10; k++) { float a = k * 2 * PI / 10; glVertex2f(s * w * 0.3f + cosf(a) * w * 0.07f, sinf(a) * h * 0.22f); } glEnd();
    }
    glPopMatrix();
}
void drawDebrisInScene(int scene) {
    if (scene != 0 && scene != 2) return;
    for (size_t i = 0; i < debris.size(); i++) {
        Debris& d = debris[i]; bool inBand = (scene == 0) ? isWater0((int)d.x, (int)d.topY) : isWater2((int)d.x, (int)d.topY);
        if (!inBand) continue;
        float bob = sinf(timeValue * 3 + d.phase) * 3.0f, ang = sinf(timeValue * 1.3f + d.phase) * 9.0f;
        drawLog(d.x, glY(d.topY) + bob, d.w, d.h, ang, d.cr, d.cg, d.cb);
    }
}

static const int N_PLANKS = 13;
struct Plank { float x0, x1, breakAt; float fx, ftop, fvtop, frot; bool broken, splashed; };
Plank planks[N_PLANKS];
float bridgeTopY(float x) { return 520.0f - 60.0f * (x / 1200.0f) + 90.0f * sinf(PI * x / 1200.0f); }
void initBridge() {
    for (int i = 0; i < N_PLANKS; i++) { Plank& p = planks[i]; float f0 = 70.0f + i * (1060.0f / N_PLANKS), f1 = f0 + 1060.0f / N_PLANKS - 8.0f;
        p.x0 = f0; p.x1 = f1; p.breakAt = 5.5f + (0.75f - fabsf((i - N_PLANKS / 2.0f) / N_PLANKS)) * 2.0f + frand() * 1.0f;
        p.broken = false; p.splashed = false; p.fx = (f0 + f1) * 0.5f; p.ftop = bridgeTopY(p.fx); p.fvtop = 0; p.frot = 0; }
}
const float BRIDGE_LOOP = 20.0f;
void updateBridge(float dt) {
    float lt = fmodf(sceneTime, BRIDGE_LOOP);
    if (lt < dt) initBridge();
    for (int i = 0; i < N_PLANKS; i++) {
        Plank& p = planks[i];
        if (!p.broken) { if (lt > p.breakAt) p.broken = true; continue; }
        p.fvtop += 70.0f * dt; p.ftop += p.fvtop * dt; p.frot += dt * 220.0f;
        float waterY = 660.0f + 20.0f * sinf(p.fx * 0.01f);
        if (!p.splashed && p.ftop >= waterY) { p.splashed = true; burstSplash(p.fx, waterY, 16); }
    }
}
void drawBridge() {
    float lt = fmodf(sceneTime, BRIDGE_LOOP);
    glDisable(GL_BLEND);
    for (int i = 0; i < N_PLANKS; i++) {
        Plank& p = planks[i];
        if (!p.broken) {
            float mx = (p.x0 + p.x1) * 0.5f, my = bridgeTopY(mx);
            float sway = sinf(timeValue * 1.6f + i) * 1.6f;
            glPushMatrix(); glTranslatef(mx, glY(my) + sway, 0);
            glColor3ub(74, 54, 34); glBegin(GL_QUADS);
            float hw = (p.x1 - p.x0) * 0.5f;
            glVertex2f(-hw, -5); glVertex2f(hw, -5); glVertex2f(hw, 5); glVertex2f(-hw, 5); glEnd();
            if (lt > p.breakAt - 1.6f) {
                float g = clampf((lt - (p.breakAt - 1.6f)) / 1.6f, 0, 1);
                glColor3ub(25, 18, 12); glLineWidth(2.0f);
                glBegin(GL_LINE_STRIP); for (int k = 0; k <= 5; k++) { float f = k / 5.0f * g; glVertex2f(-hw + f * hw * 2, (k % 2 ? 3.0f : -3.0f)); } glEnd();
            }
            glPopMatrix();
        } else if (p.ftop < 820) {
            glPushMatrix(); glTranslatef(p.fx, glY(p.ftop), 0); glRotatef(p.frot, 0, 0, 1);
            glColor3ub(74, 54, 34); float hw = (p.x1 - p.x0) * 0.5f;
            glBegin(GL_QUADS); glVertex2f(-hw, -5); glVertex2f(hw, -5); glVertex2f(hw, 5); glVertex2f(-hw, 5); glEnd();
            glPopMatrix();
        }
    }

    glColor3ub(40, 32, 26); glLineWidth(2.5f);
    for (int side = -1; side <= 1; side += 2) {
        glBegin(GL_LINE_STRIP);
        for (int k = 0; k <= 40; k++) { float x = k / 40.0f * 1200.0f; glVertex2f(x, glY(bridgeTopY(x)) + side * 14 - 20); }
        glEnd();
    }
}

float ripplePts[3][2] = { {250, 650}, {520, 665}, {780, 648} };
float rippleTimer = 0;
void updateRipples(float dt) {
    rippleTimer -= dt;
    if (curScene == 2 && rippleTimer <= 0) { rippleTimer = 1.1f; int k = rand() % 3; spawnPart(P_RIPPLE, ripplePts[k][0] + frand() * 40 - 20, ripplePts[k][1], 0, 0, 1.8f, 1, 1, 1, 1); }
}

float rainTimer = 0;
void updateRain(float dt) {
    if (curScene != 1) return;
    rainTimer -= dt;
    while (rainTimer <= 0) { rainTimer += 0.012f; spawnPart(P_RAIN, frand() * (W + 200) - 100, -20, -35 - frand() * 15, 480 + frand() * 160, 1.4f, 1, 1, 1, 1); }
}

struct Pt { float x, y; Pt(float px, float py) : x(px), y(py) {} };
vector<Pt> boltMain, boltBranch;
bool strikeActive = false;
float strikeClock = 0, boltTimer = 3.0f;
float stormDark = 0.32f;

float triPulse(float t, float start, float dur) {
    if (t < start || t > start + dur) return 0;
    float f = (t - start) / dur;
    return f < 0.3f ? f / 0.3f : (1.0f - (f - 0.3f) / 0.7f);
}
float lightningBrightness(float tc) {
    float b = 0;
    b = fmaxf(b, triPulse(tc, 0.00f, 0.11f));
    b = fmaxf(b, triPulse(tc, 0.17f, 0.08f) * 0.65f);
    b = fmaxf(b, triPulse(tc, 0.32f, 0.14f) * 0.40f);
    return clampf(b, 0, 1);
}
void buildBolt(vector<Pt>& out, float x0, float yTop, float stopY, float wobble) {
    out.clear(); float x = x0, y = yTop; out.push_back(Pt(x, y));
    while (y > stopY) { y -= 34 + frand() * 46; x = clampf(x + (frand() - 0.5f) * wobble, 20, (float)(W - 20)); out.push_back(Pt(x, y)); }
}
void genLightning() {
    float x0 = 80 + frand() * (W - 160);
    buildBolt(boltMain, x0, (float)H + 10, 30 + frand() * 180, 70);
    boltBranch.clear();
    if (boltMain.size() > 3) {
        size_t k = boltMain.size() / 3 + rand() % (boltMain.size() / 3 + 1);
        Pt start = boltMain[k]; float x = start.x, y = start.y; boltBranch.push_back(start);
        int steps = 2 + rand() % 3;
        for (int i = 0; i < steps; i++) { y -= 26 + frand() * 34; x = clampf(x + (frand() - 0.3f) * 90, 10, (float)(W - 10)); boltBranch.push_back(Pt(x, y)); }
    }
}
void drawBoltPath(const vector<Pt>& pts, float alpha) {
    if (pts.size() < 2 || alpha <= 0.01f) return;
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glDisable(GL_LIGHTING);
    glColor4f(0.55f, 0.65f, 1.0f, alpha * 0.5f); glLineWidth(9.0f);
    glBegin(GL_LINE_STRIP); for (size_t i = 0; i < pts.size(); i++) glVertex2f(pts[i].x, pts[i].y); glEnd();
    glColor4f(0.95f, 0.97f, 1.0f, alpha); glLineWidth(2.4f);
    glBegin(GL_LINE_STRIP); for (size_t i = 0; i < pts.size(); i++) glVertex2f(pts[i].x, pts[i].y); glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDisable(GL_BLEND);
}

void drawText(float x, float y, const char* s, void* font) { glRasterPos2f(x, y); for (const char* c = s; *c; c++) glutBitmapCharacter(font, *c); }
void fillRect2D(float x, float y, float w, float h, float r, float g, float b, float a) {
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glColor4f(r, g, b, a);
    glBegin(GL_QUADS); glVertex2f(x, y); glVertex2f(x + w, y); glVertex2f(x + w, y + h); glVertex2f(x, y + h); glEnd(); glDisable(GL_BLEND);
}
void fillRectAdd2D(float x, float y, float w, float h, float r, float g, float b, float a) {
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glColor4f(r, g, b, a);
    glBegin(GL_QUADS); glVertex2f(x, y); glVertex2f(x + w, y); glVertex2f(x + w, y + h); glVertex2f(x, y + h); glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDisable(GL_BLEND);
}

void switchScene(int s) {
    if (s == curScene) return;
    animPrev = animCur.empty() ? orig[curScene] : animCur;
    curScene = s; sceneTime = 0; fadeT = 0;
    if (curScene == 1) initBridge();
    parts.clear();
    updateImage();
}

void display() {
    glClear(GL_COLOR_BUFFER_BIT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    if (fadeT >= 1.0f) animShow = animCur;
    else { animShow.resize(animCur.size()); for (size_t i = 0; i < animCur.size(); i++) animShow[i] = (unsigned char)lerpf((float)animPrev[i], (float)animCur[i], fadeT); }

    float flashB = strikeActive ? lightningBrightness(strikeClock) : 0.0f;

    glRasterPos2i(0, 0);

    glPixelZoom((float)winW / W, (float)winH / H);
    glDrawPixels(W, H, GL_RGB, GL_UNSIGNED_BYTE, &animShow[0]);
    glPixelZoom(1.0f, 1.0f);

    if (fadeT > 0.5f) {
        if (curScene == 1) drawBridge();
        drawDebrisInScene(curScene);
        drawParticles();
    }

    fillRect2D(0, 0, (float)W, (float)H, 0.015f, 0.02f, 0.05f, stormDark * (1.0f - flashB * 0.85f));
    if (flashB > 0.01f) {
        fillRectAdd2D(0, 0, (float)W, (float)H, 0.75f, 0.82f, 1.0f, flashB * 0.55f);
        float boltAlpha = clampf(flashB * 1.3f, 0, 1);
        drawBoltPath(boltMain, boltAlpha);
        drawBoltPath(boltBranch, boltAlpha * 0.8f);
        if (!boltMain.empty()) {
            Pt gp = boltMain.back();
            glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glColor4f(0.8f, 0.88f, 1.0f, boltAlpha * 0.35f);
            glBegin(GL_TRIANGLE_FAN); glVertex2f(gp.x, gp.y);
            for (int k = 0; k <= 20; k++) { float a = k * 2 * PI / 20; glVertex2f(gp.x + cosf(a) * 70, gp.y + sinf(a) * 70); }
            glEnd(); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDisable(GL_BLEND);
        }
    }

    glColor4f(0, 0, 0, 0);
    fillRect2D(0, H - 64, (float)W, 64, 0, 0, 0, 0.42f);
    glColor3f(1, 0.93f, 0.55f); drawText(28, H - 34, SCENE_TITLE[curScene], GLUT_BITMAP_HELVETICA_18);
    glColor3f(0.85f, 0.9f, 0.95f); drawText(28, H - 54, SCENE_SUB[curScene], GLUT_BITMAP_HELVETICA_12);
    fillRect2D(0, 0, (float)W, 30, 0, 0, 0, 0.42f);
    glColor3f(1, 1, 1); drawText(16, 10, "1 Valley  2 Bridge  3 Building  N next  A auto-cycle  L strike lightning  P pause  F fullscreen  ESC quit", GLUT_BITMAP_HELVETICA_12);
    if (paused) { fillRect2D(0, 0, (float)W, (float)H, 0, 0, 0, 0.35f); glColor3f(1, 1, 1); drawText(W / 2.0f - 60, H / 2.0f, "PAUSED", GLUT_BITMAP_HELVETICA_18); }

    glutSwapBuffers();
}

void timer(int) {
    float dt = 0.03f;
    if (!paused) {
        timeValue += dt; sceneTime += dt;
        if (fadeT < 1.0f) fadeT = clampf(fadeT + dt / 0.7f, 0, 1);
        updateImage();
        updateParticles(dt);
        updateDebris(dt, curScene == 0);
        if (curScene == 1) updateBridge(dt);
        updateRipples(dt);
        updateRain(dt);
        boltTimer -= dt;
        if (!strikeActive && boltTimer <= 0) { strikeActive = true; strikeClock = 0; genLightning(); boltTimer = 4.0f + frand() * 6.0f; }
        if (strikeActive) { strikeClock += dt; if (strikeClock > 0.55f) strikeActive = false; }
        if (autoCycle) { autoTimer += dt; if (autoTimer > 13.0f) { autoTimer = 0; switchScene((curScene + 1) % 3); } }
    }
    glutPostRedisplay();
    glutTimerFunc(30, timer, 0);
}

void reshape(int w, int h) {
    winW = w; winH = (h == 0) ? 1 : h;
    glViewport(0, 0, winW, winH);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluOrtho2D(0, W, 0, H);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
}

void keyboard(unsigned char key, int, int) {
    if (key == 27) exit(0);
    if (key == '1') switchScene(0);
    if (key == '2') switchScene(1);
    if (key == '3') switchScene(2);
    if (key == 'n' || key == 'N') switchScene((curScene + 1) % 3);
    if (key == 'a' || key == 'A') autoCycle = !autoCycle;
    if (key == 'p' || key == 'P') paused = !paused;
    if (key == 'l' || key == 'L') { strikeActive = true; strikeClock = 0; genLightning(); boltTimer = 4.0f + frand() * 6.0f; }
    if (key == 'f' || key == 'F') { fullscreenOn = !fullscreenOn; if (fullscreenOn) glutFullScreen(); else { glutReshapeWindow(W, H); glutPositionWindow(40, 30); } }
}

int main(int argc, char** argv) {
    string exeDir = exeDirectory(argc > 0 ? argv[0] : "");
    bool valleyOK = loadSceneImage("valley.bmp", exeDir, orig[0]);
    bool bridgeOK = loadSceneImage("bridge.bmp", exeDir, orig[1]);
    bool buildingOK = loadSceneImage("building.bmp", exeDir, orig[2]);
    if (!valleyOK || !bridgeOK || !buildingOK) {
        cerr << "Required images: valley.bmp, bridge.bmp and building.bmp." << endl;
        return 1;
    }

    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB);

    initDebris(); initBridge(); animCur = orig[0]; fadeT = 1.0f;

    glutInitWindowSize(W, H);
    glutInitWindowPosition(40, 30);
    glutCreateWindow("Flood Twin - Himalayan Flash Flood Simulation");
    glClearColor(0, 0, 0, 1);

    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyboard);
    glutTimerFunc(30, timer, 0);

    glutMainLoop();
    return 0;
}
