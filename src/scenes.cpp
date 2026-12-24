#include "scenes.hpp"

const char* const sceneNames[kSceneCount] = {"RAIN", "TOWER", "CLASH"};

namespace {
int nextSlot, nextColor;

void spin(Body& b, fx speed) {
    b.velocity.angular = {randomRange(-speed, speed), randomRange(-speed, speed), randomRange(-speed, speed)};
}
}  // namespace

void loadScene(World& world, int scene) {
    world.clear();
    nextSlot = 0;
    if (scene == 0) {
        // 高さをずらして次々に降らせる
        for (int i = 0; i < 8; ++i) {
            Body& b = world.add({randomRange(FX(-1.6), FX(1.6)), FX(3) + i * FX(1.3), randomRange(FX(-1.6), FX(1.6))},
                                randomRange(FX(0.42), FX(0.62)), i);
            spin(b, FX(4));
        }
    } else if (scene == 1) {
        // 3-2-1 のピラミッドに大きな立方体をぶつける
        int color = 0;
        for (int row = 0; row < 3; ++row)
            for (int i = 0; i < 3 - row; ++i)
                world.add({(2 * i - 2 + row) * FX(0.53), FX(0.5) + row * FX(1), FX(0)}, FX(0.5), color++);
        Body& b = world.add({FX(0.35), FX(1.3), FX(-3.2)}, FX(0.65), 7);
        b.velocity.linear = {0, FX(3), FX(10)};
        spin(b, FX(4));
    } else {
        // 空中で左右から正面衝突させる
        for (int i = 0; i < 4; ++i) {
            const fx y = FX(1.4) + i * FX(1.5), z = (i & 1) ? FX(0.7) : FX(-0.7);
            Body& left = world.add({FX(-3.2), y, z}, FX(0.5), i);
            left.velocity.linear = {FX(6), FX(3), 0};
            spin(left, FX(3));
            Body& right = world.add({FX(3.2), y + FX(0.2), z + FX(0.15)}, FX(0.5), i + 4);
            right.velocity.linear = {FX(-6), FX(3), 0};
            spin(right, FX(3));
        }
    }
}

void throwCube(World& world, const Vec3& from, const Vec3& to) {
    const int color = nextColor++ & 7;
    const fx size = randomRange(FX(0.42), FX(0.6));
    const int total = world.count;
    if (total < kMaxBodies) {
        world.add(from, size, color);
    } else {
        world.count = nextSlot;  // add() に置き換える位置を教える
        world.add(from, size, color);
        world.count = total;
    }
    Body& b = world.bodies[total < kMaxBodies ? total : nextSlot];
    if (total >= kMaxBodies) nextSlot = (nextSlot + 1) % kMaxBodies;
    // 使い回した立方体に寄りかかっていたものが、宙に浮いたまま寝続けないようにする
    for (int i = 0; i < world.count; ++i) wake(world.bodies[i]);
    b.velocity.linear = (to - from) * FX(1.9);
    b.velocity.linear.y += FX(2.5);
    spin(b, FX(6));
}
