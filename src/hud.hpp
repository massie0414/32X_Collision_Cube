// 5x7 ドットの文字表示
#pragma once
#include "hardware.hpp"

void fillRect(int x, int y, int width, int height, uint8_t color);
// 戻り値: 次の文字の x 座標
int drawText(const char* text, int x, int y, uint8_t color, int scale = 1);
int drawNumber(unsigned value, int x, int y, uint8_t color);
