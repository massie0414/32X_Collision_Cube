// 32X のレジスターとフレームバッファー (0x2....... はキャッシュを通さないアドレス)
#pragma once
#include <stdint.h>

inline volatile uint16_t& reg16(uint32_t address) { return *reinterpret_cast<volatile uint16_t*>(address); }
inline volatile uint32_t& reg32(uint32_t address) { return *reinterpret_cast<volatile uint32_t*>(address); }

constexpr uint32_t kAdapterControl = 0x20004000;
constexpr uint32_t kMasterStatus = 0x20004020;   // COMM0-1: 起動時の "M_OK"
constexpr uint32_t kSlaveStatus = 0x20004024;    // COMM2-3: 起動時の "S_OK"
constexpr uint32_t kPad = 0x20004028;            // COMM4: 68000 -> SH-2 パッド (押すと 1)
constexpr uint32_t kVBlankCount = 0x2000402a;    // COMM5: 68000 -> SH-2 VBlank 回数
constexpr uint32_t kCommand = 0x2000402c;        // COMM6: マスター -> スレーブ
constexpr uint32_t kCompleted = 0x2000402e;      // COMM7: スレーブ -> マスター
constexpr uint32_t kBitmapMode = 0x20004100;
constexpr uint32_t kScreenShift = 0x20004102;
constexpr uint32_t kFrameControl = 0x2000410a;
constexpr uint32_t kPalette = 0x20004200;

// 通信レジスターは、相手の書き込みと重なった読み出しが不定になるため 2 回一致するまで読む
inline uint16_t readComm(uint32_t address) {
    uint16_t a = reg16(address), b;
    while ((b = reg16(address)) != a) a = b;
    return a;
}

// 2 基の SH-2 のキャッシュは互いの書き込みを検知しない。相手が書いた SDRAM を読む前に全体を破棄する。
// ライトスルーなので、破棄しても自分の書き込みは失われない。
inline void purgeCache() { *reinterpret_cast<volatile uint8_t*>(0xfffffe92) = 0x11; }

// 256 色のパックドピクセル。先頭 512 バイトはラインテーブル
constexpr int kScreenWidth = 320, kScreenHeight = 224;
constexpr int kFirstPixel = 512;
inline volatile uint8_t* backBuffer(int x, int y) {
    return reinterpret_cast<volatile uint8_t*>(0x24000000) + kFirstPixel + y * kScreenWidth + x;
}
constexpr uint16_t rgb555(int r, int g, int b) { return static_cast<uint16_t>(r | g << 5 | b << 10); }
