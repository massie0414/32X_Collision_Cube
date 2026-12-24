// スーパー32X 立方体の衝突サンプル
//
// A: 投げる  B: 衝撃波  C: シーン切替  START: 一時停止  十字キー: カメラ
// 座標系: X 右, Y 上, Z 奥
#include "hardware.hpp"
#include "hud.hpp"
#include "renderer.hpp"
#include "scenes.hpp"

// 検証ツールがこの名前で参照する
struct AppState {
    uint32_t frames;  // 描画したフレーム数
    uint32_t scene, cubes, paused, fps, hits, steps, dropped, contacts, asleep;
};
extern "C" AppState app_state;
AppState app_state;

namespace {
AppState& app = app_state;
constinit World world;  // 起動時にコンストラクターを走らせず、初期値を ROM に焼き込む

enum PadBit : uint16_t { kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kB = 16, kC = 32, kA = 64, kStart = 128 };

constexpr int kMaxSteps = 4;        // 1 フレームで進める上限。超えた分は捨てる (スローになる)
constexpr unsigned kIdleSteps = 90; // 全部止まってから自動で動かすまで

void drawHud() {
    fillRect(0, 0, kScreenWidth, kViewTop, kHudBack);
    fillRect(0, kViewBottom, kScreenWidth, kScreenHeight - kViewBottom, kHudBack);
    drawText("32X COLLISION CUBE", 8, 3, kWhite, 2);
    drawNumber(app.fps, drawText("FPS:", 276, 7, kLabel), 7, kValue);
    constexpr int y = kViewBottom + 5;
    drawText("THROW", drawText("A:", 8, y, kLabel), y, kValue);
    drawText("BLAST", drawText("B:", 64, y, kLabel), y, kValue);
    drawText(sceneNames[app.scene], drawText("C:", 120, y, kLabel), y, kValue);
    drawText(app.paused ? "PLAY" : "PAUSE", drawText("START:", 176, y, kLabel), y, kValue);
    drawText("CAMERA", drawText("PAD:", 256, y, kLabel), y, kValue);
}

void flip() {
    while (!(reg16(kFrameControl) & 0x8000u)) {}  // VBlank を待つ
    const uint16_t next = (reg16(kFrameControl) ^ 1u) & 1u;
    reg16(kFrameControl) = next;
    while ((reg16(kFrameControl) & 1u) != next) {}
}

void initVideo() {
    reg16(kAdapterControl) = 0x8000;  // 32X VDP を SH-2 側で使う
    while (!(reg16(kAdapterControl) & 0x8000u)) {}
    for (uint32_t address = 0x20004014; address <= 0x2000401c; address += 2) {
        reg16(address) = 0;  // 割り込み要因をすべて消す
        reg16(address) = 0;
    }
    reg16(kBitmapMode) = 0;  // 準備中は画面を消す
    while (reg16(kFrameControl) & 2u) {}
    initPalette();
    for (int buffer = 0; buffer < 2; ++buffer) {
        volatile uint16_t* const table = reinterpret_cast<volatile uint16_t*>(0x24000000);
        for (int i = 0; i < 256; ++i)
            table[i] = static_cast<uint16_t>((kFirstPixel + (i < kScreenHeight ? i : 0) * kScreenWidth) / 2);
        fillRect(0, 0, kScreenWidth, kScreenHeight, kHudBack);
        flip();
    }
    reg16(kScreenShift) = 0;
    reg16(kBitmapMode) = 1;  // パックドピクセル (256 色)、224 ライン
}
}  // namespace

extern "C" {
int main() {
    while (reg32(kMasterStatus) == 0x4d5f4f4bu) {}  // 68000 側の準備を待つ
    reg16(kCommand) = 0;
    initVideo();
    reg32(kSlaveStatus) = 0;  // スレーブを slave_main() へ進める
    while (readComm(kCompleted) != 0) {}

    const unsigned refreshRate = (reg16(kBitmapMode) & 0x8000u) ? 60 : 50;
    uint16_t yaw = 0x1400, pitch = 0x0f00;
    uint16_t lastPad = readComm(kPad), lastTick = readComm(kVBlankCount), fpsTick = lastTick;
    unsigned fpsFrames = 0, clock = 0, idle = 0;
    int hudBuffers = 2;  // ダブルバッファーなので、変更は 2 面に描く
    loadScene(world, 0);

    for (;;) {
        const uint16_t tick = readComm(kVBlankCount);
        const unsigned elapsed = static_cast<uint16_t>(tick - lastTick);
        lastTick = tick;

        const uint16_t pad = readComm(kPad), pressed = static_cast<uint16_t>(pad & ~lastPad);
        lastPad = pad;
        if (pressed) hudBuffers = 2;
        if (pressed & kStart) app.paused ^= 1;

        const auto turn = static_cast<uint16_t>(elapsed * 256);
        if (pad & kLeft) yaw = static_cast<uint16_t>(yaw + turn);
        if (pad & kRight) yaw = static_cast<uint16_t>(yaw - turn);
        if ((pad & kUp) && pitch < 0x2800) pitch = static_cast<uint16_t>(pitch + turn / 2);
        if ((pad & kDown) && pitch > 0x0600) pitch = static_cast<uint16_t>(pitch - turn / 2);
        Camera camera;
        camera.look(yaw, pitch, FX(12.8));
        beginFrame(camera);

        if (!app.paused) {
            if (pressed & kA) {
                const Vec3 side = camera.right * randomRange(FX(-1.5), FX(1.5));
                Vec3 from = {mul(camera.forward.x, FX(-3.1)), FX(3.2), mul(camera.forward.z, FX(-3.1))};
                throwCube(world, from + side, {0, FX(1.0), 0});
            }
            if (pressed & kB) world.blast();
            if (pressed & kC) {
                app.scene = (app.scene + 1) % kSceneCount;
                loadScene(world, static_cast<int>(app.scene));
            }
            // 表示が何 fps でも、物理は 1/60 秒刻みで実時間どおりに進める
            clock += elapsed * 60;
            int steps = static_cast<int>(clock / refreshRate);
            clock %= refreshRate;
            if (steps > kMaxSteps) {
                app.dropped += static_cast<uint32_t>(steps - kMaxSteps);
                steps = kMaxSteps;
            }
            for (int i = 0; i < steps; ++i) world.step();
            app.steps += static_cast<uint32_t>(steps);

            // 全部止まったら自動で打ち上げ、眺めているだけでも動き続けるようにする
            app.asleep = world.allAsleep();
            idle = app.asleep ? idle + static_cast<unsigned>(steps) : 0;
            if (idle > kIdleSteps) {
                idle = 0;
                world.blast();
            }
        }
        app.cubes = static_cast<uint32_t>(world.count);
        app.hits = world.hits;
        app.contacts = world.contacts;

        const unsigned interval = static_cast<uint16_t>(tick - fpsTick);
        if (interval >= refreshRate) {
            const unsigned fps = (fpsFrames * refreshRate + interval / 2) / interval;
            if (fps != app.fps) hudBuffers = 2;
            app.fps = fps;
            fpsFrames = 0;
            fpsTick = tick;
        }

        drawWorld(world);
        if (hudBuffers) {
            drawHud();
            --hudBuffers;
        }
        flip();
        ++fpsFrames;
        ++app.frames;
    }
}
}
