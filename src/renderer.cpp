// 1 フレームの流れ (左右は同時に実行)
//
//   マスター SH-2                         スレーブ SH-2
//   -----------------------------------   ---------------------------
//   物理演算 (main.cpp)                   空と床
//   座標変換、並べ替え、多角形の登録      (上の続き、または待機)
//   影と立方体 (上側の行)                 影と立方体 (下側の行)
#include "renderer.hpp"
#include "hardware.hpp"

namespace {

// パレットの割り当て。影は「描いてある色 | 8」で付ける。床だけが変化し、
// 空や台の側面は初めからビット 3 が立っているので、はみ出しても影が付かない
constexpr int kSkyColor = 0x08;  // 0x08-0x0f, 0x18-0x1f
constexpr int kFloorColor = 0x20, kShadowBit = 0x08, kSideColor = 0x2a, kFrameColor = 0x2c;
constexpr int kCubeColor = 0x40, kCubeShades = 16;  // 8 色 x 16 階調
constexpr uint8_t kShadow = 0;                      // 塗り色の代わりに使う「影」の印

constexpr fx kFocal = FX(275);
constexpr fx kNear = FX(1);
constexpr fx kSideHeight = FX(0.45);
constexpr Vec3 kLight = {FX(-0.36), FX(0.84), FX(-0.40)};       // 光源への向き
constexpr fx kShadowX = FX(0.36 / 0.84), kShadowZ = FX(0.40 / 0.84);  // 高さ 1 あたりの影のずれ

struct Point { int16_t x, y; };  // 画面座標。1/16 ピクセル単位
struct Polygon {
    uint8_t count, color;
    Point point[8];
};

constexpr int kMaxPolygons = kMaxBodies * 7;
Polygon polygons[kMaxPolygons];
int polygonCount;
int split = (kViewTop + kViewBottom) / 2;  // この行より上をマスター、以下をスレーブが描く
Camera view;
Vec3 viewOffset;

// ---- 投影 ------------------------------------------------------------------

Vec3 toCamera(const Vec3& p) {
    return Vec3{dot(view.right, p), dot(view.up, p), dot(view.forward, p)} + viewOffset;
}

bool project(const Vec3& p, Point& out) {
    if (p.z < kNear) return false;
    const fx scale = divide(kFocal, p.z);
    const int x = (kScreenWidth / 2 << 4) + (mul(p.x, scale) >> 12);
    const int y = ((kViewTop + kViewBottom) / 2 << 4) - (mul(p.y, scale) >> 12);
    if (x < -0x7000 || x > 0x7000 || y < -0x7000 || y > 0x7000) return false;
    out = {static_cast<int16_t>(x), static_cast<int16_t>(y)};
    return true;
}

// ---- 塗りつぶし ------------------------------------------------------------

void fillSpan(int x, int y, int count, uint8_t color) {
    volatile uint8_t* p = backBuffer(x, y);
    while (count > 0 && (reinterpret_cast<uint32_t>(p) & 3)) { *p++ = color; --count; }
    auto* q = reinterpret_cast<volatile uint32_t*>(p);
    const uint32_t color4 = color * 0x01010101u;
    for (; count >= 16; count -= 16, q += 4) {
        q[0] = color4;
        q[1] = color4;
        q[2] = color4;
        q[3] = color4;
    }
    for (; count >= 4; count -= 4) *q++ = color4;
    p = reinterpret_cast<volatile uint8_t*>(q);
    while (count-- > 0) *p++ = color;
}

void shadeSpan(int x, int y, int count) {
    volatile uint8_t* p = backBuffer(x, y);
    while (count > 0 && (reinterpret_cast<uint32_t>(p) & 3)) { *p = *p | kShadowBit; ++p; --count; }
    auto* q = reinterpret_cast<volatile uint32_t*>(p);
    for (; count >= 4; count -= 4, ++q) *q = *q | kShadowBit * 0x01010101u;
    p = reinterpret_cast<volatile uint8_t*>(q);
    for (; count > 0; --count, ++p) *p = *p | kShadowBit;
}

// 凸多角形 (画面上で時計回り)。中心が内側に入るピクセルだけを塗るので、隣との隙間も重なりも生じない
void fillPolygon(const Point* point, int count, uint8_t color, int top, int bottom) {
    int first = 0x7fff, last = -0x7fff;
    for (int i = 0; i < count; ++i) {
        if (point[i].y < first) first = point[i].y;
        if (point[i].y > last) last = point[i].y;
    }
    first = (first + 7) >> 4;
    last = (last + 7) >> 4;
    if (first < top) first = top;
    if (last > bottom) last = bottom;
    if (first >= last) return;

    int16_t left[kScreenHeight], right[kScreenHeight];
    for (int y = first; y < last; ++y) left[y] = right[y] = 0;
    for (int i = 0; i < count; ++i) {
        const Point &a = point[i], &b = point[i + 1 == count ? 0 : i + 1];
        if (a.y == b.y) continue;
        const bool down = b.y > a.y;  // 時計回りなら、下る辺が右側
        const Point &from = down ? a : b, &to = down ? b : a;
        int y = (from.y + 7) >> 4, end = (to.y + 7) >> 4;
        if (y < first) y = first;
        if (end > last) end = last;
        if (y >= end) continue;
        const fx slope = divide(to.x - from.x, to.y - from.y);
        fx x = (from.x << 12) + static_cast<fx>((static_cast<int64_t>(slope) * (y * 16 + 8 - from.y)) >> 4) + 0x7fff;
        int16_t* side = down ? right : left;
        for (; y < end; ++y, x += slope) side[y] = static_cast<int16_t>(x >> 16);
    }
    for (int y = first; y < last; ++y) {
        const int x0 = left[y] < 0 ? 0 : left[y], x1 = right[y] > kScreenWidth ? kScreenWidth : right[y];
        if (x0 >= x1) continue;
        if (color == kShadow) shadeSpan(x0, y, x1 - x0);
        else fillSpan(x0, y, x1 - x0, color);
    }
}

// ---- 空と床 (スレーブ) -----------------------------------------------------

void fillView(const Point* point, int count, uint8_t color) { fillPolygon(point, count, color, kViewTop, kViewBottom); }

void drawLine(Point a, Point b, uint8_t color) {
    const int dx = b.x - a.x, dy = b.y - a.y;
    if ((dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy)) {  // 太さ 1 ピクセルの平行四辺形
        if (dx < 0) { const Point t = a; a = b; b = t; }
        const Point p[4] = {a, b, {b.x, static_cast<int16_t>(b.y + 16)}, {a.x, static_cast<int16_t>(a.y + 16)}};
        fillView(p, 4, color);
    } else {
        if (dy < 0) { const Point t = a; a = b; b = t; }
        const Point p[4] = {a, {static_cast<int16_t>(a.x + 16), a.y}, {static_cast<int16_t>(b.x + 16), b.y}, b};
        fillView(p, 4, color);
    }
}

void drawBackground() {
    for (int y = kViewTop; y < kViewBottom; ++y) {
        int band = (y - kViewTop) >> 3;
        if (band > 15) band = 15;
        fillSpan(0, y, kScreenWidth, static_cast<uint8_t>(kSkyColor | (band & 7) | (band & 8) << 1));
    }

    constexpr int n = kArenaHalf * 2;
    constexpr fx half = FX(kArenaHalf);
    static Point grid[n + 1][n + 1];
    for (int z = 0; z <= n; ++z)
        for (int x = 0; x <= n; ++x)
            if (!project(toCamera({(x << 16) - half, 0, (z << 16) - half}), grid[z][x])) return;

    // 台の四隅 (上から見て時計回り)。各辺について、手前なら側面、奥なら壁の枠を描く
    const Point corner[4] = {grid[0][0], grid[n][0], grid[n][n], grid[0][n]};
    const Vec3 position[4] = {{-half, 0, -half}, {-half, 0, half}, {half, 0, half}, {half, 0, -half}};
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) & 3;
        const int axis = (i & 1) ? 2 : 0;
        const bool front = position[i][axis] < 0 ? view.eye[axis] < -half : view.eye[axis] > half;
        Point a, b;
        if (front) {
            if (!project(toCamera(position[i] - Vec3{0, kSideHeight, 0}), a) ||
                !project(toCamera(position[j] - Vec3{0, kSideHeight, 0}), b)) continue;
            // 手前の辺は、外から見ると j が左、i が右に来る
            const Point p[4] = {corner[j], corner[i], a, b};
            fillView(p, 4, static_cast<uint8_t>(kSideColor + (i & 1)));
        } else {
            if (!project(toCamera(position[i] + Vec3{0, FX(2.5), 0}), a) ||
                !project(toCamera(position[j] + Vec3{0, FX(2.5), 0}), b)) continue;
            drawLine(a, b, kFrameColor);
            drawLine(corner[i], a, kFrameColor);
            drawLine(corner[j], b, kFrameColor);
        }
    }
    fillView(corner, 4, kFloorColor);
    for (int z = 0; z < n; ++z)
        for (int x = z & 1; x < n; x += 2) {
            const Point p[4] = {grid[z][x], grid[z + 1][x], grid[z + 1][x + 1], grid[z][x + 1]};
            fillView(p, 4, kFloorColor + 1);
        }
}

// ---- 影 --------------------------------------------------------------------

void addShadow(const Body& body) {
    // 8 頂点を光の向きに床へ落とし、その凸包を塗る
    const Vec3 x = body.axis[0] * body.halfSize, y = body.axis[1] * body.halfSize, z = body.axis[2] * body.halfSize;
    Point p[8];
    for (int i = 0; i < 8; ++i) {
        Vec3 v = (i & 1) ? body.position + x : body.position - x;
        if (i & 2) v += y; else v -= y;
        if (i & 4) v += z; else v -= z;
        const fx height = v.y > 0 ? v.y : 0;
        if (!project(toCamera({v.x + mul(height, kShadowX), 0, v.z + mul(height, kShadowZ)}), p[i])) return;
    }
    // ギフト包装法。y が下向きの画面では、外積が正なら時計回り
    int start = 0;
    for (int i = 1; i < 8; ++i)
        if (p[i].x < p[start].x || (p[i].x == p[start].x && p[i].y < p[start].y)) start = i;
    Polygon& out = polygons[polygonCount];
    out.count = 0;
    out.color = kShadow;
    int now = start;
    do {
        out.point[out.count++] = p[now];
        int next = -1;
        for (int i = 0; i < 8; ++i) {
            if (p[i].x == p[now].x && p[i].y == p[now].y) continue;
            if (next < 0) { next = i; continue; }
            const int ax = p[next].x - p[now].x, ay = p[next].y - p[now].y;
            const int bx = p[i].x - p[now].x, by = p[i].y - p[now].y;
            const int turn = ax * by - ay * bx;
            if (turn < 0 || (turn == 0 && bx * bx + by * by > ax * ax + ay * ay)) next = i;
        }
        if (next < 0) return;
        now = next;
    } while (out.count < 8 && (p[now].x != p[start].x || p[now].y != p[start].y));
    ++polygonCount;
}

// ---- 立方体 ----------------------------------------------------------------

struct Bounds { int left, right, top, bottom; };

void addCube(const Body& body, const Vec3& center) {
    constexpr fx inset = FX(0.86);  // 面の縁取りの内側の大きさ
    const fx h = body.halfSize;
    Vec3 axis[3];
    for (int i = 0; i < 3; ++i)
        axis[i] = Vec3{dot(view.right, body.axis[i]), dot(view.up, body.axis[i]), dot(view.forward, body.axis[i])} * h;
    for (int i = 0; i < 6; ++i) {
        const int a = i >> 1, b = a == 2 ? 0 : a + 1, c = a == 0 ? 2 : a - 1;
        const Vec3 normal = (i & 1) ? -axis[a] : axis[a];
        const Vec3 middle = center + normal;
        if (dot(middle, normal) >= 0) continue;  // 裏向き
        const Vec3 u = (i & 1) ? -axis[b] : axis[b], v = axis[c];

        fx light = dot(body.axis[a], kLight);
        if (i & 1) light = -light;
        light = FX(0.30) + (light > 0 ? mul(light, FX(0.45)) : light >> 3) + (body.flash >> 1);
        int shade = clamp(light, 0, FX(0.99)) * kCubeShades >> 16;
        const int base = kCubeColor + body.color * kCubeShades;
        const Vec3 iu = u * inset, iv = v * inset;
        Polygon &edge = polygons[polygonCount], &face = polygons[polygonCount + 1];
        edge.count = face.count = 4;
        edge.color = static_cast<uint8_t>(base + shade / 2);
        face.color = static_cast<uint8_t>(base + shade);
        const bool visible = project(middle - u - v, edge.point[0]) && project(middle + u - v, edge.point[1]) &&
                             project(middle + u + v, edge.point[2]) && project(middle - u + v, edge.point[3]) &&
                             project(middle - iu - iv, face.point[0]) && project(middle + iu - iv, face.point[1]) &&
                             project(middle + iu + iv, face.point[2]) && project(middle - iu + iv, face.point[3]);
        if (visible) polygonCount += 2;
    }
}

// a のどれかの面を延長した平面が 2 つを分けていれば、視点と同じ側にある方が手前
// 戻り値: 1 = a が手前、-1 = b が手前、0 = 分からない
int compareByFaces(const Body& a, const Body& b) {
    const Vec3 toB = b.position - a.position, toEye = view.eye - a.position;
    for (int i = 0; i < 3; ++i) {
        const Vec3& n = a.axis[i];
        const fx reach = mul(b.halfSize, magnitude(dot(n, b.axis[0])) + magnitude(dot(n, b.axis[1])) +
                                             magnitude(dot(n, b.axis[2])));
        fx distance = dot(toB, n), eye = dot(toEye, n);
        if (distance < 0) { distance = -distance; eye = -eye; }
        if (distance - reach < a.halfSize - FX(0.04)) continue;  // わずかなめり込みは許す
        return eye > a.halfSize ? -1 : 1;
    }
    return 0;
}

// Z バッファーがないので、奥の立方体から順に登録する (ペインター法)
void addCubes(const World& world) {
    Vec3 center[kMaxBodies];
    Bounds bounds[kMaxBodies];
    unsigned behind[kMaxBodies] = {};  // behind[i]: i より先に描く立方体のビット集合
    unsigned remaining = 0;
    for (int i = 0; i < world.count; ++i) {
        const Body& body = world.bodies[i];
        center[i] = toCamera(body.position);
        Point p;
        if (!project(center[i], p)) continue;
        remaining |= 1u << i;
        const int radius = mul(mul(body.halfSize, FX(1.9)), divide(kFocal, center[i].z)) >> 12;
        bounds[i] = {p.x - radius, p.x + radius, p.y - radius, p.y + radius};
    }
    for (int i = 0; i < world.count; ++i)
        for (int j = i + 1; j < world.count; ++j) {
            if (!(remaining >> i & 1) || !(remaining >> j & 1)) continue;
            const Bounds &a = bounds[i], &b = bounds[j];
            if (a.left > b.right || b.left > a.right || a.top > b.bottom || b.top > a.bottom) continue;
            int order = compareByFaces(world.bodies[i], world.bodies[j]);
            if (order == 0) order = -compareByFaces(world.bodies[j], world.bodies[i]);
            if (order == 0) order = center[i].z < center[j].z ? 1 : -1;
            if (order > 0) behind[i] |= 1u << j; else behind[j] |= 1u << i;
        }
    while (remaining) {
        // 奥に何も残っていないものを選ぶ。順序が循環していたら、いちばん遠いもので妥協する
        int pick = -1, farthest = -1;
        for (int i = 0; i < world.count; ++i) {
            if (!(remaining >> i & 1)) continue;
            if (farthest < 0 || center[i].z > center[farthest].z) farthest = i;
            if (!(behind[i] & remaining)) pick = i;
        }
        if (pick < 0) pick = farthest;
        remaining &= ~(1u << pick);
        addCube(world.bodies[pick], center[pick]);
    }
}

void rasterize(int top, int bottom) {
    for (int i = 0; i < polygonCount; ++i) fillPolygon(polygons[i].point, polygons[i].count, polygons[i].color, top, bottom);
}

// ---- マスター / スレーブの分担 ---------------------------------------------

enum Job : uint16_t { kBackgroundJob = 1, kRasterJob };
uint16_t lastCommand;

void startSlave(Job job) {
    // 上位バイトを毎回変え、同じ仕事が続いても新しい指示だと分かるようにする
    lastCommand = static_cast<uint16_t>(((lastCommand + 0x100) & 0xff00) | job);
    reg16(kCommand) = lastCommand;
}
bool slaveFinished() { return readComm(kCompleted) == lastCommand; }

}  // namespace

extern "C" void slave_main() {
    uint16_t done = 0;
    reg16(kCompleted) = done;
    for (;;) {
        const uint16_t command = readComm(kCommand);
        if (command == done) continue;
        purgeCache();
        if ((command & 0xff) == kBackgroundJob) drawBackground();
        else rasterize(split, kViewBottom);
        done = command;
        reg16(kCompleted) = done;
    }
}

void Camera::look(uint16_t yaw, uint16_t pitch, fx distance) {
    const fx sy = sine(yaw), cy = cosine(yaw), sp = sine(pitch), cp = cosine(pitch);
    right = {cy, 0, -sy};
    forward = {mul(sy, cp), -sp, mul(cy, cp)};
    up = {mul(sy, sp), cp, mul(cy, sp)};
    eye = Vec3{0, FX(1.05), 0} - forward * distance;
}

void initPalette() {
    const auto set = [](int index, uint16_t color) { reg16(kPalette + index * 2) = color; };
    for (int i = 0; i < 256; ++i) set(i, 0);
    for (int i = 0; i < 16; ++i) set(kSkyColor | (i & 7) | (i & 8) << 1, rgb555(1 + i / 3, 2 + i * 2 / 3, 7 + i));
    set(kFloorColor, rgb555(24, 25, 26));
    set(kFloorColor + 1, rgb555(14, 17, 21));
    set(kFloorColor | kShadowBit, rgb555(11, 12, 14));
    set((kFloorColor + 1) | kShadowBit, rgb555(6, 8, 11));
    set(kSideColor, rgb555(8, 9, 13));
    set(kSideColor + 1, rgb555(5, 6, 10));
    set(kFrameColor, rgb555(12, 20, 28));
    static constexpr uint8_t hues[8][3] = {{31, 7, 6},  {31, 17, 3}, {30, 27, 4}, {9, 27, 8},
                                           {4, 25, 24}, {8, 14, 31}, {20, 9, 31}, {31, 10, 21}};
    for (int hue = 0; hue < 8; ++hue)
        for (int i = 0; i < kCubeShades; ++i) {
            // 0 - 11 は暗い色から本来の色まで、12 - 15 は白に近づける
            int c[3];
            for (int k = 0; k < 3; ++k) {
                const int full = hues[hue][k];
                c[k] = i < 12 ? full * (i + 2) / 13 : full + (31 - full) * (i - 11) / 5;
            }
            set(kCubeColor + hue * kCubeShades + i, rgb555(c[0], c[1], c[2]));
        }
    set(kHudBack, rgb555(1, 1, 4));
    set(kWhite, rgb555(30, 30, 30));
    set(kLabel, rgb555(12, 20, 28));
    set(kValue, rgb555(31, 25, 8));
}

void beginFrame(const Camera& camera) {
    view = camera;
    viewOffset = {-dot(view.right, view.eye), -dot(view.up, view.eye), -dot(view.forward, view.eye)};
    startSlave(kBackgroundJob);
}

void drawWorld(const World& world) {
    polygonCount = 0;
    for (int i = 0; i < world.count; ++i) addShadow(world.bodies[i]);
    addCubes(world);
    while (!slaveFinished()) {}

    startSlave(kRasterJob);
    rasterize(kViewTop, split);
    // 先に終わった側の担当行を次のフレームで増やし、負荷を釣り合わせる
    const int adjust = slaveFinished() ? -2 : 2;
    while (!slaveFinished()) {}
    split += adjust;
    if (split < kViewTop + 16) split = kViewTop + 16;
    if (split > kViewBottom - 16) split = kViewBottom - 16;
}
