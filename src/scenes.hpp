// 初期配置と、立方体を投げる操作
#pragma once
#include "physics.hpp"

constexpr int kSceneCount = 3;
extern const char* const sceneNames[kSceneCount];

void loadScene(World& world, int scene);
// from から to へ向けて投げる。数が上限なら順に使い回す
void throwCube(World& world, const Vec3& from, const Vec3& to);
