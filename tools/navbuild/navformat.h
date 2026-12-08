// The walking map file format, shared by navbuild and the mod (see nav.h for how it is made).
#pragma once
#include <cstdint>

#pragma pack(push, 1)
struct NavHeader {
    char magic[4];       // "GNAV"
    uint32_t version;    // 2: body is LZMS of counts, height deltas (low bytes, high bytes), flags, links (4 byte planes)
    uint32_t baseId;     // the map file's id
    float rect[4];       // the map's rectangle (world inches)
    float x0, y0, cell;  // grid origin and cell size (inches)
    uint32_t w, h;       // columns across and down
    uint32_t nodes;
    uint32_t coarse;     // coarse block size in cells
    uint32_t cw, chh;    // coarse blocks across and down
    uint32_t bodyRaw, bodyPacked;
    uint32_t walkable, swim, components, mainComponent;  // statistics
};
struct NavNode {
    int16_t h;       // floor height (up), kHeightUnit inches
    uint8_t flags;   // NF_*
    uint8_t pad;
    uint32_t links;  // 4 bits per direction (N NE E SE S SW W NW): node index in that column + 1, 0 none
};
#pragma pack(pop)

enum : uint8_t { NF_SWIM = 1, NF_SHALLOW = 2, NF_EDGE = 4, NF_CLIFF = 8, NF_DROP = 16, NF_JUMP = 32 };  // NF_JUMP: a route's landing (not in files)
static const float kHeightUnit = 4.0f;  // inches
