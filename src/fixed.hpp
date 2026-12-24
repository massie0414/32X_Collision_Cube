// 固定小数点 (Q16.16) とベクトル。SH-2 には FPU がないため、すべて整数で計算する。
// __sh__ 以外の分岐は、物理演算を PC 上でテストするためのもの。
#pragma once
#include <stdint.h>

using fx = int32_t;

// 定数専用。必ずコンパイル時に計算され、実行時に浮動小数点は残らない
consteval fx FX(double v) { return static_cast<fx>(v * 65536.0 + (v < 0 ? -0.5 : 0.5)); }

// DMULS.L (32x32 -> 64 ビット) の中央 32 ビット
inline fx mul(fx a, fx b) { return static_cast<fx>((static_cast<int64_t>(a) * b) >> 16); }

// a / b。SH-2 内蔵除算器 DIVU の 64/32 ビット除算を使う (約 39 サイクル)
inline fx divide(fx a, fx b) {
#ifdef __sh__
    auto* divu = reinterpret_cast<volatile int32_t*>(0xffffff00);
    divu[0] = b;                                                     // DVSR
    divu[4] = a >> 16;                                               // DVDNTH
    divu[5] = static_cast<int32_t>(static_cast<uint32_t>(a) << 16);  // DVDNTL: 書き込みで開始
    return divu[5];                                                  // 完了まで自動で待たされる
#else
    return static_cast<fx>(static_cast<int64_t>(a) * 65536 / b);
#endif
}

inline fx magnitude(fx a) { return a < 0 ? -a : a; }
inline fx clamp(fx a, fx low, fx high) { return a < low ? low : a > high ? high : a; }
fx squareRoot(fx a);  // 0 <= a

struct Vec3 {
    fx x, y, z;
    fx& operator[](int i) { return (&x)[i]; }
    fx operator[](int i) const { return (&x)[i]; }
};
inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator-(const Vec3& a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 operator*(const Vec3& a, fx s) { return {mul(a.x, s), mul(a.y, s), mul(a.z, s)}; }
inline Vec3& operator+=(Vec3& a, const Vec3& b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
inline Vec3& operator-=(Vec3& a, const Vec3& b) { a.x -= b.x; a.y -= b.y; a.z -= b.z; return a; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {mul(a.y, b.z) - mul(a.z, b.y), mul(a.z, b.x) - mul(a.x, b.z), mul(a.x, b.y) - mul(a.y, b.x)};
}

// 積和演算命令 MAC.L による N 要素の内積。64 ビットで累算するので丸めは最後の 1 回だけ
template <int N>
inline fx dotN(const fx* a, const fx* b) {
#ifdef __sh__
    fx result, high;
    asm("clrmac\n\t"
        ".rept %O4\n\tmac.l @%2+,@%3+\n\t.endr\n\t"
        "sts mach,%1\n\tsts macl,%0\n\txtrct %1,%0"
        : "=&r"(result), "=&r"(high), "+r"(a), "+r"(b)
        : "n"(N) : "mach", "macl", "memory");
    return result;
#else
    int64_t sum = 0;
    for (int i = 0; i < N; ++i) sum += static_cast<int64_t>(a[i]) * b[i];
    return static_cast<fx>(sum >> 16);
#endif
}
inline fx dot(const Vec3& a, const Vec3& b) { return dotN<3>(&a.x, &b.x); }

struct Quat { fx w, x, y, z; };

// 角度は 65536 で 1 周。uint16_t の桁あふれがそのまま周期になる
fx sine(uint16_t angle);
inline fx cosine(uint16_t angle) { return sine(static_cast<uint16_t>(angle + 0x4000)); }
