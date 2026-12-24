// ソフトウェア 3D 描画。2 基の SH-2 で分担する
#pragma once
#include "physics.hpp"

constexpr int kViewTop = 20, kViewBottom = 206;  // 3D を描く範囲 (行)。上下は文字の帯

// 文字用のパレット番号。0 は使わない (フレームバッファーは 0 のバイト書き込みを無視する)
enum Color : uint8_t { kHudBack = 0xf0, kWhite, kLabel, kValue };

struct Camera {
    Vec3 eye;
    Vec3 right, up, forward;
    void look(uint16_t yaw, uint16_t pitch, fx distance);
};

void initPalette();
// 空と床の描画をスレーブに始めさせる。その間にマスターは物理演算を進める
void beginFrame(const Camera& camera);
void drawWorld(const World& world);  // 影と立方体。beginFrame() の後に呼ぶ
