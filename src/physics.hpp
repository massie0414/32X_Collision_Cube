// 立方体の剛体物理。1 ステップ = 1/60 秒、長さの単位は「立方体 1 個分」くらい
#pragma once
#include "fixed.hpp"

constexpr int kMaxBodies = 10;
constexpr int kArenaHalf = 4;  // 床は 8 x 8。端には見えない壁がある

struct Motion { Vec3 linear, angular; };  // 速度。並びは dotN<6> が前提にしている

struct Body {
    Vec3 position;
    Motion velocity;
    Quat rotation;
    Vec3 axis[3];  // rotation から求めた立方体のローカル軸
    fx halfSize, invMass, invInertia;
    fx flash;      // 衝突の強さ 0 - 1 (描画用)
    int color;
    int stillSteps;
    bool asleep;   // 静止した物体は計算を省く
};

struct World {
    // 跳ね方の調整はここ
    fx gravity = FX(12.0);
    fx restitution = FX(0.62);  // 反発係数
    fx friction = FX(0.45);

    Body bodies[kMaxBodies] = {};
    int count = 0;
    unsigned hits = 0;      // 跳ね返った衝突の累計
    unsigned contacts = 0;  // 直前のステップの接触点数

    void clear();
    Body& add(const Vec3& position, fx halfSize, int color);
    void step();
    void blast();           // 衝撃波で全部を打ち上げる
    bool allAsleep() const;
};

void wake(Body& body);
void updateAxes(Body& body);
uint32_t randomBits();
fx randomRange(fx low, fx high);
