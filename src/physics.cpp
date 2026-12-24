// 1 ステップの流れ
//   重力 -> 衝突判定 (SAT) と接触点の生成 -> インパルスの反復計算 -> 位置の更新 -> めり込みの解消
#include "physics.hpp"

namespace {

constexpr int kStepsPerSecond = 60;
constexpr int kIterations = 5;
constexpr int kMaxManifolds = 40;
constexpr int kMaxContacts = 4;
constexpr int kPlanes = 5;
constexpr fx kOne = 1 << 16;
constexpr fx kDt = kOne / kStepsPerSecond;
// 触れる少し前から接触点を作っておくと、わずかな揺れで接触が途切れず積み重ねが安定する
constexpr fx kMargin = kOne / 64;
constexpr fx kMaxMargin = kOne / 4;
constexpr fx kSlop = kOne / 128;                // 許容するめり込み
constexpr fx kBounceSpeed = kOne * 7 / 10;      // これより遅い衝突は跳ねさせない (静止時の震え防止)
constexpr fx kHitSpeed = kOne * 3 / 2;          // これより速い衝突を光らせる
constexpr fx kMaxSpeed = 18 * kOne, kMaxSpin = 12 * kOne;
constexpr int kSleepSteps = 30;

// 拘束 1 行。j は「その向きの相対速度」を取り出す係数で、dotN<6>(j, 速度) で求まる
struct Row {
    Motion ja, jb;
    fx mass, impulse;
};
struct Contact {
    Vec3 position;
    fx depth, target;  // target: 目標とする離反速度
    Row normal, tangent[2];
};
struct Manifold {
    int a, b;     // a < 0 なら床か壁
    Vec3 normal;  // a から b へ
    int count;
    Contact contact[kMaxContacts];
};

Manifold buffers[2][kMaxManifolds];
Manifold *current = buffers[0], *previous = buffers[1];
int currentCount, previousCount;

struct Plane { int axis, sign; fx offset; };  // sign * p[axis] + offset >= 0 が内側
constexpr Plane planes[kPlanes] = {{1, 1, 0},
                                   {0, 1, kArenaHalf * kOne},
                                   {0, -1, kArenaHalf * kOne},
                                   {2, 1, kArenaHalf * kOne},
                                   {2, -1, kArenaHalf * kOne}};

// ---- 衝突判定 --------------------------------------------------------------

// 接触点を作り始める隙間。速く近づく組ほど広げて先読みし、1 ステップで深くめり込むのを防ぐ
fx margin;
void setMargin(const Vec3& v) {
    margin = kMargin + mul(magnitude(v.x) + magnitude(v.y) + magnitude(v.z), kDt);
    if (margin > kMaxMargin) margin = kMaxMargin;
}

bool collidePlane(const Body& body, const Plane& plane, Manifold& out) {
    const fx distance = (plane.sign > 0 ? body.position[plane.axis] : -body.position[plane.axis]) + plane.offset;
    const fx h = body.halfSize;
    const fx radius = mul(h, magnitude(body.axis[0][plane.axis]) + magnitude(body.axis[1][plane.axis]) +
                                 magnitude(body.axis[2][plane.axis]));
    if (distance > radius + margin) return false;

    out.normal = {0, 0, 0};
    out.normal[plane.axis] = plane.sign * kOne;
    out.count = 0;
    const Vec3 x = body.axis[0] * h, y = body.axis[1] * h, z = body.axis[2] * h;
    for (int i = 0; i < 8; ++i) {
        Vec3 r = (i & 1) ? x : -x;
        if (i & 2) r += y; else r -= y;
        if (i & 4) r += z; else r -= z;
        const fx depth = -(distance + (plane.sign > 0 ? r[plane.axis] : -r[plane.axis]));
        if (depth < -margin) continue;
        int slot = out.count;
        if (slot == kMaxContacts) {  // 深いものを優先して 4 点残す
            slot = 0;
            for (int k = 1; k < kMaxContacts; ++k)
                if (out.contact[k].depth < out.contact[slot].depth) slot = k;
            if (out.contact[slot].depth >= depth) continue;
        } else {
            ++out.count;
        }
        out.contact[slot].position = body.position + r;
        out.contact[slot].depth = depth;
    }
    return out.count > 0;
}

// p[axis] * sign <= limit の側だけを残す (Sutherland-Hodgman)
int clipPolygon(const Vec3* in, int count, Vec3* out, int axis, int sign, fx limit) {
    int result = 0;
    for (int i = 0; i < count; ++i) {
        const Vec3 &p = in[i], &q = in[i + 1 == count ? 0 : i + 1];
        const fx dp = (sign > 0 ? p[axis] : -p[axis]) - limit;
        const fx dq = (sign > 0 ? q[axis] : -q[axis]) - limit;
        if (dp <= 0) out[result++] = p;
        if ((dp < 0 && dq > 0) || (dp > 0 && dq < 0)) out[result++] = p + (q - p) * divide(dp, dp - dq);
    }
    return result;
}

// 面と面 (または辺、頂点) の接触。相手の面を基準面の枠で切り取る。計算は ref のローカル座標で行う
// r[i][j] = dot(ref の軸 i, inc の軸 j)、t = ref から見た inc の中心、sign = 基準面の向き
void faceContacts(const Body& ref, const Body& inc, const fx (&r)[3][3], const Vec3& t, int axis, int sign,
                  Manifold& out) {
    int face = 0;
    for (int j = 1; j < 3; ++j)
        if (magnitude(r[axis][j]) > magnitude(r[axis][face])) face = j;
    const fx h = inc.halfSize;
    const bool facing = (r[axis][face] > 0) == (sign > 0);
    const int ju = face == 2 ? 0 : face + 1, jv = face == 0 ? 2 : face - 1;
    Vec3 center, u, v;
    for (int i = 0; i < 3; ++i) {
        const fx offset = mul(h, r[i][face]);
        center[i] = facing ? t[i] - offset : t[i] + offset;
        u[i] = mul(h, r[i][ju]);
        v[i] = mul(h, r[i][jv]);
    }
    // 四角形を 4 本の線で切ると最大 8 頂点
    Vec3 p[10] = {center - u - v, center + u - v, center + u + v, center - u + v}, q[10];
    const int iu = axis == 2 ? 0 : axis + 1, iv = axis == 0 ? 2 : axis - 1;
    int count = clipPolygon(p, 4, q, iu, 1, ref.halfSize);
    count = clipPolygon(q, count, p, iu, -1, ref.halfSize);
    count = clipPolygon(p, count, q, iv, 1, ref.halfSize);
    count = clipPolygon(q, count, p, iv, -1, ref.halfSize);

    // 基準面に届く点だけを残す
    int kept = 0;
    for (int i = 0; i < count; ++i)
        if (ref.halfSize - sign * p[i][axis] >= -margin) p[kept++] = p[i];

    // 5 点以上あれば、斜め 4 方向の端の点に絞る
    int chosen[4] = {0, 1, 2, 3};
    int total = kept;
    if (kept > 4) {
        total = 0;
        for (int k = 0; k < 4; ++k) {
            int best = 0;
            fx bestScore = -0x7fffffff;
            for (int i = 0; i < kept; ++i) {
                const fx score = ((k & 1) ? p[i][iu] : -p[i][iu]) + ((k & 2) ? p[i][iv] : -p[i][iv]);
                if (score > bestScore) { bestScore = score; best = i; }
            }
            bool used = false;
            for (int i = 0; i < total; ++i) used |= chosen[i] == best;
            if (!used) chosen[total++] = best;
        }
    }
    for (int k = 0; k < total; ++k) {
        Vec3 local = p[chosen[k]];
        const fx depth = ref.halfSize - sign * local[axis];
        local[axis] += sign * (depth >> 1);  // 2 つの面の中間を接触点にする
        Contact& c = out.contact[out.count++];
        c.depth = depth;
        c.position = ref.position + ref.axis[0] * local.x + ref.axis[1] * local.y + ref.axis[2] * local.z;
    }
}

// 立方体の辺のうち、dir の向きに最も突き出たもの (軸 axis に平行) の中点
Vec3 supportEdge(const Body& body, int axis, const Vec3& dir) {
    Vec3 p = body.position;
    for (int i = 0; i < 3; ++i) {
        if (i == axis) continue;
        const Vec3 e = body.axis[i] * body.halfSize;
        if (dot(e, dir) > 0) p += e; else p -= e;
    }
    return p;
}

// 分離軸定理 (SAT)。面の法線 6 本と辺の外積 9 本のどれかで離れていれば当たっていない
bool collideCubes(const Body& a, const Body& b, Manifold& out) {
    const Vec3 d = b.position - a.position;
    const fx ha = a.halfSize, hb = b.halfSize;
    fx r[3][3], abs[3][3];
    Vec3 ta, tb;
    out.count = 0;

    fx depthA = 0x7fffffff, depthB = 0x7fffffff;
    int axisA = 0, axisB = 0;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r[i][j] = dot(a.axis[i], b.axis[j]);
            abs[i][j] = magnitude(r[i][j]);
        }
        ta[i] = dot(d, a.axis[i]);
        const fx depth = ha + mul(hb, abs[i][0] + abs[i][1] + abs[i][2]) - magnitude(ta[i]);
        if (depth < -margin) return false;
        if (depth < depthA) { depthA = depth; axisA = i; }
    }
    for (int j = 0; j < 3; ++j) {
        tb[j] = dot(d, b.axis[j]);
        const fx depth = hb + mul(ha, abs[0][j] + abs[1][j] + abs[2][j]) - magnitude(tb[j]);
        if (depth < -margin) return false;
        if (depth < depthB) { depthB = depth; axisB = j; }
    }

    fx depthE = 0x7fffffff, lengthE = kOne;
    int edgeA = 0, edgeB = 0;
    for (int i = 0; i < 3; ++i) {
        const int i1 = i == 2 ? 0 : i + 1, i2 = i == 0 ? 2 : i - 1;
        for (int j = 0; j < 3; ++j) {
            const fx square = kOne - mul(r[i][j], r[i][j]);  // 外積の長さの 2 乗
            if (square < kOne / 100) continue;                // ほぼ平行。面の法線で判定済み
            const int j1 = j == 2 ? 0 : j + 1, j2 = j == 0 ? 2 : j - 1;
            const fx distance = magnitude(mul(ta[i2], r[i1][j]) - mul(ta[i1], r[i2][j]));
            const fx reach = mul(ha, abs[i1][j] + abs[i2][j]) + mul(hb, abs[i][j1] + abs[i][j2]);
            if (reach - distance < -margin) return false;
            const fx length = squareRoot(square);
            const fx depth = divide(reach - distance, length);
            if (depth < -margin) return false;
            if (depth < depthE) { depthE = depth; lengthE = length; edgeA = i; edgeB = j; }
        }
    }

    // 最もめり込みの浅い軸を選ぶ。接触点が多く安定する面を少し優先する
    const fx face = depthA < depthB ? depthA : depthB;
    if (depthE < mul(face, FX(0.95)) - FX(0.004)) {
        // 辺と辺: 2 直線の最近接点の中間を接触点にする
        Vec3 n = cross(a.axis[edgeA], b.axis[edgeB]) * divide(kOne, lengthE);
        if (dot(n, d) < 0) n = -n;
        const Vec3 pa = supportEdge(a, edgeA, n), pb = supportEdge(b, edgeB, -n);
        const Vec3 &ua = a.axis[edgeA], &ub = b.axis[edgeB];
        const Vec3 gap = pb - pa;
        const fx k = r[edgeA][edgeB], ga = dot(gap, ua), gb = dot(gap, ub);
        const fx inverse = divide(kOne, kOne - mul(k, k));
        const fx s = mul(ga - mul(k, gb), inverse), t = mul(mul(k, ga) - gb, inverse);
        const Vec3 sum = pa + ua * s + pb + ub * t;
        out.normal = n;
        out.count = 1;
        out.contact[0].position = {sum.x >> 1, sum.y >> 1, sum.z >> 1};
        out.contact[0].depth = depthE;
        return true;
    }
    if (depthB < mul(depthA, FX(0.98)) - FX(0.002)) {
        fx transposed[3][3];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) transposed[i][j] = r[j][i];
        const int sign = tb[axisB] > 0 ? -1 : 1;  // b から a へ向かう面
        out.normal = sign > 0 ? -b.axis[axisB] : b.axis[axisB];
        faceContacts(b, a, transposed, -tb, axisB, sign, out);
    } else {
        const int sign = ta[axisA] > 0 ? 1 : -1;
        out.normal = sign > 0 ? a.axis[axisA] : -a.axis[axisA];
        faceContacts(a, b, r, ta, axisA, sign, out);
    }
    return out.count > 0;
}

void detectCollisions(World& world) {
    Manifold* const swap = previous;
    previous = current;
    previousCount = currentCount;
    current = swap;
    currentCount = 0;

    for (int i = 0; i < world.count; ++i) {
        if (world.bodies[i].asleep) continue;
        setMargin(world.bodies[i].velocity.linear);
        for (int k = 0; k < kPlanes && currentCount < kMaxManifolds; ++k) {
            Manifold& m = current[currentCount];
            if (!collidePlane(world.bodies[i], planes[k], m)) continue;
            m.a = -1 - k;
            m.b = i;
            ++currentCount;
        }
    }
    for (int i = 0; i < world.count; ++i) {
        for (int j = i + 1; j < world.count && currentCount < kMaxManifolds; ++j) {
            Body &a = world.bodies[i], &b = world.bodies[j];
            if (a.asleep && b.asleep) continue;
            // 外接球で大まかに除く
            const Vec3 d = b.position - a.position;
            setMargin(b.velocity.linear - a.velocity.linear);
            const fx reach = mul(a.halfSize + b.halfSize, FX(1.7321)) + margin;
            if (magnitude(d.x) > reach || magnitude(d.y) > reach || magnitude(d.z) > reach) continue;
            if (dot(d, d) > mul(reach, reach)) continue;
            Manifold& m = current[currentCount];
            if (!collideCubes(a, b, m)) continue;
            m.a = i;
            m.b = j;
            ++currentCount;
            // 寝ている物体に動いている物体が触れたら起こす
            if (a.asleep) wake(a);
            if (b.asleep) wake(b);
        }
    }
}

// ---- 衝突応答 --------------------------------------------------------------

inline fx rowSpeed(const Row& row, const Body* a, const Body& b) {
    fx v = dotN<6>(&row.jb.linear.x, &b.velocity.linear.x);
    if (a) v -= dotN<6>(&row.ja.linear.x, &a->velocity.linear.x);
    return v;
}

inline void applyRow(const Row& row, Body* a, Body& b, fx impulse) {
    b.velocity.linear += row.jb.linear * mul(impulse, b.invMass);
    b.velocity.angular += row.jb.angular * mul(impulse, b.invInertia);
    if (a) {
        a->velocity.linear -= row.ja.linear * mul(impulse, a->invMass);
        a->velocity.angular -= row.ja.angular * mul(impulse, a->invInertia);
    }
}

void initRow(Row& row, const Vec3& dir, const Vec3& position, const Body* a, const Body& b) {
    row.jb = {dir, cross(position - b.position, dir)};
    fx k = b.invMass + mul(b.invInertia, dot(row.jb.angular, row.jb.angular));
    if (a) {
        row.ja = {dir, cross(position - a->position, dir)};
        k += a->invMass + mul(a->invInertia, dot(row.ja.angular, row.ja.angular));
    }
    row.mass = divide(kOne, k);
    row.impulse = 0;
}

void prepareContacts(World& world) {
    world.contacts = 0;
    // 1 周目: 反発速度を、まだ何もインパルスを加えていない速度から求める
    for (int i = 0; i < currentCount; ++i) {
        Manifold& m = current[i];
        Body* const a = m.a < 0 ? nullptr : &world.bodies[m.a];
        Body& b = world.bodies[m.b];
        const Vec3& n = m.normal;
        Vec3 t0;
        if (magnitude(n.y) > FX(0.7)) {
            const fx inverse = divide(kOne, squareRoot(mul(n.x, n.x) + mul(n.y, n.y)));
            t0 = {mul(n.y, inverse), -mul(n.x, inverse), 0};
        } else {
            const fx inverse = divide(kOne, squareRoot(mul(n.x, n.x) + mul(n.z, n.z)));
            t0 = {-mul(n.z, inverse), 0, mul(n.x, inverse)};
        }
        const Vec3 t1 = cross(n, t0);
        world.contacts += m.count;
        fx hardest = 0;
        for (int k = 0; k < m.count; ++k) {
            Contact& c = m.contact[k];
            initRow(c.normal, n, c.position, a, b);
            initRow(c.tangent[0], t0, c.position, a, b);
            initRow(c.tangent[1], t1, c.position, a, b);
            const fx vn = rowSpeed(c.normal, a, b);
            const bool touching = c.depth - mul(vn, kDt) >= 0;  // このステップ中に触れるか
            if (touching && vn < -kBounceSpeed) {
                c.target = -mul(world.restitution, vn);
                if (-vn > hardest) hardest = -vn;
            } else {
                // 隙間が埋まる速度までは近づいてよい
                const fx approach = (c.depth + kSlop) * kStepsPerSecond;
                c.target = approach < 0 ? approach : 0;
            }
        }
        if (hardest > kHitSpeed) {
            ++world.hits;
            const fx flash = clamp(hardest >> 3, 0, kOne);
            if (flash > b.flash) b.flash = flash;
            if (a && flash > a->flash) a->flash = flash;
        }
    }
    // 2 周目: 前のステップの解を初期値にする (ウォームスタート)。少ない反復でも積み重ねが安定する
    for (int i = 0; i < currentCount; ++i) {
        Manifold& m = current[i];
        const Manifold* old = previous;
        const Manifold* const last = previous + previousCount;
        while (old != last && (old->a != m.a || old->b != m.b)) ++old;
        if (old == last) continue;
        Body* const a = m.a < 0 ? nullptr : &world.bodies[m.a];
        Body& b = world.bodies[m.b];
        for (int k = 0; k < m.count; ++k) {
            Contact& c = m.contact[k];
            if (c.target > 0) continue;  // 跳ね返りに引き継ぐと余計に加速する
            for (int j = 0; j < old->count; ++j) {
                const Contact& o = old->contact[j];
                const Vec3 d = o.position - c.position;
                constexpr fx near = kOne / 24;
                if (o.target > 0 || magnitude(d.x) > near || magnitude(d.y) > near || magnitude(d.z) > near) continue;
                c.normal.impulse = o.normal.impulse;
                applyRow(c.normal, a, b, c.normal.impulse);
                for (int t = 0; t < 2; ++t) {
                    c.tangent[t].impulse = o.tangent[t].impulse;
                    applyRow(c.tangent[t], a, b, c.tangent[t].impulse);
                }
                break;
            }
        }
    }
}

void solveContacts(World& world) {
    for (int iteration = 0; iteration < kIterations; ++iteration) {
        for (int i = 0; i < currentCount; ++i) {
            Manifold& m = current[i];
            Body* const a = m.a < 0 ? nullptr : &world.bodies[m.a];
            Body& b = world.bodies[m.b];
            for (int k = 0; k < m.count; ++k) {
                Contact& c = m.contact[k];
                // 法線方向: 離反速度が target になるように押す。引っ張る力は出さない
                fx next = c.normal.impulse + mul(c.normal.mass, c.target - rowSpeed(c.normal, a, b));
                if (next < 0) next = 0;
                if (next != c.normal.impulse) applyRow(c.normal, a, b, next - c.normal.impulse);
                c.normal.impulse = next;
                // 摩擦: 摩擦係数 x 法線インパルスまで
                const fx limit = mul(world.friction, next);
                for (Row& row : c.tangent) {
                    if (limit == 0 && row.impulse == 0) continue;
                    const fx slide = clamp(row.impulse - mul(row.mass, rowSpeed(row, a, b)), -limit, limit);
                    applyRow(row, a, b, slide - row.impulse);
                    row.impulse = slide;
                }
            }
        }
    }
}

// 残っためり込みを位置だけで少しずつ直す。速度には触れないので、余計に跳ねない
void correctPositions(World& world) {
    for (int i = 0; i < currentCount; ++i) {
        const Manifold& m = current[i];
        fx depth = 0;
        for (int k = 0; k < m.count; ++k)
            if (m.contact[k].depth > depth) depth = m.contact[k].depth;
        if (depth <= kSlop) continue;
        const fx push = (depth - kSlop) * 3 >> 3;
        Body& b = world.bodies[m.b];
        if (m.a < 0) {
            b.position += m.normal * push;
        } else {
            Body& a = world.bodies[m.a];
            const fx share = divide(b.invMass, a.invMass + b.invMass);
            b.position += m.normal * mul(push, share);
            a.position -= m.normal * mul(push, kOne - share);
        }
    }
}

void integrate(Body& body) {
    body.position += body.velocity.linear * kDt;
    const Vec3 w = body.velocity.angular * (kDt / 2);
    Quat& q = body.rotation;
    const Quat p = {q.w - mul(w.x, q.x) - mul(w.y, q.y) - mul(w.z, q.z),
                    q.x + mul(w.x, q.w) + mul(w.y, q.z) - mul(w.z, q.y),
                    q.y + mul(w.y, q.w) + mul(w.z, q.x) - mul(w.x, q.z),
                    q.z + mul(w.z, q.w) + mul(w.x, q.y) - mul(w.y, q.x)};
    // 長さはほぼ 1 なので、1 / sqrt(s) を (3 - s) / 2 で近似して正規化する
    const fx scale = (3 * kOne - dotN<4>(&p.w, &p.w)) >> 1;
    q = {mul(p.w, scale), mul(p.x, scale), mul(p.y, scale), mul(p.z, scale)};
    updateAxes(body);
}

// 触れ合う物体のまとまり (島) が全部止まっていたら、まとめて寝かせる
void updateSleep(World& world) {
    int island[kMaxBodies];
    for (int i = 0; i < world.count; ++i) {
        island[i] = i;
        Body& b = world.bodies[i];
        if (b.asleep) continue;
        const Vec3 &v = b.velocity.linear, &w = b.velocity.angular;
        const bool still = magnitude(v.x) + magnitude(v.y) + magnitude(v.z) < FX(0.12) && magnitude(w.x) + magnitude(w.y) + magnitude(w.z) < FX(0.2);
        b.stillSteps = still ? b.stillSteps + 1 : 0;
    }
    bool supported[kMaxBodies] = {};
    for (int i = 0; i < currentCount; ++i) {
        const Manifold& m = current[i];
        supported[m.b] = true;
        if (m.a < 0) continue;
        supported[m.a] = true;
        const int from = island[m.a], to = island[m.b];
        for (int k = 0; k < world.count; ++k)
            if (island[k] == from) island[k] = to;
    }
    for (int i = 0; i < world.count; ++i) {
        bool still = true;
        for (int k = 0; k < world.count; ++k)
            if (island[k] == i) still &= world.bodies[k].asleep || (supported[k] && world.bodies[k].stillSteps > kSleepSteps);
        if (!still) continue;
        for (int k = 0; k < world.count; ++k) {
            if (island[k] != i) continue;
            world.bodies[k].asleep = true;
            world.bodies[k].velocity = {};
        }
    }
}

}  // namespace

// ---- 公開関数 --------------------------------------------------------------

uint32_t randomBits() {
    static uint32_t state = 0x32fade;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}
fx randomRange(fx low, fx high) { return low + mul(high - low, static_cast<fx>(randomBits() >> 16)); }

void wake(Body& body) {
    body.asleep = false;
    body.stillSteps = 0;
}

void updateAxes(Body& body) {
    const Quat& q = body.rotation;
    const fx x2 = q.x * 2, y2 = q.y * 2, z2 = q.z * 2;
    const fx xx = mul(q.x, x2), yy = mul(q.y, y2), zz = mul(q.z, z2);
    const fx xy = mul(q.x, y2), xz = mul(q.x, z2), yz = mul(q.y, z2);
    const fx wx = mul(q.w, x2), wy = mul(q.w, y2), wz = mul(q.w, z2);
    body.axis[0] = {kOne - yy - zz, xy + wz, xz - wy};
    body.axis[1] = {xy - wz, kOne - xx - zz, yz + wx};
    body.axis[2] = {xz + wy, yz - wx, kOne - xx - yy};
}

void World::clear() {
    count = 0;
    currentCount = previousCount = 0;
    contacts = 0;
}

Body& World::add(const Vec3& position, fx halfSize, int color) {
    Body& b = bodies[count++];
    b = {};
    b.position = position;
    b.halfSize = halfSize;
    b.color = color;
    b.rotation = {kOne, 0, 0, 0};
    const fx size = halfSize * 2, area = mul(size, size), mass = mul(area, size);
    b.invMass = divide(kOne, mass);
    b.invInertia = divide(6 * kOne, mul(mass, area));  // I = m * s^2 / 6。立方体はどの軸でも同じ値になる
    updateAxes(b);
    return b;
}

void World::step() {
    const fx fall = mul(gravity, kDt);
    for (int i = 0; i < count; ++i) {
        Body& b = bodies[i];
        b.flash -= b.flash >> 4;
        if (b.asleep) continue;
        Vec3 &v = b.velocity.linear, &w = b.velocity.angular;
        v.y -= fall;
        // 空気抵抗。ほぼ止まっていれば強めに効かせ、揺れを早く収める
        const bool slow = magnitude(v.x) + magnitude(v.y) + magnitude(v.z) + magnitude(w.x) + magnitude(w.y) + magnitude(w.z) < FX(0.6);
        w -= {w.x >> (slow ? 4 : 8), w.y >> (slow ? 4 : 8), w.z >> (slow ? 4 : 8)};
        if (slow) v -= {v.x >> 5, 0, v.z >> 5};
        for (int k = 0; k < 3; ++k) {
            v[k] = clamp(v[k], -kMaxSpeed, kMaxSpeed);
            w[k] = clamp(w[k], -kMaxSpin, kMaxSpin);
        }
    }
    detectCollisions(*this);
    prepareContacts(*this);
    solveContacts(*this);
    for (int i = 0; i < count; ++i)
        if (!bodies[i].asleep) integrate(bodies[i]);
    correctPositions(*this);
    updateSleep(*this);
}

void World::blast() {
    for (int i = 0; i < count; ++i) {
        Body& b = bodies[i];
        wake(b);
        // 中心へ寄せながら打ち上げ、空中でもう一度ぶつかるようにする
        b.velocity.linear += {randomRange(FX(-1.5), FX(1.5)) - b.position.x, randomRange(FX(6), FX(9.5)),
                              randomRange(FX(-1.5), FX(1.5)) - b.position.z};
        b.velocity.angular += {randomRange(FX(-5), FX(5)), randomRange(FX(-5), FX(5)), randomRange(FX(-5), FX(5))};
        b.flash = kOne;
    }
}

bool World::allAsleep() const {
    for (int i = 0; i < count; ++i)
        if (!bodies[i].asleep) return false;
    return true;
}
