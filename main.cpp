// EXPLOCRAFT starter - first test from your design doc:
//   seed terrain -> dig / place blocks -> save ONLY the changes -> reload
// raylib 5.0 on Android (NativeActivity).
// Touch: left side = move stick, right side = look, buttons = DIG / PLACE / JUMP / block type.

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>
#include <sys/stat.h>

// ---------------------------------------------------------------- settings
static const int CS = 16;        // chunk width and depth (blocks)
static const int CH = 64;        // world height (blocks)
static const int VIEW = 4;       // draw distance in chunks (raise on strong phones)
static const int KEEP = VIEW + 2;

enum Block : uint8_t { B_AIR = 0, B_GRASS, B_DIRT, B_STONE, B_SAND, B_BEDROCK };
static const Color BLOCK_COL[6] = {
    {0, 0, 0, 0}, {92, 160, 62, 255}, {121, 85, 57, 255},
    {128, 128, 134, 255}, {216, 200, 142, 255}, {38, 38, 44, 255}};
static const char* BLOCK_NAME[6] = {"air", "grass", "dirt", "stone", "sand", "bedrock"};
static const uint8_t PLACEABLE[4] = {B_STONE, B_DIRT, B_SAND, B_GRASS};

// ---------------------------------------------------------------- seed + terrain
static uint64_t gSeed = 20260101ULL;   // plain number; later: let the player type one

static uint32_t Hash2(int x, int z) {
    uint32_t s = (uint32_t)(gSeed ^ (gSeed >> 32));
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)z * 668265263u + s * 2246822519u + 0x9E3779B9u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float Rnd2(int x, int z) { return (Hash2(x, z) & 0xFFFFFF) / 16777216.0f; }
static float Smooth(float t) { return t * t * (3.0f - 2.0f * t); }

static float ValueNoise(float x, float z) {
    int xi = (int)floorf(x), zi = (int)floorf(z);
    float tx = Smooth(x - xi), tz = Smooth(z - zi);
    float a = Rnd2(xi, zi), b = Rnd2(xi + 1, zi), c = Rnd2(xi, zi + 1), d = Rnd2(xi + 1, zi + 1);
    float top = a + (b - a) * tx;
    float bot = c + (d - c) * tx;
    return top + (bot - top) * tz;
}

static int HeightAt(int x, int z) {
    float n = ValueNoise(x * 0.02f, z * 0.02f) * 0.6f +
              ValueNoise(x * 0.06f, z * 0.06f) * 0.3f +
              ValueNoise(x * 0.20f, z * 0.20f) * 0.1f;
    int h = 14 + (int)(n * 30.0f);
    return std::min(h, CH - 8);
}

static uint8_t TerrainBlock(int y, int h) {
    if (y == 0) return B_BEDROCK;
    if (y > h) return B_AIR;
    if (y == h) return (h <= 16) ? B_SAND : B_GRASS;
    if (y >= h - 3) return (h <= 16) ? B_SAND : B_DIRT;
    return B_STONE;
}

// ---------------------------------------------------------------- player edits (the ONLY thing saved)
static std::unordered_map<uint64_t, uint8_t> gEdits;
static bool gNeedSave = false;
static double gLastEdit = 0.0;

static inline uint64_t Pack(int x, int y, int z) {
    return ((uint64_t)(x + (1 << 20)) << 29) | ((uint64_t)(z + (1 << 20)) << 8) | (uint64_t)y;
}
static inline void Unpack(uint64_t k, int& x, int& y, int& z) {
    y = (int)(k & 255);
    z = (int)((k >> 8) & 0x1FFFFF) - (1 << 20);
    x = (int)((k >> 29) & 0x1FFFFF) - (1 << 20);
}

// ---------------------------------------------------------------- chunks
struct Chunk {
    int cx, cz;
    uint8_t b[CS * CH * CS];
    Mesh mesh;
    bool hasMesh;
    bool dirty;
};
static std::unordered_map<uint64_t, Chunk*> gChunks;
static Material gMat;

static inline int Idx(int x, int y, int z) { return (y * CS + z) * CS + x; }
static inline uint64_t CKey(int cx, int cz) { return ((uint64_t)(uint32_t)cx << 32) | (uint32_t)cz; }

static uint8_t GetBlock(int x, int y, int z) {
    if (y < 0) return B_BEDROCK;
    if (y >= CH) return B_AIR;
    auto it = gChunks.find(CKey(x >> 4, z >> 4));
    if (it != gChunks.end()) return it->second->b[Idx(x & 15, y, z & 15)];
    auto e = gEdits.find(Pack(x, y, z));
    if (e != gEdits.end()) return e->second;
    return TerrainBlock(y, HeightAt(x, z));
}

static Chunk* GenChunk(int cx, int cz) {
    Chunk* c = new Chunk();
    memset(c, 0, sizeof(Chunk));
    c->cx = cx;
    c->cz = cz;
    c->dirty = true;
    for (int z = 0; z < CS; z++)
        for (int x = 0; x < CS; x++) {
            int h = HeightAt(cx * CS + x, cz * CS + z);
            for (int y = 0; y < CH; y++) c->b[Idx(x, y, z)] = TerrainBlock(y, h);
        }
    for (auto& kv : gEdits) {  // apply saved player changes on top of the seed terrain
        int x, y, z;
        Unpack(kv.first, x, y, z);
        if ((x >> 4) == cx && (z >> 4) == cz) c->b[Idx(x & 15, y, z & 15)] = kv.second;
    }
    gChunks[CKey(cx, cz)] = c;
    return c;
}

static void FreeChunk(Chunk* c) {
    if (c->hasMesh) UnloadMesh(c->mesh);
    delete c;
}

// ---------------------------------------------------------------- meshing (only visible faces)
static const int FACE_N[6][3] = {{0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
static const int FACE_V[6][4][3] = {
    {{0, 1, 0}, {0, 1, 1}, {1, 1, 1}, {1, 1, 0}},  // +Y
    {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}},  // -Y
    {{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}},  // +X
    {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}},  // -X
    {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}},  // +Z
    {{0, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 0}}   // -Z
};
static const float FACE_SHADE[6] = {1.0f, 0.5f, 0.8f, 0.8f, 0.65f, 0.65f};
static const int TRI[6] = {0, 1, 2, 0, 2, 3};

static void BuildMesh(Chunk* c) {
    if (c->hasMesh) {
        UnloadMesh(c->mesh);
        c->hasMesh = false;
    }
    c->dirty = false;

    std::vector<float> vtx, nrm;
    std::vector<unsigned char> col;
    vtx.reserve(30000);
    nrm.reserve(30000);
    col.reserve(40000);

    for (int y = 0; y < CH; y++)
        for (int z = 0; z < CS; z++)
            for (int x = 0; x < CS; x++) {
                uint8_t blk = c->b[Idx(x, y, z)];
                if (blk == B_AIR) continue;
                int wx = c->cx * CS + x, wz = c->cz * CS + z;
                float var = 0.92f + (Hash2(wx + y * 7919, wz - y * 104729) & 255) / 255.0f * 0.16f;
                for (int f = 0; f < 6; f++) {
                    int nx = x + FACE_N[f][0], ny = y + FACE_N[f][1], nz = z + FACE_N[f][2];
                    uint8_t nb;
                    if (ny < 0) nb = B_BEDROCK;
                    else if (ny >= CH) nb = B_AIR;
                    else if (nx >= 0 && nx < CS && nz >= 0 && nz < CS) nb = c->b[Idx(nx, ny, nz)];
                    else nb = GetBlock(wx + FACE_N[f][0], ny, wz + FACE_N[f][2]);
                    if (nb != B_AIR) continue;  // hidden face

                    Color base = BLOCK_COL[blk];
                    if (blk == B_GRASS && f != 0) base = BLOCK_COL[B_DIRT];  // grass only on top
                    float s = FACE_SHADE[f] * var;
                    unsigned char r = (unsigned char)std::min(255.0f, base.r * s);
                    unsigned char g = (unsigned char)std::min(255.0f, base.g * s);
                    unsigned char bl = (unsigned char)std::min(255.0f, base.b * s);
                    for (int k = 0; k < 6; k++) {
                        const int* v = FACE_V[f][TRI[k]];
                        vtx.push_back((float)(x + v[0]));
                        vtx.push_back((float)(y + v[1]));
                        vtx.push_back((float)(z + v[2]));
                        nrm.push_back((float)FACE_N[f][0]);
                        nrm.push_back((float)FACE_N[f][1]);
                        nrm.push_back((float)FACE_N[f][2]);
                        col.push_back(r);
                        col.push_back(g);
                        col.push_back(bl);
                        col.push_back(255);
                    }
                }
            }

    int vc = (int)(vtx.size() / 3);
    if (vc == 0) return;
    Mesh m = {};
    m.vertexCount = vc;
    m.triangleCount = vc / 3;
    m.vertices = (float*)MemAlloc((unsigned int)(vtx.size() * sizeof(float)));
    m.normals = (float*)MemAlloc((unsigned int)(nrm.size() * sizeof(float)));
    m.texcoords = (float*)MemAlloc((unsigned int)(vc * 2 * sizeof(float)));
    m.colors = (unsigned char*)MemAlloc((unsigned int)col.size());
    memcpy(m.vertices, vtx.data(), vtx.size() * sizeof(float));
    memcpy(m.normals, nrm.data(), nrm.size() * sizeof(float));
    memset(m.texcoords, 0, (size_t)vc * 2 * sizeof(float));
    memcpy(m.colors, col.data(), col.size());
    UploadMesh(&m, false);
    c->mesh = m;
    c->hasMesh = true;
}

static void RebuildAt(int cx, int cz) {
    auto it = gChunks.find(CKey(cx, cz));
    if (it != gChunks.end()) BuildMesh(it->second);
}

static void SetBlock(int x, int y, int z, uint8_t id) {
    if (y < 1 || y >= CH) return;  // y = 0 is unbreakable bedrock
    int cx = x >> 4, cz = z >> 4;
    auto it = gChunks.find(CKey(cx, cz));
    if (it == gChunks.end()) return;
    Chunk* c = it->second;
    int lx = x & 15, lz = z & 15;
    if (c->b[Idx(lx, y, lz)] == id) return;
    c->b[Idx(lx, y, lz)] = id;
    gEdits[Pack(x, y, z)] = id;
    gNeedSave = true;
    gLastEdit = GetTime();
    BuildMesh(c);
    if (lx == 0) RebuildAt(cx - 1, cz);
    if (lx == CS - 1) RebuildAt(cx + 1, cz);
    if (lz == 0) RebuildAt(cx, cz - 1);
    if (lz == CS - 1) RebuildAt(cx, cz + 1);
}

// Load / mesh a few chunks per frame, nearest first, within a time budget.
static bool DoOneJob(int pcx, int pcz) {
    int bestD = INT_MAX, bx = 0, bz = 0;
    for (int dz = -VIEW; dz <= VIEW; dz++)
        for (int dx = -VIEW; dx <= VIEW; dx++) {
            int d = dx * dx + dz * dz;
            if (d > VIEW * VIEW + VIEW) continue;
            if (gChunks.count(CKey(pcx + dx, pcz + dz))) continue;
            if (d < bestD) { bestD = d; bx = pcx + dx; bz = pcz + dz; }
        }
    if (bestD != INT_MAX) {
        GenChunk(bx, bz);
        return true;
    }
    Chunk* best = nullptr;
    for (int dz = -VIEW; dz <= VIEW; dz++)
        for (int dx = -VIEW; dx <= VIEW; dx++) {
            int d = dx * dx + dz * dz;
            if (d > VIEW * VIEW + VIEW) continue;
            auto it = gChunks.find(CKey(pcx + dx, pcz + dz));
            if (it == gChunks.end() || !it->second->dirty) continue;
            if (d < bestD) { bestD = d; best = it->second; }
        }
    if (best) {
        BuildMesh(best);
        return true;
    }
    return false;
}

static void UnloadFar(int pcx, int pcz) {
    for (auto it = gChunks.begin(); it != gChunks.end();) {
        if (abs(it->second->cx - pcx) > KEEP || abs(it->second->cz - pcz) > KEEP) {
            FreeChunk(it->second);
            it = gChunks.erase(it);
        } else {
            ++it;
        }
    }
}

// ---------------------------------------------------------------- save / load
static std::string gSavePath;

static std::string DataDir() {
#ifdef __ANDROID__
    char name[256] = {0};
    FILE* f = fopen("/proc/self/cmdline", "r");  // process name = package name
    if (f) {
        size_t n = fread(name, 1, 255, f);
        (void)n;
        fclose(f);
    }
    std::string dir = std::string("/data/data/") + name + "/files";
    mkdir(dir.c_str(), 0771);
    return dir + "/";
#else
    return "";
#endif
}

static void SaveWorld() {
    std::ofstream f(gSavePath, std::ios::binary);
    if (!f) return;
    uint32_t magic = 0x4C505845u, count = (uint32_t)gEdits.size();
    f.write((const char*)&magic, 4);
    f.write((const char*)&gSeed, 8);
    f.write((const char*)&count, 4);
    for (auto& kv : gEdits) {
        f.write((const char*)&kv.first, 8);
        f.write((const char*)&kv.second, 1);
    }
    gNeedSave = false;
}

static void LoadWorld() {
    std::ifstream f(gSavePath, std::ios::binary);
    if (!f) return;
    uint32_t magic = 0, count = 0;
    uint64_t seed = 0;
    f.read((char*)&magic, 4);
    f.read((char*)&seed, 8);
    f.read((char*)&count, 4);
    if (!f || magic != 0x4C505845u || count > 50000000u) return;
    gSeed = seed;
    for (uint32_t i = 0; i < count; i++) {
        uint64_t k;
        uint8_t v;
        f.read((char*)&k, 8);
        f.read((char*)&v, 1);
        if (!f) break;
        gEdits[k] = v;
    }
}

// ---------------------------------------------------------------- player + physics
struct Player {
    Vector3 pos;
    Vector3 vel;
    float yaw, pitch;
    bool onGround;
};
static const float HW = 0.3f, HEIGHT = 1.8f, EYE = 1.6f;

static bool Collides(Vector3 p) {
    int x0 = (int)floorf(p.x - HW), x1 = (int)floorf(p.x + HW);
    int y0 = (int)floorf(p.y), y1 = (int)floorf(p.y + HEIGHT);
    int z0 = (int)floorf(p.z - HW), z1 = (int)floorf(p.z + HW);
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++)
                if (GetBlock(x, y, z) != B_AIR) return true;
    return false;
}

static bool CellHitsPlayer(int bx, int by, int bz, Vector3 p) {
    return !(p.x + HW <= bx || p.x - HW >= bx + 1 || p.y + HEIGHT <= by || p.y >= by + 1 ||
             p.z + HW <= bz || p.z - HW >= bz + 1);
}

static bool Raycast(Vector3 o, Vector3 d, int hit[3], int prev[3]) {
    int px = (int)floorf(o.x), py = (int)floorf(o.y), pz = (int)floorf(o.z);
    for (float t = 0.0f; t < 6.0f; t += 0.04f) {
        int bx = (int)floorf(o.x + d.x * t), by = (int)floorf(o.y + d.y * t), bz = (int)floorf(o.z + d.z * t);
        if (bx == px && by == py && bz == pz) continue;
        if (GetBlock(bx, by, bz) != B_AIR) {
            hit[0] = bx; hit[1] = by; hit[2] = bz;
            prev[0] = px; prev[1] = py; prev[2] = pz;
            return true;
        }
        px = bx; py = by; pz = bz;
    }
    return false;
}

// ---------------------------------------------------------------- touch controls
struct Btn {
    Vector2 c;
    float r;
    const char* label;
};
enum { R_NONE, R_STICK, R_LOOK, R_BTN };
struct Finger {
    int id, role, btn;
    Vector2 start, last;
};

static void Layout(int W, int H, Btn out[4]) {
    float u = (float)H;
    out[0] = {{W - 0.15f * u, 0.55f * u}, 0.085f * u, "DIG"};
    out[1] = {{W - 0.34f * u, 0.72f * u}, 0.085f * u, "PLACE"};
    out[2] = {{W - 0.13f * u, 0.82f * u}, 0.085f * u, "JUMP"};
    out[3] = {{W - 0.12f * u, 0.14f * u}, 0.070f * u, ""};
}

// ---------------------------------------------------------------- main
int main(void) {
    InitWindow(1280, 720, "EXPLOCRAFT");
    //rlSetClipPlanes(0.1, 400.0);
    SetTargetFPS(60);
    gMat = LoadMaterialDefault();

    gSavePath = DataDir() + "world.dat";
    LoadWorld();

    Player pl = {};
    pl.pos = {8.5f, (float)HeightAt(8, 8) + 2.0f, 8.5f};
    pl.yaw = 3.14159f;
    pl.pitch = -0.25f;

    std::vector<Finger> fingers;
    int sel = 0;
    float actCd = 0.0f;
    Vector2 stickCenter = {0, 0}, stickKnob = {0, 0};
    bool stickOn = false;

    Camera3D cam = {};
    cam.up = {0, 1, 0};
    cam.fovy = 70.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    while (!WindowShouldClose()) {
        float dt = std::min(GetFrameTime(), 0.05f);
        int W = GetScreenWidth(), H = GetScreenHeight();
        Btn btn[4];
        Layout(W, H, btn);

        // ---- touch input
        float mw = (float)GetMonitorWidth(0), mh = (float)GetMonitorHeight(0);
        float sx = (mw > 0) ? W / mw : 1.0f, sy = (mh > 0) ? H / mh : 1.0f;
        std::vector<Finger> next;
        Vector2 stick = {0, 0}, look = {0, 0};
        bool dig = false, place = false, jump = false, cycle = false;
        stickOn = false;
        int tc = GetTouchPointCount();
        for (int i = 0; i < tc; i++) {
            int id = GetTouchPointId(i);
            Vector2 p = GetTouchPosition(i);
            p.x *= sx;
            p.y *= sy;
            Finger f = {};
            bool isNew = true;
            for (auto& o : fingers)
                if (o.id == id) { f = o; isNew = false; break; }
            if (isNew) {
                f.id = id; f.start = p; f.last = p; f.role = R_NONE; f.btn = -1;
                for (int b = 0; b < 4; b++) {
                    float dx = p.x - btn[b].c.x, dy = p.y - btn[b].c.y;
                    if (sqrtf(dx * dx + dy * dy) <= btn[b].r * 1.25f) { f.role = R_BTN; f.btn = b; break; }
                }
                if (f.role == R_NONE) f.role = (p.x < W * 0.4f) ? R_STICK : R_LOOK;
            }
            if (f.role == R_STICK) {
                float R = H * 0.15f;
                float dx = (p.x - f.start.x) / R, dy = (p.y - f.start.y) / R;
                float len = sqrtf(dx * dx + dy * dy);
                if (len > 1.0f) { dx /= len; dy /= len; }
                stick = {dx, dy};
                stickOn = true;
                stickCenter = f.start;
                stickKnob = {f.start.x + dx * R, f.start.y + dy * R};
            } else if (f.role == R_LOOK) {
                look.x += p.x - f.last.x;
                look.y += p.y - f.last.y;
                f.last = p;
            } else if (f.role == R_BTN) {
                if (f.btn == 0) dig = true;
                if (f.btn == 1) place = true;
                if (f.btn == 2) jump = true;
                if (f.btn == 3 && isNew) cycle = true;
            }
            next.push_back(f);
        }
        fingers = next;

        if (cycle) sel = (sel + 1) % 4;
        pl.yaw -= look.x * 0.004f;
        pl.pitch = Clamp(pl.pitch - look.y * 0.004f, -1.5f, 1.5f);

        // ---- movement
        float sp = 5.0f;
        Vector3 fwd = {sinf(pl.yaw), 0, cosf(pl.yaw)}, right = {-cosf(pl.yaw), 0, sinf(pl.yaw)};
        float fw = -stick.y, sd = stick.x;
        float mx = (fwd.x * fw + right.x * sd) * sp * dt;
        float mz = (fwd.z * fw + right.z * sd) * sp * dt;
        Vector3 np = pl.pos;
        np.x += mx;
        if (!Collides(np)) pl.pos.x = np.x;
        np = pl.pos;
        np.z += mz;
        if (!Collides(np)) pl.pos.z = np.z;
        pl.vel.y = std::max(pl.vel.y - 25.0f * dt, -40.0f);
        np = pl.pos;
        np.y += pl.vel.y * dt;
        if (Collides(np)) {
            if (pl.vel.y < 0) pl.onGround = true;
            pl.vel.y = 0;
        } else {
            pl.pos.y = np.y;
            pl.onGround = false;
        }
        if (jump && pl.onGround) { pl.vel.y = 8.5f; pl.onGround = false; }
        if (pl.pos.y < -10) pl.pos.y = (float)HeightAt(8, 8) + 2.0f;

        // ---- camera + target block
        Vector3 dir = {sinf(pl.yaw) * cosf(pl.pitch), sinf(pl.pitch), cosf(pl.yaw) * cosf(pl.pitch)};
        Vector3 eye = {pl.pos.x, pl.pos.y + EYE, pl.pos.z};
        cam.position = eye;
        cam.target = {eye.x + dir.x, eye.y + dir.y, eye.z + dir.z};
        int hit[3], prev[3];
        bool has = Raycast(eye, dir, hit, prev);

        // ---- dig / place (repeats while the button is held)
        actCd -= dt;
        if (!dig && !place) actCd = 0.0f;
        if ((dig || place) && actCd <= 0.0f && has) {
            if (dig && GetBlock(hit[0], hit[1], hit[2]) != B_BEDROCK) {
                SetBlock(hit[0], hit[1], hit[2], B_AIR);
            } else if (place && !CellHitsPlayer(prev[0], prev[1], prev[2], pl.pos)) {
                SetBlock(prev[0], prev[1], prev[2], PLACEABLE[sel]);
            }
            actCd = 0.25f;
        }

        // ---- world streaming + autosave
        int pcx = (int)floorf(pl.pos.x) >> 4, pcz = (int)floorf(pl.pos.z) >> 4;
        double t0 = GetTime();
        while (GetTime() - t0 < 0.006) {
            if (!DoOneJob(pcx, pcz)) break;
        }
        UnloadFar(pcx, pcz);
        if (gNeedSave && GetTime() - gLastEdit > 2.0) SaveWorld();

        // ---- draw
        BeginDrawing();
        ClearBackground({135, 190, 235, 255});
        BeginMode3D(cam);
        for (auto& kv : gChunks) {
            Chunk* c = kv.second;
            if (!c->hasMesh) continue;
            if (abs(c->cx - pcx) > VIEW || abs(c->cz - pcz) > VIEW) continue;
            DrawMesh(c->mesh, gMat, MatrixTranslate((float)(c->cx * CS), 0.0f, (float)(c->cz * CS)));
        }
        if (has) DrawCubeWires({hit[0] + 0.5f, hit[1] + 0.5f, hit[2] + 0.5f}, 1.004f, 1.004f, 1.004f, BLACK);
        EndMode3D();

        // crosshair
        DrawLine(W / 2 - 10, H / 2, W / 2 + 10, H / 2, WHITE);
        DrawLine(W / 2, H / 2 - 10, W / 2, H / 2 + 10, WHITE);

        // stick
        float R = H * 0.15f;
        if (stickOn) {
            DrawCircleV(stickCenter, R, Fade(WHITE, 0.12f));
            DrawCircleV(stickKnob, R * 0.4f, Fade(WHITE, 0.35f));
        } else {
            DrawCircleV({W * 0.13f, H * 0.72f}, R, Fade(WHITE, 0.08f));
        }

        // buttons
        int fs = std::max(14, H / 28);
        for (int b = 0; b < 4; b++) {
            DrawCircleV(btn[b].c, btn[b].r, Fade(WHITE, 0.18f));
            if (b == 3) {
                DrawCircleV(btn[b].c, btn[b].r * 0.6f, PLACEABLE[sel] ? BLOCK_COL[PLACEABLE[sel]] : WHITE);
            } else {
                int tw = MeasureText(btn[b].label, fs);
                DrawText(btn[b].label, (int)(btn[b].c.x - tw / 2), (int)(btn[b].c.y - fs / 2), fs, WHITE);
            }
        }
        DrawText(BLOCK_NAME[PLACEABLE[sel]], (int)(btn[3].c.x - btn[3].r), (int)(btn[3].c.y + btn[3].r + 4), fs, WHITE);

        DrawText(TextFormat("FPS %d   seed %llu   edits %d   chunks %d", GetFPS(),
                            (unsigned long long)gSeed, (int)gEdits.size(), (int)gChunks.size()),
                 10, 10, fs, WHITE);
        EndDrawing();
    }

    if (gNeedSave) SaveWorld();
    CloseWindow();
    return 0;
}
