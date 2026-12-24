// 物理演算を PC 上で確かめる: 跳ねる / エネルギーが増えない / めり込まない / 静止する
#include <math.h>
#include <stdio.h>
#include "../src/physics.hpp"
#include "../src/scenes.hpp"

static int failures;
static void check(bool ok, const char* name, double value) {
    printf("%s  %-34s %.4f\n", ok ? "ok  " : "FAIL", name, value);
    failures += !ok;
}
static double f(fx v) { return v / 65536.0; }

static double energy(const World& w) {
    double e = 0;
    for (int i = 0; i < w.count; ++i) {
        const Body& b = w.bodies[i];
        const Vec3 &v = b.velocity.linear, &o = b.velocity.angular;
        e += (0.5 * (f(v.x) * f(v.x) + f(v.y) * f(v.y) + f(v.z) * f(v.z)) + f(w.gravity) * f(b.position.y)) / f(b.invMass);
        e += 0.5 * (f(o.x) * f(o.x) + f(o.y) * f(o.y) + f(o.z) * f(o.z)) / f(b.invInertia);
    }
    return e;
}
// 浮動小数点の SAT で求めた立方体同士のめり込み量 (本体の実装とは独立)
static double overlap(const Body& a, const Body& b) {
    double A[3][3], B[3][3], d[3], best = 1e9;
    for (int i = 0; i < 3; ++i) {
        d[i] = f(b.position[i]) - f(a.position[i]);
        for (int k = 0; k < 3; ++k) { A[i][k] = f(a.axis[i][k]); B[i][k] = f(b.axis[i][k]); }
    }
    auto test = [&](double x, double y, double z) {
        const double l = sqrt(x * x + y * y + z * z);
        if (l < 0.05) return;
        double r = 0;
        for (int i = 0; i < 3; ++i)
            r += f(a.halfSize) * fabs(A[i][0] * x + A[i][1] * y + A[i][2] * z) + f(b.halfSize) * fabs(B[i][0] * x + B[i][1] * y + B[i][2] * z);
        const double depth = (r - fabs(d[0] * x + d[1] * y + d[2] * z)) / l;
        if (depth < best) best = depth;
    };
    for (int i = 0; i < 3; ++i) {
        test(A[i][0], A[i][1], A[i][2]);
        test(B[i][0], B[i][1], B[i][2]);
        for (int j = 0; j < 3; ++j)
            test(A[i][1] * B[j][2] - A[i][2] * B[j][1], A[i][2] * B[j][0] - A[i][0] * B[j][2], A[i][0] * B[j][1] - A[i][1] * B[j][0]);
    }
    return best;
}
static double deepest(const World& w) {
    double worst = 0;
    for (int i = 0; i < w.count; ++i) {
        const Body& a = w.bodies[i];
        const double low = f(a.position.y) - f(a.halfSize) * (fabs(f(a.axis[0].y)) + fabs(f(a.axis[1].y)) + fabs(f(a.axis[2].y)));
        worst = fmax(worst, -low);
        for (int j = i + 1; j < w.count; ++j) worst = fmax(worst, overlap(a, w.bodies[j]));
    }
    return worst;
}

static World world;

int main() {
    world.clear();
    world.add({0, FX(3.5), 0}, FX(0.5), 0);
    double top = 0;
    bool landed = false;
    for (int i = 0; i < 90; ++i) {
        world.step();
        landed |= world.bodies[0].velocity.linear.y > 0;
        if (landed) top = fmax(top, f(world.bodies[0].position.y));
    }
    // 3 の高さから落として、反発係数 0.62 なら 0.5 + 3 * 0.62^2 = 1.65
    check(fabs(top - 1.65) < 0.2, "bounce height (1.65)", top);

    world.clear();
    world.gravity = 0;
    world.add({FX(-2), FX(3), 0}, FX(0.5), 0).velocity.linear.x = FX(4);
    world.add({FX(2), FX(3), 0}, FX(0.5), 0).velocity.linear.x = FX(-4);
    for (int i = 0; i < 40; ++i) world.step();
    check(fabs(f(world.bodies[0].velocity.linear.x) + 4 * 0.62) < 0.1, "head-on rebound (-2.48)", f(world.bodies[0].velocity.linear.x));
    world.gravity = FX(12.0);

    world.clear();
    for (int i = 0; i < 4; ++i) world.add({0, FX(0.5) + i * FX(1), 0}, FX(0.5), 0);
    for (int i = 0; i < 600; ++i) world.step();
    check(fabs(f(world.bodies[3].position.y) - 3.5) < 0.05, "stack of 4 stands (3.5)", f(world.bodies[3].position.y));
    check(world.allAsleep(), "stack sleeps", world.allAsleep());

    double worst = 0, settled = 0, gain = 0, escape = 0, seconds = 0, slowest = 0;
    int asleep = 0, runs = 0;
    unsigned most = 0;
    for (int run = 0; run < 60; ++run) {
        loadScene(world, run % kSceneCount);
        for (int round = 0; round < 3; ++round) {
            if (round == 1) world.blast();
            if (round == 2)
                for (int i = 0; i < 4; ++i) throwCube(world, {FX(-3), FX(5) + i * FX(1.5), FX(-3)}, {0, FX(1), 0});
            int i = 0;
            double before = energy(world);
            for (; i < 1800 && !world.allAsleep(); ++i) {
                world.step();
                const double now = energy(world);
                gain = fmax(gain, (now - before) / (before + 1));
                before = now;
                if (world.contacts > most) most = world.contacts;
                if (round < 2 || i > 60) worst = fmax(worst, deepest(world));  // 投げ込みは重なって出ることがある
                for (int k = 0; k < world.count; ++k)
                    escape = fmax(escape, fmax(fabs(f(world.bodies[k].position.x)), fabs(f(world.bodies[k].position.z))));
            }
            ++runs;
            asleep += world.allAsleep();
            settled = fmax(settled, deepest(world));
            seconds += i / 60.0;
            slowest = fmax(slowest, i / 60.0);
        }
    }
    // 速い衝突の瞬間は 1 ステップの移動量 (最大 0.3) に近い深さまで重なり、数ステップで解消する
    check(worst < 0.3, "worst momentary penetration", worst);
    check(settled < 0.03, "worst penetration at rest", settled);
    check(gain < 0.03, "worst energy gain in a step", gain);
    check(escape < 4.0, "stays in arena", escape);
    check(asleep == runs, "runs that settle", asleep / double(runs));
    printf("      average %.1f s, slowest %.1f s to settle, %u contacts at most\n", seconds / runs, slowest, most);
    return failures != 0;
}
