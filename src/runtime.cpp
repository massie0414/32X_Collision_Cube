// 標準ライブラリーをリンクしないので、コンパイラーが暗黙に呼ぶ関数だけを用意する
#include <stddef.h>
#include <stdint.h>

extern "C" {
// ループを memcpy 自身の呼び出しに戻されないようにする
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void* memcpy(void* to, const void* from, size_t size) {
    auto* d = static_cast<uint8_t*>(to);
    auto* s = static_cast<const uint8_t*>(from);
    if (((reinterpret_cast<uintptr_t>(d) | reinterpret_cast<uintptr_t>(s)) & 3) == 0)
        for (; size >= 4; size -= 4, d += 4, s += 4) *reinterpret_cast<uint32_t*>(d) = *reinterpret_cast<const uint32_t*>(s);
    while (size--) *d++ = *s++;
    return to;
}

__attribute__((optimize("no-tree-loop-distribute-patterns")))
void* memset(void* to, int value, size_t size) {
    auto* d = static_cast<uint8_t*>(to);
    while (size--) *d++ = static_cast<uint8_t>(value);
    return to;
}
}
