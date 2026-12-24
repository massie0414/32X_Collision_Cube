"""PicoDrive の libretro コアを使う結合テスト (実機の BIOS は使わない)。

使い方: python tools/smoke_picodrive.py path/to/picodrive_libretro.dll
"""
import ctypes as c
from pathlib import Path
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / 'picodrive-smoke'
OUT.mkdir(parents=True, exist_ok=True)
CORE = c.CDLL(str(Path(sys.argv[1]).resolve()))
CB = c.CFUNCTYPE

class Descriptor(c.Structure):
    _fields_ = [('flags', c.c_uint64), ('ptr', c.c_void_p),
                ('offset', c.c_size_t), ('start', c.c_size_t),
                ('select', c.c_size_t), ('disconnect', c.c_size_t),
                ('length', c.c_size_t), ('name', c.c_char_p)]

class MemoryMap(c.Structure):
    _fields_ = [('descriptors', c.POINTER(Descriptor)), ('count', c.c_uint)]

class Game(c.Structure):
    _fields_ = [('path', c.c_char_p), ('data', c.c_void_p),
                ('size', c.c_size_t), ('meta', c.c_char_p)]

maps = {}
pixels = b''
width = height = pitch = 0
pixel_format = 0
buttons = set()
directory = str(OUT).encode()

@CB(c.c_bool, c.c_uint, c.c_void_p)
def environment(command, data):
    global pixel_format
    command &= ~0x10000  # experimental flag
    if command in (9, 30, 31):  # system/assets/save directories, deliberately empty
        c.cast(data, c.POINTER(c.c_char_p))[0] = directory
        return True
    if command == 10:
        pixel_format = c.cast(data, c.POINTER(c.c_int))[0]
        return pixel_format in (0, 1, 2)
    if command == 36:
        memory = c.cast(data, c.POINTER(MemoryMap)).contents
        for i in range(memory.count):
            d = memory.descriptors[i]
            maps[d.start] = (d.ptr + d.offset if d.ptr else 0, d.length)
        return True
    if command == 3:  # can duplicate video frames
        c.cast(data, c.POINTER(c.c_bool))[0] = True
        return True
    if command == 17:  # variable update
        c.cast(data, c.POINTER(c.c_bool))[0] = False
        return True
    return command in (11, 16, 18, 35)  # input descriptions/options/controller info

@CB(None, c.c_void_p, c.c_uint, c.c_uint, c.c_size_t)
def video(data, w, h, stride):
    global pixels, width, height, pitch
    if data:
        width, height, pitch = w, h, stride
        pixels = c.string_at(data, h * stride)

@CB(None, c.c_int16, c.c_int16)
def audio(left, right):
    pass

@CB(c.c_size_t, c.c_void_p, c.c_size_t)
def audio_batch(data, frames):
    return frames

@CB(None)
def poll():
    pass

@CB(c.c_int16, c.c_uint, c.c_uint, c.c_uint, c.c_uint)
def input_state(port, device, index, button):
    return int(port == 0 and device == 1 and button in buttons)

for name, callback in [('environment', environment), ('video_refresh', video),
                       ('audio_sample', audio), ('audio_sample_batch', audio_batch),
                       ('input_poll', poll), ('input_state', input_state)]:
    fn = getattr(CORE, 'retro_set_' + name)
    fn.argtypes = [type(callback)]
    fn(callback)
CORE.retro_init()
CORE.retro_load_game.argtypes = [c.POINTER(Game)]
CORE.retro_load_game.restype = c.c_bool
ROM = ROOT / 'build' / 'collisioncube.32x'
path = str(ROM).encode()
rom = ROM.read_bytes()
assert len(rom) == 0x40000
buffer = c.create_string_buffer(rom)
game = Game(path, c.cast(buffer, c.c_void_p), len(rom), None)
assert CORE.retro_load_game(c.byref(game)), 'ROM load failed'
nm = subprocess.check_output([
    'C:/32X_Toolchain/sh2/bin/sh-elf-nm.exe', str(ROOT / 'build/collisioncube.elf')], text=True)
state = int(next(line.split()[0] for line in nm.splitlines()
                 if line.endswith(' _app_state')), 16)

def frame(count=1, pad=()):
    global buttons
    buttons = set(pad)
    for _ in range(count):
        CORE.retro_run()

def value(offset):
    address, length = maps[0x06000000]
    pos = state - 0x06000000 + offset
    assert address and 0 <= pos <= length - 4
    a, b = struct.unpack('<HH', c.string_at(address + pos, 4))
    return c.c_int32((a << 16) | b).value

# app_state (src/main.cpp) の並び
FRAMES, SCENE, CUBES, PAUSED, FPS, HITS, STEPS, DROPPED, CONTACTS, ASLEEP = range(0, 40, 4)
# libretro のボタン番号
MD_A, MD_B, MD_C, START, UP, LEFT = 1, 0, 8, 3, 4, 6

def press(button):
    frame(12, (button,))
    frame(12)

def rows(first, last):
    return pixels[first * pitch:last * pitch]

def save(name):
    """画面を PNG で保存する"""
    raw = bytearray()
    for row in range(height):
        raw.append(0)
        for col in range(width):
            if pixel_format == 1:
                v = struct.unpack_from('<I', pixels, row*pitch+col*4)[0]
                raw.extend(((v>>16)&255, (v>>8)&255, v&255))
            else:
                v = struct.unpack_from('<H', pixels, row*pitch+col*2)[0]
                shift, green = (11, 63) if pixel_format == 2 else (10, 31)
                raw.extend((((v>>shift)&31)*255//31, ((v>>5)&green)*255//green, (v&31)*255//31))
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    (OUT/f'{name}.png').write_bytes(b'\x89PNG\r\n\x1a\n' +
        chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)) +
        chunk(b'IDAT', zlib.compress(bytes(raw))) + chunk(b'IEND', b''))

def red_pixels():
    """赤い立方体の色 (赤が強く、緑と青が弱い) のピクセル数"""
    count = 0
    for row in range(24, 200):
        for col in range(width):
            if pixel_format == 1:
                v = struct.unpack_from('<I', pixels, row*pitch+col*4)[0]
                r, g, b = (v>>16)&255, (v>>8)&255, v&255
            else:
                v = struct.unpack_from('<H', pixels, row*pitch+col*2)[0]
                shift, green = (11, 63) if pixel_format == 2 else (10, 31)
                r, g, b = ((v>>shift)&31)*8, ((v>>5)&green)*(4 if green == 63 else 8), (v&31)*8
            count += r > 80 and r > 2 * g and r > 2 * b
    return count

def measure(name, seconds, shots=()):
    """1 秒ごとの fps の最小と平均を表示する"""
    rates = []
    for second in range(seconds):
        before = value(FRAMES)
        for tenth in range(10):
            frame(6)
            if second * 10 + tenth in shots:
                save(f'{name}-{second * 10 + tenth:03}')
        rates.append(value(FRAMES) - before)
    print(f'{name:8} fps min {min(rates)} avg {sum(rates) / len(rates):.1f}  hits {value(HITS)}'
          f'  contacts {value(CONTACTS)}  dropped {value(DROPPED)}  cubes {value(CUBES)}')
    assert min(rates) >= 10, 'Too slow'

try:
    while 0x06000000 not in maps or value(FRAMES) < 1:
        frame()
    assert value(SCENE) == 0 and value(CUBES) == 8
    measure('rain', 6, (3, 8, 12, 16, 22, 55))
    assert value(HITS) > 5, 'No collisions'
    assert red_pixels() > 100, 'Cubes are not drawn'
    press(MD_C)
    assert value(SCENE) == 1 and value(CUBES) == 7
    measure('tower', 6, (0, 3, 5, 7, 10, 55))
    press(MD_C)
    assert value(SCENE) == 2
    measure('clash', 5, (0, 2, 4, 8, 45))
    for _ in range(4):
        press(MD_A)
    assert value(CUBES) == 10, 'Throw failed'
    measure('throw', 3, (0, 4, 20))
    press(MD_B)
    measure('blast', 4, (0, 6, 12))
    # 放置すると静止し、その後ひとりでに跳ね始める
    for limit in range(1200):
        frame()
        if value(ASLEEP):
            break
    assert value(ASLEEP), 'Never settles'
    frame(150)
    assert not value(ASLEEP), 'Auto blast failed'
    press(START)
    frame(30)
    assert value(PAUSED) == 1
    still, steps = rows(24, 200), value(STEPS)
    frame(60)
    assert rows(24, 200) == still and value(STEPS) == steps, 'Moved while paused'
    frame(40, (LEFT, UP))
    frame(20)
    assert rows(24, 200) != still, 'Camera failed'
    save('camera')
    press(START)
    assert value(PAUSED) == 0
    print(f'PASS: PicoDrive without console BIOS ({width}x{height})')
finally:
    CORE.retro_unload_game()
    CORE.retro_deinit()
