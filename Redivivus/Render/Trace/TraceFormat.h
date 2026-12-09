// Render traces: the calls D2gfx makes on the renderer table (D2RendererFunctionsStrc), recorded
// with the data they point at, so a frame can be drawn again without the game or its data. The
// recorder wraps the table (TraceRecorder.cpp), the replay drives any renderer with a trace and
// writes or compares the frames (TraceReplay.cpp), and TraceSynth.cpp writes a trace of its own
// for the tests. Format and use: Redivivus/Render/Trace/README.md.
//
// The file: the 8-byte magic, a u32 version, a u32 of flags (0), then records. A record is a u8
// op, a u32 payload length and the payload. Integers are little-endian; the payloads hold no
// pointers. Data a call points at (a sprite frame, a tile, a palette, a table) is a blob: written
// once, before the first record that names it, and named by its 64-bit content hash.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace Redivivus::Render::Trace {

constexpr char kMagic[8] = {'D', '2', 'R', 'T', 'R', 'A', 'C', 'E'};
constexpr uint32_t kVersion = 1;

// The ops below 0x40 are the renderer table's slots, by byte offset / 4 in the 32-bit layout
// (D2gfx.public.h): op N is the slot at offset N * 4.
enum Op : uint8_t {
    OP_RELEASE = 0x08 / 4,
    OP_CREATE_WINDOW = 0x0C / 4,
    OP_DESTROY_WINDOW = 0x10 / 4,
    OP_END_CUTSCENE = 0x14 / 4,
    OP_BEGIN_SCENE = 0x18 / 4,
    OP_END_SCENE1 = 0x1C / 4,
    OP_END_SCENE2 = 0x20 / 4,
    OP_RESIZE_WINDOW = 0x24 / 4,
    OP_GET_BACK_BUFFER = 0x28 / 4,
    OP_ACTIVATE_WINDOW = 0x2C / 4,
    OP_SET_OPTION = 0x30 / 4,
    OP_BEGIN_CUTSCENE = 0x34 / 4,
    OP_PLAY_CUTSCENE = 0x38 / 4,
    OP_DECODE_SMACKER = 0x40 / 4,
    OP_PLAY_SMACKER = 0x44 / 4,
    OP_CLOSE_SMACKER = 0x48 / 4,
    OP_UPDATE_SCALE_FACTOR = 0x54 / 4,
    OP_SET_GAMMA = 0x58 / 4,
    OP_SET_PERSPECTIVE_SCALE = 0x60 / 4,
    OP_SET_DEFAULT_PERSPECTIVE_FACTOR = 0x6C / 4,
    OP_SET_PALETTE = 0x70 / 4,
    OP_SET_PALETTE_TABLE = 0x74 / 4,
    OP_SET_GLOBAL_LIGHT = 0x78 / 4,
    OP_DRAW_GROUND_TILE = 0x7C / 4,
    OP_DRAW_PERSPECTIVE_IMAGE = 0x80 / 4,
    OP_DRAW_IMAGE = 0x84 / 4,
    OP_DRAW_SHIFTED_IMAGE = 0x88 / 4,
    OP_DRAW_VERTICAL_CROP_IMAGE = 0x8C / 4,
    OP_DRAW_SHADOW = 0x90 / 4,
    OP_DRAW_IMAGE_FAST = 0x94 / 4,
    OP_DRAW_CLIPPED_IMAGE = 0x98 / 4,
    OP_DRAW_WALL_TILE = 0x9C / 4,
    OP_DRAW_TRANS_WALL_TILE = 0xA0 / 4,
    OP_DRAW_SHADOW_TILE = 0xA4 / 4,
    OP_DRAW_RECT = 0xA8 / 4,
    OP_DRAW_RECT_EX = 0xAC / 4,
    OP_DRAW_SOLID_RECT = 0xB0 / 4,
    OP_DRAW_SOLID_SQUARE = 0xB4 / 4,
    OP_DRAW_SOLID_RECT_EX = 0xB8 / 4,
    OP_DRAW_SOLID_RECT_ALPHA = 0xBC / 4,
    OP_DRAW_LINE = 0xC0 / 4,
    OP_CLEAR_SCREEN = 0xC4 / 4,
    OP_DRAW_STRING = 0xC8 / 4,
    OP_DRAW_LIGHT = 0xCC / 4,
    OP_DEBUG_FILL_BACK_BUFFER = 0xD0 / 4,
    OP_CLEAR_CACHES = 0xD4 / 4,

    // Not slots.
    OP_BLOB = 0x40,           // u64 hash, u32 kind, the bytes
    OP_PALETTE_TABLES = 0x41, // u8 bCall (1: a SetPaletteTable call, 0: content changed since), 72 x u64 (0: none)
    OP_SETTINGS = 0x42,       // the D2GfxSettingsStrc the renderer was given, as 6 x i32, when it changes
    OP_INFO = 0x43,           // u32 renderer mode, u32 windowed: written once, when the recorder starts
};

enum BlobKind : uint32_t {
    BLOB_PALETTE = 1,     // 256 PALETTEENTRY (R, G, B, flags)
    BLOB_TABLE = 2,       // one of the 72 palette tables (its size by index, kPaletteTableSizes)
    BLOB_REMAP = 3,       // a 256-byte remap passed with a draw
    BLOB_SPRITE = 4,      // a DC6 frame: i32 flip, width, height, offset x, offset y, u32 length, the RLE rows
    BLOB_TILE = 5,        // a tile and its subtiles (TraceRecorder.cpp, WriteTile)
    BLOB_LIGHT_GRID = 6,  // DrawGroundTile's 8x8 D2GfxLightExStrc grid, 64 x 12 bytes
    BLOB_WALL_LIGHT = 7,  // DrawWallTile's column lights, 8 x u32
    BLOB_LIGHT_MAP = 8,   // DrawLight's light map buffer, 4096 x u32
    BLOB_LIGHT_CELLS = 9, // DrawLight's cell grid, 2304 x 8 bytes
};

constexpr int kPaletteTableCount = 72;

// The sizes of the 72 tables D2WinPalette.cpp hands D2gfx (D2WINPALETTE_LoadPalettes): 0-2 the
// 256x256 blend planes, 3-64 256-byte tables (gamma, data, transpose), 65-67 the 64 KiB act
// palettes, 68 the units', 69 the 39-byte index counter, 70-71 the menu's.
inline uint32_t PaletteTableSize(int nIndex) {
    if (nIndex <= 2) {
        return 0x10000;
    }
    if (nIndex <= 64) {
        return 0x100;
    }
    if (nIndex <= 67) {
        return 0x10000;
    }
    if (nIndex == 69) {
        return 39;
    }
    return 0x100;
}

constexpr uint32_t kSpriteHeaderSize = 24;
constexpr int kLightGridEntries = 64;
constexpr int kLightExSize = 12;
constexpr int kWallLightEntries = 8;
constexpr int kLightMapEntries = 4096;
constexpr int kLightCellEntries = 2304;
constexpr int kLightCellSize = 8;

// The settings fields, in D2GfxSettingsStrc order.
constexpr int kSettingsFields = 6;

// FNV-1a, 64-bit; 0 is kept to mean "no blob".
inline uint64_t HashBytes(const void * pData, size_t nSize, uint64_t nSeed = 0) {
    uint64_t h = 0xcbf29ce484222325ull ^ nSeed;
    const uint8_t * p = (const uint8_t *)pData;
    for (size_t i = 0; i < nSize; i++) {
        h ^= p[i];
        h *= 0x100000001b3ull;
    }
    return h ? h : 1;
}

class Writer {
public:
    std::vector<uint8_t> b;
    void U8(uint8_t v) { b.push_back(v); }
    void U16(uint16_t v) { Raw(&v, 2); }
    void U32(uint32_t v) { Raw(&v, 4); }
    void I32(int32_t v) { Raw(&v, 4); }
    void U64(uint64_t v) { Raw(&v, 8); }
    void Raw(const void * p, size_t n) {
        const uint8_t * q = (const uint8_t *)p;
        b.insert(b.end(), q, q + n);
    }
    void Str(const char * s) {
        uint32_t n = (uint32_t)strlen(s);
        U32(n);
        Raw(s, n);
    }
};

class Reader {
public:
    const uint8_t * p;
    const uint8_t * end;
    bool bOk = true;
    Reader(const uint8_t * pBegin, size_t n) : p(pBegin), end(pBegin + n) {}
    bool Take(void * pOut, size_t n) {
        if ((size_t)(end - p) < n) {
            bOk = false;
            memset(pOut, 0, n);
            return false;
        }
        memcpy(pOut, p, n);
        p += n;
        return true;
    }
    uint8_t U8() { uint8_t v; Take(&v, 1); return v; }
    uint16_t U16() { uint16_t v; Take(&v, 2); return v; }
    uint32_t U32() { uint32_t v; Take(&v, 4); return v; }
    int32_t I32() { int32_t v; Take(&v, 4); return v; }
    uint64_t U64() { uint64_t v; Take(&v, 8); return v; }
    const uint8_t * Bytes(size_t n) {
        if ((size_t)(end - p) < n) {
            bOk = false;
            return nullptr;
        }
        const uint8_t * q = p;
        p += n;
        return q;
    }
    std::string Str() {
        uint32_t n = U32();
        const uint8_t * q = Bytes(n);
        return q ? std::string((const char *)q, n) : std::string();
    }
};

const char * OpName(uint8_t nOp);

} // namespace Redivivus::Render::Trace
