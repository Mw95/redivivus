// A render trace made of synthetic data, for the tests: no game data is needed to write or replay
// it. It reaches every drawing slot the software renderer implements: isometric floor tiles flat
// and corner-lit, RLE wall tiles plain, lit and translucent, a sprite in each draw mode, with gamma,
// a remap, a palette shift, a vertical crop, a clip rectangle and its shadow, and the primitives.
// Partway through it changes the palette and the tables' contents, as the game does between acts.
//
//   diablo2 --synth-trace <file>
#include "Redivivus/Render/Trace/TraceFormat.h"

#include <cstdio>
#include <unordered_set>

namespace Redivivus::Render::Trace {

namespace {

class TraceFile {
public:
    FILE * f = nullptr;
    std::unordered_set<uint64_t> emitted;

    bool Open(const char * szPath) {
        f = fopen(szPath, "wb");
        if (!f) {
            return false;
        }
        fwrite(kMagic, 1, sizeof(kMagic), f);
        uint32_t a[2] = {kVersion, 0};
        fwrite(a, 4, 2, f);
        return true;
    }
    void Emit(uint8_t nOp, const Writer & w) {
        uint32_t n = (uint32_t)w.b.size();
        fputc(nOp, f);
        fwrite(&n, 4, 1, f);
        fwrite(w.b.data(), 1, n, f);
    }
    void Ints(uint8_t nOp, std::initializer_list<int32_t> an) {
        Writer w;
        for (int32_t n : an) {
            w.I32(n);
        }
        Emit(nOp, w);
    }
    uint64_t Blob(BlobKind eKind, const std::vector<uint8_t> & data) {
        uint64_t h = HashBytes(data.data(), data.size(), eKind);
        if (emitted.insert(h).second) {
            Writer w;
            w.U64(h);
            w.U32(eKind);
            w.Raw(data.data(), data.size());
            Emit(OP_BLOB, w);
        }
        return h;
    }
};

// ---- the data ----

// The palette: index 0 black, then a 6x6x6 colour cube (its channel order by variant, so a
// palette change moves every colour), then a grey ramp. Dense enough that the tables below, built
// as the game's .pl2 tables are (each entry the nearest colour to an RGB result), stay close to
// that RGB result: the GPU renderer, which blends in RGB, is compared against them.
std::vector<uint8_t> MakePalette(int nVariant) {
    std::vector<uint8_t> p(256 * 4, 0);
    for (int i = 1; i < 256; i++) {
        uint8_t c[3];
        if (i <= 216) {
            int n = i - 1;
            c[0] = (uint8_t)(n % 6 * 51);
            c[1] = (uint8_t)(n / 6 % 6 * 51);
            c[2] = (uint8_t)(n / 36 * 51);
        } else {
            c[0] = c[1] = c[2] = (uint8_t)((i - 216) * 255 / 39);
        }
        for (int k = 0; k < 3; k++) {
            p[(size_t)i * 4 + (size_t)k] = c[(k + nVariant) % 3];
        }
    }
    return p;
}

uint8_t Nearest(const std::vector<uint8_t> & pal, int r, int g, int b) {
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    int nBest = 0x7FFFFFFF;
    int nIndex = 0;
    for (int i = 0; i < 256; i++) {
        int dr = pal[(size_t)i * 4] - r;
        int dg = pal[(size_t)i * 4 + 1] - g;
        int db = pal[(size_t)i * 4 + 2] - b;
        int d = dr * dr + dg * dg + db * db;
        if (d < nBest) {
            nBest = d;
            nIndex = i;
        }
    }
    return (uint8_t)nIndex;
}

// Table nIndex for the palette of variant nPalette, laid out as the game's .pl2 file has them
// (D2WinPalette.cpp): 0-2 the 75%, 50% and 25% blends, 3-34 the 32 light levels, 35-50 the
// inverse colours, 51 the selection shift, 52-64 the text colour shifts, 65 additive, 66
// multiplicative, 67 the larger component, 68 darkened, 69 the 39 bytes of text colours, 70 the
// brightened menu and 71 the red tones. A 256x256 table is indexed [src + dst * 256]. nVariant
// changes the remaps (the light levels are tinted), never the blends.
std::vector<uint8_t> MakeTable(int nIndex, int nPalette, int nVariant) {
    std::vector<uint8_t> pal = MakePalette(nPalette);
    uint32_t nSize = PaletteTableSize(nIndex);
    std::vector<uint8_t> t(nSize);
    auto blend = [&](auto fn) {
        // [src + dst * 256]: the nearest colour to fn of the two, channel by channel.
        for (int d = 0; d < 256; d++) {
            for (int s = 0; s < 256; s++) {
                int c[3];
                for (int k = 0; k < 3; k++) {
                    c[k] = fn((int)pal[(size_t)s * 4 + (size_t)k], (int)pal[(size_t)d * 4 + (size_t)k]);
                }
                t[(size_t)d * 256 + (size_t)s] = Nearest(pal, c[0], c[1], c[2]);
            }
        }
    };
    auto remap = [&](auto fn) {
        for (int i = 0; i < 256; i++) {
            int c[3];
            for (int k = 0; k < 3; k++) {
                c[k] = fn((int)pal[(size_t)i * 4 + (size_t)k], k);
            }
            t[(size_t)i] = Nearest(pal, c[0], c[1], c[2]);
        }
    };
    if (nIndex <= 2) {
        int nWeight = 3 - nIndex; // quarters of the source: 75%, 50%, 25%
        blend([&](int s, int d) { return (s * nWeight + d * (4 - nWeight) + 2) / 4; });
    } else if (nIndex <= 34) {
        int nLevel = nIndex - 3;
        remap([&](int c, int k) { return c * nLevel / 31 + (nVariant && k == 0 ? nLevel : 0); });
    } else if (nIndex <= 50) {
        remap([&](int c, int k) { return 255 - c + (nIndex - 35) * (k == 1 ? 4 : 0); });
    } else if (nIndex == 65) {
        blend([](int s, int d) { return s + d; });
    } else if (nIndex == 66) {
        blend([](int s, int d) { return s * d / 255; });
    } else if (nIndex == 67) {
        blend([](int s, int d) { return s > d ? s : d; });
    } else if (nIndex == 68) {
        remap([](int c, int) { return c / 2; });
    } else if (nIndex == 70) {
        remap([](int c, int) { return c * 170 / 100; });
    } else if (nIndex == 71) {
        remap([](int c, int k) { return k == 0 ? c : 0; });
    } else {
        // 51-64 and 69: remaps with no colour meaning (a renderer looks them up, never blends).
        for (uint32_t i = 0; i < nSize; i++) {
            t[i] = (uint8_t)(i * 5 + nIndex * 11 + nVariant);
        }
    }
    return t;
}

// A DC6 frame: width x height, a disc with a ring, rows bottom first.
std::vector<uint8_t> MakeSprite(int nWidth, int nHeight, int nOffsetX, int nOffsetY, int nColorBase) {
    std::vector<uint8_t> rle;
    for (int y = nHeight - 1; y >= 0; y--) {
        int nX = 0;
        while (nX < nWidth) {
            auto inside = [&](int x) {
                int dx = 2 * x - nWidth + 1;
                int dy = 2 * y - nHeight + 1;
                return dx * dx * nHeight * nHeight + dy * dy * nWidth * nWidth <= nWidth * nWidth * nHeight * nHeight;
            };
            int nStart = nX;
            while (nX < nWidth && !inside(nX)) {
                nX++;
            }
            if (nX >= nWidth) {
                break;
            }
            for (int nSkip = nX - nStart; nSkip > 0;) {
                int n = nSkip > 0x7F ? 0x7F : nSkip;
                rle.push_back((uint8_t)(0x80 | n));
                nSkip -= n;
            }
            std::vector<uint8_t> run;
            while (nX < nWidth && inside(nX) && run.size() < 0x7F) {
                int dx = 2 * nX - nWidth + 1;
                int dy = 2 * y - nHeight + 1;
                int r2 = dx * dx + dy * dy;
                run.push_back((uint8_t)(nColorBase + (r2 / 37) % 96));
                nX++;
            }
            rle.push_back((uint8_t)run.size());
            rle.insert(rle.end(), run.begin(), run.end());
        }
        rle.push_back(0x80);
    }
    Writer w;
    w.I32(0);
    w.I32(nWidth);
    w.I32(nHeight);
    w.I32(nOffsetX);
    w.I32(nOffsetY);
    w.U32((uint32_t)rle.size());
    w.Raw(rle.data(), rle.size());
    return w.b;
}

// The 32x15 isometric block: rows of 4, 8 .. 32 .. 8, 4 pixels, 256 in all.
std::vector<uint8_t> MakeIsoBlock(int nColorBase) {
    static const int kWidths[15] = {4, 8, 12, 16, 20, 24, 28, 32, 28, 24, 20, 16, 12, 8, 4};
    std::vector<uint8_t> px;
    for (int y = 0; y < 15; y++) {
        for (int x = 0; x < kWidths[y]; x++) {
            px.push_back((uint8_t)(nColorBase + ((x / 4 + y) & 7) * 6));
        }
    }
    return px;
}

// A 32x32 RLE wall block: per row (gap, count, pixels...), (0, 0) ends the row.
std::vector<uint8_t> MakeRleBlock(int nColorBase, int nPhase) {
    std::vector<uint8_t> px;
    for (int y = 0; y < 32; y++) {
        int nGap = (y + nPhase) % 6;
        int nCount = 32 - nGap - ((y * 3) % 5);
        px.push_back((uint8_t)nGap);
        px.push_back((uint8_t)nCount);
        for (int x = 0; x < nCount; x++) {
            px.push_back((uint8_t)(nColorBase + (((x + nGap) / 4 + y / 4) & 1) * 30 + y));
        }
        px.push_back(0);
        px.push_back(0);
    }
    return px;
}

struct SubTile {
    int nX, nY, nLo, nHi, nFormat;
    std::vector<uint8_t> px;
};

std::vector<uint8_t> MakeTile(int nIndex, int nWidth, int nHeight, const std::vector<SubTile> & subs) {
    Writer w;
    w.I32(0);            // nDirection
    w.U16(0);            // nRoofHeight
    w.U16(0);            // nFlags
    w.I32(nHeight);
    w.I32(nWidth);
    w.I32(0);            // nHeightToBottom
    w.I32(0);            // nOrientation
    w.I32(nIndex);
    w.I32(0);            // nSubIndex
    w.I32(0);            // nFrame_Rarity
    w.I32(0);            // transparent colour
    uint8_t aFlags[25] = {};
    w.Raw(aFlags, sizeof(aFlags));
    w.U8(0);
    w.I32((int32_t)subs.size());
    for (const SubTile & s : subs) {
        w.U16((uint16_t)s.nX);
        w.U16((uint16_t)s.nY);
        w.U8((uint8_t)s.nLo);
        w.U8((uint8_t)s.nHi);
        w.U16((uint16_t)s.nFormat);
        w.U16((uint16_t)s.px.size());
        w.U8(0);
        w.U8(0);
        w.U16(0);
        w.U32((uint32_t)s.px.size());
        w.Raw(s.px.data(), s.px.size());
    }
    return w.b;
}

// A floor tile: 5x5 isometric blocks, block (x, y) light-grid cell (x, y).
std::vector<uint8_t> MakeFloorTile(int nColorBase) {
    std::vector<SubTile> subs;
    for (int y = 0; y < 5; y++) {
        for (int x = 0; x < 5; x++) {
            subs.push_back(SubTile{(x - y) * 16 + 64, (x + y) * 8, x, y, 1, MakeIsoBlock(nColorBase + (x + y) % 3 * 2)});
        }
    }
    return MakeTile(1, 160, 80, subs);
}

// A wall tile: 5 columns of 4 RLE blocks, built upwards from the tile's foot.
std::vector<uint8_t> MakeWallTile(int nColorBase) {
    std::vector<SubTile> subs;
    for (int x = 0; x < 5; x++) {
        for (int y = 0; y < 4; y++) {
            subs.push_back(SubTile{x * 32, -32 * (y + 1), x, y, 0, MakeRleBlock(nColorBase + x * 3, x + y)});
        }
    }
    return MakeTile(2, 160, 128, subs);
}

// The 8x8 light grid DrawGroundTile reads: intensity per cell, a gradient that moves with the frame.
std::vector<uint8_t> MakeLightGrid(int nFrame, bool bFlat) {
    std::vector<uint8_t> g((size_t)kLightGridEntries * kLightExSize, 0);
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            uint8_t * p = &g[(size_t)(y * 8 + x) * kLightExSize];
            int n = bFlat ? 200 : 60 + ((x * 23 + y * 17 + nFrame * 9) % 190);
            p[0] = (uint8_t)n;
            p[1] = p[2] = p[3] = 255;
        }
    }
    return g;
}

std::vector<uint8_t> MakeWallLight(int nBase, int nStep) {
    std::vector<uint8_t> l((size_t)kWallLightEntries * 4, 0);
    for (int i = 0; i < kWallLightEntries; i++) {
        int n = nBase + i * nStep;
        l[(size_t)i * 4] = (uint8_t)(n < 0 ? 0 : n > 255 ? 255 : n);
        l[(size_t)i * 4 + 1] = l[(size_t)i * 4 + 2] = l[(size_t)i * 4 + 3] = 255;
    }
    return l;
}

void WriteSpriteRef(Writer & w, uint64_t h, uint64_t nIdentity) {
    w.U64(h);
    w.U64(nIdentity);
    w.I32(0);  // frame
    w.U8(0);   // flags
    w.U8(0);   // component
    w.I32(1);  // unit type
    w.I32(0);  // class
    w.I32(0);  // mode
    w.I32(0);  // direction
    w.U32(0);  // render flags
}

} // namespace

int SynthMain(const char * szPath) {
    TraceFile t;
    if (!t.Open(szPath)) {
        fprintf(stderr, "synth-trace: cannot write %s\n", szPath);
        return 1;
    }
    {
        Writer w;
        w.U32(2); // the software renderer's mode
        w.U32(1); // windowed
        t.Emit(OP_INFO, w);
    }
    {
        Writer w;
        w.I32(8);
        w.U64(1);
        t.Emit(OP_SET_OPTION, w);
    }
    t.Ints(OP_CREATE_WINDOW, {2}); // 800x600
    t.Ints(OP_SETTINGS, {0, 1, 0, 0x9b, 0, 1});

    auto palette = [&](int nVariant) {
        Writer w;
        w.U64(t.Blob(BLOB_PALETTE, MakePalette(nVariant)));
        t.Emit(OP_SET_PALETTE, w);
    };
    auto tables = [&](bool bCall, int nPalette, int nVariant) {
        Writer w;
        w.U8(bCall ? 1 : 0);
        for (int i = 0; i < kPaletteTableCount; i++) {
            w.U64(t.Blob(BLOB_TABLE, MakeTable(i, nPalette, nVariant)));
        }
        t.Emit(OP_PALETTE_TABLES, w);
    };
    palette(0);
    tables(true, 0, 0);
    t.Ints(OP_SET_GLOBAL_LIGHT, {255, 255, 255});

    uint64_t hBall = t.Blob(BLOB_SPRITE, MakeSprite(48, 64, -24, 0, 0x20));
    uint64_t hSmall = t.Blob(BLOB_SPRITE, MakeSprite(20, 14, 0, 0, 0x90));
    uint64_t hFloor = t.Blob(BLOB_TILE, MakeFloorTile(0x40));
    uint64_t hWall = t.Blob(BLOB_TILE, MakeWallTile(0x60));
    std::vector<uint8_t> remap(256);
    for (int i = 0; i < 256; i++) {
        remap[(size_t)i] = (uint8_t)(255 - i);
    }
    uint64_t hRemap = t.Blob(BLOB_REMAP, remap);

    const int kFrames = 6;
    for (int f = 0; f < kFrames; f++) {
        if (f == 3) {
            // A new act: its palette and the tables made for it, as D2WINPAL_LoadPaletteFiles loads them.
            palette(1);
            tables(true, 1, 0);
        }
        if (f == 4) {
            tables(false, 1, 7); // the contents change, no call: the renderer reads them as they are
        }
        t.Ints(OP_BEGIN_SCENE, {1, 0, 0, 0});
        t.Ints(OP_CLEAR_SCREEN, {0});

        // The floor: a 3x3 diamond of tiles, flat-lit at the top, corner-lit below.
        for (int ty = 0; ty < 3; ty++) {
            for (int tx = 0; tx < 3; tx++) {
                Writer w;
                w.U64(hFloor);
                w.U64(0x1000 + (uint64_t)(ty * 3 + tx));
                w.U64(t.Blob(BLOB_LIGHT_GRID, MakeLightGrid(f, ty == 0)));
                w.I32(220 + (tx - ty) * 80 + 0x50);
                w.I32(150 + (tx + ty) * 40);
                w.I32(tx);
                w.I32(ty);
                w.U8(0xFF);
                w.I32(0);
                w.U64(0);
                t.Emit(OP_DRAW_GROUND_TILE, w);
            }
        }

        // The walls: plain, lit with a slope, translucent.
        struct {
            uint8_t nOp;
            int nX, nY, nLightBase, nLightStep, nAlpha;
        } aWalls[3] = {
            {OP_DRAW_WALL_TILE, 40, 330, 255, 0, 0},
            {OP_DRAW_WALL_TILE, 40, 480, 40 + f * 10, 30, 0},
            {OP_DRAW_TRANS_WALL_TILE, 600, 480, 255, 0, 0x80},
        };
        for (auto & wall : aWalls) {
            Writer w;
            w.U64(hWall);
            w.U64(0x2000);
            w.I32(wall.nX);
            w.I32(wall.nY);
            w.U64(t.Blob(BLOB_WALL_LIGHT, MakeWallLight(wall.nLightBase, wall.nLightStep)));
            w.I32(0);
            w.I32(wall.nAlpha);
            t.Emit(wall.nOp, w);
        }

        // The sprite in each draw mode along a row, gamma on the second row.
        for (int nMode = 0; nMode <= 7; nMode++) {
            Writer w;
            WriteSpriteRef(w, hBall, 0x3000 + (uint64_t)nMode);
            w.I32(220 + nMode * 64 + f * 3);
            w.I32(560);
            w.U32(0xFF);
            w.I32(nMode);
            w.U64(nMode == 5 ? hRemap : 0);
            t.Emit(OP_DRAW_IMAGE, w);
        }
        for (int i = 0; i < 4; i++) {
            Writer w;
            WriteSpriteRef(w, hSmall, 0x3100 + (uint64_t)i);
            w.I32(560 + i * 30);
            w.I32(60);
            w.U32((uint32_t)(i * 64));
            w.I32(5);
            w.U64(0);
            t.Emit(OP_DRAW_IMAGE, w);
        }
        {
            Writer w;
            WriteSpriteRef(w, hBall, 0x3200);
            w.I32(600);
            w.I32(160);
            w.U32(0xFF);
            w.I32(5);
            w.I32(1 + f % 12);
            t.Emit(OP_DRAW_SHIFTED_IMAGE, w);
        }
        {
            Writer w;
            WriteSpriteRef(w, hBall, 0x3300);
            w.I32(680);
            w.I32(160);
            w.I32(8 + f * 2);
            w.I32(30);
            w.I32(5);
            t.Emit(OP_DRAW_VERTICAL_CROP_IMAGE, w);
        }
        {
            Writer w;
            WriteSpriteRef(w, hBall, 0x3400);
            w.I32(740);
            w.I32(160);
            w.U8(1);
            w.I32(-10);
            w.I32(-50);
            w.I32(14);
            w.I32(-8);
            w.I32(5);
            t.Emit(OP_DRAW_CLIPPED_IMAGE, w);
        }
        {
            Writer w;
            WriteSpriteRef(w, hBall, 0x3500);
            w.I32(500 + f * 4);
            w.I32(420);
            t.Emit(OP_DRAW_SHADOW, w);
        }
        {
            Writer w;
            WriteSpriteRef(w, hBall, 0x3600);
            w.I32(500 + f * 4);
            w.I32(420);
            w.U32(0xFF);
            w.I32(5);
            w.I32(0);
            w.U64(hRemap);
            t.Emit(OP_DRAW_PERSPECTIVE_IMAGE, w);
        }

        // The primitives.
        t.Ints(OP_DRAW_SOLID_RECT, {10, 10, 90, 40, 0x31});
        t.Ints(OP_DRAW_RECT, {100, 10, 180, 40, 0x52});
        t.Ints(OP_DRAW_RECT_EX, {190, 10, 270, 40, 0x73});
        for (int nMode = 0; nMode <= 6; nMode++) {
            t.Ints(OP_DRAW_SOLID_RECT_EX, {10 + nMode * 40, 50, 45 + nMode * 40, 90, 0xA0 + nMode * 4, nMode});
        }
        t.Ints(OP_DRAW_SOLID_RECT_ALPHA, {300, 10, 380, 90, 0x00FF8040, 0x80});
        t.Ints(OP_DRAW_SOLID_SQUARE, {420, 40, 6, 0xC4});
        for (int i = 0; i < 6; i++) {
            t.Ints(OP_DRAW_LINE, {450, 10 + i * 12, 540 + f * 5, 20 + i * 14, 0xD0 + i, 0xFF});
        }

        t.Ints(OP_END_SCENE1, {});
        t.Ints(OP_END_SCENE2, {});
    }
    fclose(t.f);
    fprintf(stderr, "synth-trace: %d frames written to %s\n", kFrames, szPath);
    return 0;
}

} // namespace Redivivus::Render::Trace
