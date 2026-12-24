#include "hud.hpp"

namespace {
constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-!";
constexpr uint8_t font[][7]={
{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},{7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},{17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},{17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
{14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14},{0,4,4,0,4,4,0},{0,0,0,31,0,0,0},{4,4,4,4,4,0,4}};
}  // namespace

void fillRect(int x, int y, int width, int height, uint8_t color) {
    for (int row = y; row < y + height; ++row) {
        volatile uint8_t* p = backBuffer(x, row);
        for (int i = 0; i < width; ++i) p[i] = color;
    }
}

int drawText(const char* text, int x, int y, uint8_t color, int scale) {
    for (; *text; ++text, x += 6 * scale) {
        int i = 0;
        while (alphabet[i] && alphabet[i] != *text) ++i;
        if (!alphabet[i]) continue;
        for (int row = 0; row < 7; ++row)
            for (int column = 0; column < 5; ++column)
                if (font[i][row] & (16 >> column)) fillRect(x + column * scale, y + row * scale, scale, scale, color);
    }
    return x;
}

int drawNumber(unsigned value, int x, int y, uint8_t color) {
    char buffer[11];
    int i = 10;
    buffer[i] = 0;
    do {
        buffer[--i] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value);
    return drawText(buffer + i, x, y, color, 1);
}
