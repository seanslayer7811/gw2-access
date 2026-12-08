// The walking map of one map file: every triangle of the terrain and the physics collision drawn
// into 1 meter columns of solid spans; the tops of spans with room to stand become floor nodes;
// water deep enough to swim becomes swim nodes at its surface; each node keeps which node of each
// neighboring column it leads to (a step up no higher than a character steps, a drop no deeper
// than is safe, room overhead, no invisible wall between), and flags for the edge of a cliff.
//
// File (all little-endian):
//   NavHeader, then the coarse heights (cw*chh pairs of int16, lowest and highest floor of each
//   32 cell block, in kHeightUnit, 0x7fff none), then the compressed body (XPRESS Huffman):
//   u8 node count per column (W*H, row by row from the minimum y), then the nodes in the same
//   order, NavNode each.
#pragma once
#include "map.h"
#define NOMINMAX
#include <windows.h>
#include <compressapi.h>
#include <algorithm>

#include "navformat.h"

static const float kCellIn = 40.0f;        // about 1 meter
static const float kAgentHeight = 76.0f;   // room a character needs overhead (inches)
static const float kClimb = 36.0f;         // highest step up (0.9 m)
static const float kSafeDrop = 100.0f;     // deepest drop taken (2.5 m)
static const float kCliffDrop = 180.0f;    // deeper than this is a cliff edge (4.6 m)
static const float kSwimDepth = 50.0f;     // water deeper than this is swum (1.3 m)
static const float kMaxSlopeCos = 0.64f;   // about 50 degrees
static const int kDX8[8] = {0, 1, 1, 1, 0, -1, -1, -1};
static const int kDY8[8] = {1, 1, 0, -1, -1, -1, 0, 1};

struct Span { float lo, hi; int32_t next; uint8_t walk; };

struct Raster {
    float x0, y0, cs;
    int w, h;
    std::vector<int32_t> head;
    std::vector<Span> pool;
    void Init(float ax, float ay, int aw, int ah, float c) {
        x0 = ax; y0 = ay; w = aw; h = ah; cs = c;
        head.assign((size_t)w * h, -1);
        pool.clear();
        pool.reserve((size_t)w * h * 2);
    }
    // a solid span in a column, merged with the spans it touches; the top keeps the walkable
    // flag of whichever surface is highest (both when they are level)
    void Add(int cx, int cy, float lo, float hi, bool walk) {
        size_t col = (size_t)cy * w + cx;
        int32_t prev = -1, cur = head[col];
        uint8_t wk = walk;
        while (cur >= 0) {
            Span& s = pool[cur];
            if (s.lo > hi + 2) break;
            if (s.hi < lo - 2) { prev = cur; cur = s.next; continue; }
            // overlap: merge into the new one and drop s
            if (fabsf(s.hi - hi) <= 4) wk = wk | s.walk;
            else if (s.hi > hi) wk = s.walk;
            lo = std::min(lo, s.lo);
            hi = std::max(hi, s.hi);
            int32_t nx = s.next;
            if (prev >= 0) pool[prev].next = nx; else head[col] = nx;
            cur = nx;
        }
        Span ns{lo, hi, cur, wk};
        pool.push_back(ns);
        int32_t id = (int32_t)pool.size() - 1;
        if (prev >= 0) pool[prev].next = id; else head[col] = id;
    }
};

// Splits a convex polygon (x, y, up) by a line on one axis.
static void Divide(const std::vector<V3>& in, std::vector<V3>& a, std::vector<V3>& b, float v, int axis) {
    a.clear();
    b.clear();
    size_t n = in.size();
    if (!n) return;
    auto coord = [&](const V3& p) { return axis == 0 ? p.x : p.y; };
    for (size_t i = 0, j = n - 1; i < n; j = i, ++i) {
        float di = v - coord(in[i]), dj = v - coord(in[j]);
        bool ina = di >= 0, inaj = dj >= 0;
        if (ina != inaj) {
            float s = dj / (dj - di);
            V3 p{in[j].x + (in[i].x - in[j].x) * s, in[j].y + (in[i].y - in[j].y) * s, in[j].z + (in[i].z - in[j].z) * s};
            a.push_back(p);
            b.push_back(p);
            if (di > 0) a.push_back(in[i]);
            else if (di < 0) b.push_back(in[i]);
        } else {
            if (di >= 0) { a.push_back(in[i]); if (di != 0) continue; }
            b.push_back(in[i]);
        }
    }
}

// One triangle (x, y, up) into the columns it covers.
static void RasterTri(Raster& r, V3 a, V3 b, V3 c) {
    float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    float len = sqrtf(nx * nx + ny * ny + nz * nz);
    if (len <= 0) return;
    bool walk = fabsf(nz) / len >= kMaxSlopeCos;
    float minx = std::min({a.x, b.x, c.x}), maxx = std::max({a.x, b.x, c.x});
    float miny = std::min({a.y, b.y, c.y}), maxy = std::max({a.y, b.y, c.y});
    int y0 = (int)floorf((miny - r.y0) / r.cs), y1 = (int)floorf((maxy - r.y0) / r.cs);
    int x0 = (int)floorf((minx - r.x0) / r.cs), x1 = (int)floorf((maxx - r.x0) / r.cs);
    if (y1 < 0 || x1 < 0 || y0 >= r.h || x0 >= r.w) return;
    y0 = std::max(y0, 0); y1 = std::min(y1, r.h - 1);
    static thread_local std::vector<V3> in, row, rest, cell, rest2;
    in = {a, b, c};
    for (int y = y0; y <= y1; ++y) {
        float cy = r.y0 + (y + 1) * r.cs;
        Divide(in, row, rest, cy, 1);  // row: y <= cy ... (a: v - coord >= 0 means coord <= v)
        std::swap(in, rest);
        if (row.size() < 3) continue;
        float rminx = row[0].x, rmaxx = row[0].x;
        for (auto& p : row) { rminx = std::min(rminx, p.x); rmaxx = std::max(rmaxx, p.x); }
        int cx0 = std::max(0, (int)floorf((rminx - r.x0) / r.cs)), cx1 = std::min(r.w - 1, (int)floorf((rmaxx - r.x0) / r.cs));
        for (int x = cx0; x <= cx1; ++x) {
            float cxv = r.x0 + (x + 1) * r.cs;
            Divide(row, cell, rest2, cxv, 0);
            std::swap(row, rest2);
            if (cell.size() < 3) continue;
            float lo = cell[0].z, hi = cell[0].z;
            for (auto& p : cell) { lo = std::min(lo, p.z); hi = std::max(hi, p.z); }
            r.Add(x, y, lo, hi, walk);
        }
    }
}

static bool PointInPoly(const std::vector<V2>& poly, float x, float y) {
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if ((poly[i].y > y) != (poly[j].y > y) && x < (poly[j].x - poly[i].x) * (y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x) in = !in;
    return in;
}

static uint32_t g_navBaseId;
struct BuildNode { float h, ceil; uint8_t flags; uint32_t links; };

static bool BuildNav(const MapData& m, const std::string& path, std::string& summary, std::string& err) {
    float x0 = m.rect[0], y0 = m.rect[1];
    int W = (int)ceilf((m.rect[2] - m.rect[0]) / kCellIn), H = (int)ceilf((m.rect[3] - m.rect[1]) / kCellIn);
    if (W <= 0 || H <= 0 || (size_t)W * H > 60000000) { err = "map rectangle out of range"; return false; }
    Raster r;
    r.Init(x0, y0, W, H, kCellIn);
    size_t tris = 0;
    // terrain
    if (!m.heights.empty()) {
        float sx = (m.rect[2] - m.rect[0]) / (m.tcols - 1), sy = (m.rect[3] - m.rect[1]) / (m.trows - 1);
        for (int y = 0; y + 1 < m.trows; ++y)
            for (int x = 0; x + 1 < m.tcols; ++x) {
                float h00 = m.heights[(size_t)y * m.tcols + x], h10 = m.heights[(size_t)y * m.tcols + x + 1];
                float h01 = m.heights[(size_t)(y + 1) * m.tcols + x], h11 = m.heights[(size_t)(y + 1) * m.tcols + x + 1];
                if (h00 == kHole || h10 == kHole || h01 == kHole || h11 == kHole) continue;
                V3 p00{x0 + x * sx, y0 + y * sy, -h00}, p10{x0 + (x + 1) * sx, y0 + y * sy, -h10};
                V3 p01{x0 + x * sx, y0 + (y + 1) * sy, -h01}, p11{x0 + (x + 1) * sx, y0 + (y + 1) * sy, -h11};
                RasterTri(r, p00, p10, p11);
                RasterTri(r, p00, p11, p01);
                tris += 2;
            }
    }
    // the physics collision, placed; invisible walls (blockers) as tall walls along their lines
    std::vector<uint32_t> ms, bs;
    std::vector<std::pair<V3, V3>> walls;
    for (auto& p : m.places) {
        if (getenv("NAV_ONLY_TERRAIN")) break;
        if (getenv("NAV_KIND") && p.kind != atoi(getenv("NAV_KIND"))) continue;
        PlacementMeshes(m, p, ms, &bs);
        M3 rot = PlaceRotation(p.r);
        if (const char* probe = getenv("NAV_PROBE")) {
            // the placements over a point (x,y meters): what they are and how far they reach
            float px = 0, py = 0;
            sscanf(probe, "%f,%f", &px, &py);
            px /= 0.0254f; py /= 0.0254f;
            float bx0 = 1e30f, bx1 = -1e30f, by0 = 1e30f, by1 = -1e30f, bz0 = 1e30f, bz1 = -1e30f;
            size_t nt = 0;
            for (auto mi : ms) {
                for (auto& v : m.meshes[mi].v) {
                    V3 w = PlaceVertex(p, rot, v);
                    bx0 = std::min(bx0, w.x); bx1 = std::max(bx1, w.x); by0 = std::min(by0, w.y); by1 = std::max(by1, w.y);
                    bz0 = std::min(bz0, -w.z); bz1 = std::max(bz1, -w.z);
                }
                nt += m.meshes[mi].idx.size() / 3;
            }
            if (nt && px >= bx0 && px <= bx1 && py >= by0 && py <= by1)
                fprintf(stderr, "probe: kind %d place %zu geom %u, %zu meshes %zu tris, scale %.2f, at %.1f,%.1f,%.1f m, box x %.1f..%.1f y %.1f..%.1f up %.1f..%.1f m\n",
                        p.kind, (size_t)(&p - &m.places[0]), p.geom, ms.size(), nt, p.scale, p.t.x * 0.0254f, p.t.y * 0.0254f, -p.t.z * 0.0254f, bx0 * 0.0254f,
                        bx1 * 0.0254f, by0 * 0.0254f, by1 * 0.0254f, bz0 * 0.0254f, bz1 * 0.0254f);
        }
        for (auto mi : ms) {
            const ColMesh& cm = m.meshes[mi];
            std::vector<V3> wv(cm.v.size());
            for (size_t i = 0; i < cm.v.size(); ++i) {
                V3 w = PlaceVertex(p, rot, cm.v[i]);
                wv[i] = {w.x, w.y, -w.z};
            }
            for (size_t i = 0; i + 2 < cm.idx.size(); i += 3) {
                RasterTri(r, wv[cm.idx[i]], wv[cm.idx[i + 1]], wv[cm.idx[i + 2]]);
                ++tris;
            }
        }
        for (auto bi : bs) {
            const auto& bl = m.blockers[bi];
            for (size_t i = 0; i + 1 < bl.size(); ++i) {
                V3 a = PlaceVertex(p, rot, bl[i]), b = PlaceVertex(p, rot, bl[i + 1]);
                walls.push_back({{a.x, a.y, -a.z}, {b.x, b.y, -b.z}});
            }
        }
    }
    if (getenv("NAV_NOWALLS")) walls.clear();
    for (auto& wl : walls) {
        // a wall from below the lower end to well above the higher
        float lo = std::min(wl.first.z, wl.second.z) - 200, hi = std::max(wl.first.z, wl.second.z) + 4000;
        float len = sqrtf((wl.second.x - wl.first.x) * (wl.second.x - wl.first.x) + (wl.second.y - wl.first.y) * (wl.second.y - wl.first.y));
        int steps = (int)(len / (kCellIn * 0.25f)) + 1;
        int px = -1, py = -1;
        for (int i = 0; i <= steps; ++i) {
            float t = (float)i / steps;
            int cx = (int)floorf((wl.first.x + (wl.second.x - wl.first.x) * t - x0) / kCellIn);
            int cy = (int)floorf((wl.first.y + (wl.second.y - wl.first.y) * t - y0) / kCellIn);
            if ((cx == px && cy == py) || cx < 0 || cy < 0 || cx >= W || cy >= H) continue;
            px = cx; py = cy;
            r.Add(cx, cy, lo, hi, false);
        }
    }

    // water level per column (up), or -inf
    std::vector<float> water((size_t)W * H, -1e30f);
    if (m.hasWaterPlane && (m.waterFlags & 1)) std::fill(water.begin(), water.end(), -m.waterPlaneZ);
    for (auto& s : m.surfaces) {
        if (s.outline.size() < 3) continue;
        float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
        for (auto& p : s.outline) { minx = std::min(minx, p.x); maxx = std::max(maxx, p.x); miny = std::min(miny, p.y); maxy = std::max(maxy, p.y); }
        int ax = std::max(0, (int)((minx - x0) / kCellIn)), bx = std::min(W - 1, (int)((maxx - x0) / kCellIn));
        int ay = std::max(0, (int)((miny - y0) / kCellIn)), by = std::min(H - 1, (int)((maxy - y0) / kCellIn));
        for (int y = ay; y <= by; ++y)
            for (int x = ax; x <= bx; ++x)
                if (PointInPoly(s.outline, x0 + (x + 0.5f) * kCellIn, y0 + (y + 0.5f) * kCellIn))
                    water[(size_t)y * W + x] = std::max(water[(size_t)y * W + x], -s.z);
    }

    // floors: tops of walkable spans with room overhead; a non-walkable top just above a floor
    // (a curb, a root, a stair edge) counts as floor too
    std::vector<std::vector<BuildNode>> cols((size_t)W * H);
    size_t total = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            size_t ci = (size_t)y * W + x;
            auto& out = cols[ci];
            float prevTop = -1e30f;
            bool prevWalk = false;
            for (int32_t s = r.head[ci]; s >= 0; s = r.pool[s].next) {
                const Span& sp = r.pool[s];
                float ceil = sp.next >= 0 ? r.pool[sp.next].lo : 1e30f;
                bool walk = sp.walk || (prevWalk && sp.hi - prevTop <= kClimb);
                prevWalk = walk;
                prevTop = sp.hi;
                if (!walk || ceil - sp.hi < kAgentHeight) continue;
                out.push_back({sp.hi, ceil, 0, 0});
            }
            float L = water[ci];
            if (L > -1e29f) {
                // floors under deep water are swum at the surface
                std::vector<BuildNode> kept;
                bool surface = false;
                for (auto& n : out) {
                    if (n.h < L - kSwimDepth) {
                        if (n.ceil > L + 10) surface = true;
                        continue;
                    }
                    if (n.h < L) n.flags |= NF_SHALLOW;
                    kept.push_back(n);
                }
                // the surface is swum only where there is open water: a gap between solid spans
                // with the ground well under the surface and nothing solid at the surface
                surface = false;
                for (int32_t s = r.head[ci]; s >= 0; s = r.pool[s].next) {
                    const Span& sp = r.pool[s];
                    float above = sp.next >= 0 ? r.pool[sp.next].lo : 1e30f;
                    if (sp.hi < L - kSwimDepth && above > L + 20) surface = true;
                }
                if (surface) {
                    bool dup = false;
                    for (auto& n : kept) dup |= fabsf(n.h - L) < kClimb;
                    if (!dup) kept.push_back({L, 1e30f, NF_SWIM, 0});
                }
                std::sort(kept.begin(), kept.end(), [](const BuildNode& a, const BuildNode& b) { return a.h < b.h; });
                out.swap(kept);
            }
            if (out.size() > 15) out.erase(out.begin(), out.end() - 15);  // the highest 15
            total += out.size();
        }

    // links: for each direction, the node of the neighboring column this one leads to
    auto at = [&](int x, int y) -> std::vector<BuildNode>* {
        if (x < 0 || y < 0 || x >= W || y >= H) return nullptr;
        return &cols[(size_t)y * W + x];
    };
    auto reach = [&](const BuildNode& a, const BuildNode& b, bool& drop) -> bool {
        drop = false;
        bool as = a.flags & NF_SWIM, bsw = b.flags & NF_SWIM;
        float dh = b.h - a.h;
        if (std::min(a.ceil, b.ceil) - std::max(a.h, b.h) < kAgentHeight * (as || bsw ? 0.5f : 1.0f)) return false;
        if (as && bsw) return fabsf(dh) <= kClimb;
        if (as) return dh <= kClimb;             // out of the water: a bank no higher than a step
        if (bsw) return dh <= 0 && dh >= -200;   // into the water from at most 5 m
        if (dh > kClimb) return false;
        if (dh < -kClimb) { drop = true; return dh >= -kSafeDrop; }
        return true;
    };
    auto best = [&](const BuildNode& a, std::vector<BuildNode>* nb, bool& drop) -> int {
        if (!nb) return -1;
        int pick = -1;
        float bestd = 1e30f;
        bool pickDrop = false;
        for (size_t k = 0; k < nb->size(); ++k) {
            bool d;
            if (!reach(a, (*nb)[k], d)) continue;
            float score = fabsf((*nb)[k].h - a.h) + (d ? 1000 : 0);
            if (score < bestd) { bestd = score; pick = (int)k; pickDrop = d; }
        }
        drop = pickDrop;
        return pick;
    };
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (auto& n : cols[(size_t)y * W + x]) {
                for (int d = 0; d < 8; ++d) {
                    bool drop;
                    int k = best(n, at(x + kDX8[d], y + kDY8[d]), drop);
                    if (k < 0) continue;
                    if (d & 1) {
                        // diagonal: both sides open too (no cutting a wall's corner)
                        bool d1, d2;
                        if (best(n, at(x + kDX8[(d + 7) & 7], y + kDY8[(d + 7) & 7]), d1) < 0 ||
                            best(n, at(x + kDX8[(d + 1) & 7], y + kDY8[(d + 1) & 7]), d2) < 0)
                            continue;
                    }
                    n.links |= (uint32_t)(k + 1) << (d * 4);
                    if (drop) n.flags |= NF_DROP;
                }
            }
    // connected regions (following links)
    std::vector<uint32_t> start((size_t)W * H + 1, 0);
    std::vector<int32_t> comp;
    std::vector<uint32_t> compSize;
    std::vector<uint32_t> stack;
    auto components = [&]() {
    start.assign((size_t)W * H + 1, 0);
    for (size_t i = 0; i < cols.size(); ++i) start[i + 1] = start[i] + (uint32_t)cols[i].size();
    total = start.back();
    comp.assign(total, -1);
    compSize.clear();
    for (size_t ci = 0; ci < cols.size(); ++ci)
        for (size_t k = 0; k < cols[ci].size(); ++k) {
            uint32_t id = start[ci] + (uint32_t)k;
            if (comp[id] >= 0) continue;
            int32_t c = (int32_t)compSize.size();
            compSize.push_back(0);
            stack.push_back(id);
            comp[id] = c;
            while (!stack.empty()) {
                uint32_t cur = stack.back();
                stack.pop_back();
                ++compSize[c];
                size_t col = std::upper_bound(start.begin(), start.end(), cur) - start.begin() - 1;
                int x = (int)(col % W), y = (int)(col / W);
                const BuildNode& n = cols[col][cur - start[col]];
                for (int d = 0; d < 8; ++d) {
                    int k2 = (int)((n.links >> (d * 4)) & 15);
                    if (!k2) continue;
                    size_t ncol = (size_t)(y + kDY8[d]) * W + (x + kDX8[d]);
                    uint32_t nid = start[ncol] + k2 - 1;
                    if (comp[nid] < 0) { comp[nid] = c; stack.push_back(nid); }
                }
            }
        }
    };
    components();
    // islands nobody can walk to or from (tops of trees and rocks, insides of walls): regions
    // under 1000 square meters are dropped, and the links into them
    {
        std::vector<std::vector<int>> remap(cols.size());
        for (size_t ci = 0; ci < cols.size(); ++ci) {
            remap[ci].assign(cols[ci].size(), -1);
            int kept = 0;
            for (size_t k = 0; k < cols[ci].size(); ++k)
                if (compSize[comp[start[ci] + k]] >= 1000) remap[ci][k] = kept++;
        }
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                size_t ci = (size_t)y * W + x;
                std::vector<BuildNode> kept;
                for (size_t k = 0; k < cols[ci].size(); ++k) {
                    if (remap[ci][k] < 0) continue;
                    BuildNode n = cols[ci][k];
                    uint32_t links = 0;
                    for (int d = 0; d < 8; ++d) {
                        int k2 = (int)((n.links >> (d * 4)) & 15);
                        if (!k2) continue;
                        size_t ncol = (size_t)(y + kDY8[d]) * W + (x + kDX8[d]);
                        int nk = remap[ncol][k2 - 1];
                        if (nk >= 0) links |= (uint32_t)(nk + 1) << (d * 4);
                    }
                    n.links = links;
                    kept.push_back(n);
                }
                cols[ci].swap(kept);
            }
    }
    components();
    // edges: a node with a side that leads nowhere (a wall, a ledge); cliffs: a side that drops
    // more than kCliffDrop, and the nodes next to those
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (auto& n : cols[(size_t)y * W + x]) {
                if (n.flags & NF_SWIM) continue;
                for (int d = 0; d < 8; d += 2) {
                    if ((n.links >> (d * 4)) & 15) continue;
                    n.flags |= NF_EDGE;
                    auto* nb = at(x + kDX8[d], y + kDY8[d]);
                    float below = -1e30f;
                    bool any = false;
                    if (nb)
                        for (auto& o : *nb)
                            if (o.h < n.h + kClimb) { below = std::max(below, o.h); any = true; }
                    if (!any || n.h - below > kCliffDrop) n.flags |= NF_CLIFF;
                }
            }
    {
        std::vector<uint8_t> cliffCol((size_t)W * H, 0);
        for (size_t i = 0; i < cols.size(); ++i)
            for (auto& n : cols[i]) cliffCol[i] |= (n.flags & NF_CLIFF) ? 1 : 0;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (auto& n : cols[(size_t)y * W + x]) {
                    if (n.flags & (NF_SWIM | NF_CLIFF)) continue;
                    for (int d = 0; d < 8; ++d) {
                        int k = (int)((n.links >> (d * 4)) & 15);
                        if (!k) continue;
                        auto* nb = at(x + kDX8[d], y + kDY8[d]);
                        if ((*nb)[k - 1].flags & NF_CLIFF) { n.flags |= NF_EDGE; break; }
                    }
                }
    }

    if (getenv("NAV_WHY")) {
        // why the largest regions do not join: for node pairs in neighboring columns in the two
        // largest regions, what stops a link (height difference, room overhead)
        std::vector<std::pair<uint32_t, int32_t>> order;
        for (size_t c = 0; c < compSize.size(); ++c) order.push_back({compSize[c], (int32_t)c});
        std::sort(order.rbegin(), order.rend());
        for (int other = 1; other < 4 && other < (int)order.size(); ++other) {
            int32_t A = order[0].second, B = order[other].second;
            int hist[12] = {};
            int clearance = 0, pairs = 0;
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    size_t ci = (size_t)y * W + x;
                    for (size_t k = 0; k < cols[ci].size(); ++k) {
                        if (comp[start[ci] + k] != B) continue;
                        for (int d = 0; d < 8; d += 2) {
                            auto* nb = at(x + kDX8[d], y + kDY8[d]);
                            if (!nb) continue;
                            size_t ncol = (size_t)(y + kDY8[d]) * W + x + kDX8[d];
                            for (size_t q = 0; q < nb->size(); ++q) {
                                if (comp[start[ncol] + q] != A) continue;
                                ++pairs;
                                const BuildNode& a = cols[ci][k];
                                const BuildNode& b = (*nb)[q];
                                float dh = fabsf(b.h - a.h);
                                if (std::min(a.ceil, b.ceil) - std::max(a.h, b.h) < kAgentHeight) ++clearance;
                                int bin = dh < 36 ? 0 : dh < 48 ? 1 : dh < 60 ? 2 : dh < 80 ? 3 : dh < 120 ? 4 : dh < 200 ? 5 : 6;
                                ++hist[bin];
                            }
                        }
                    }
                }
            printf("region %d (%u nodes) next to the main one: %d pairs, %d short on room; height steps <0.9m %d, <1.2 %d, <1.5 %d, <2 %d, <3 %d, <5 %d, more %d\n",
                   other, order[other].first, pairs, clearance, hist[0], hist[1], hist[2], hist[3], hist[4], hist[5], hist[6]);
        }
    }
    uint32_t mainSize = 0;
    for (auto s : compSize) mainSize = std::max(mainSize, s);
    size_t swim = 0, walk = 0;
    for (auto& c : cols)
        for (auto& n : c) (n.flags & NF_SWIM ? swim : walk)++;

    if (getenv("NAV_PPM")) {
        // a picture: main region green (brighter higher), other regions red, swimming blue
        FILE* pf = fopen((path + ".ppm").c_str(), "wb");
        fprintf(pf, "P6 %d %d 255\n", W, H);
        float lo = 1e30f, hi = -1e30f;
        for (auto& c : cols) for (auto& n : c) { lo = std::min(lo, n.h); hi = std::max(hi, n.h); }
        int32_t mainC = (int32_t)(std::max_element(compSize.begin(), compSize.end()) - compSize.begin());
        for (int y = H - 1; y >= 0; --y)
            for (int x = 0; x < W; ++x) {
                size_t ci = (size_t)y * W + x;
                uint8_t px[3] = {0, 0, 0};
                if (!cols[ci].empty()) {
                    size_t k = cols[ci].size() - 1;
                    for (size_t q = 0; q < cols[ci].size(); ++q)
                        if (comp[start[ci] + q] == mainC) k = q;
                    const BuildNode& n = cols[ci][k];
                    uint8_t v = (uint8_t)(60 + 195 * (n.h - lo) / std::max(1.0f, hi - lo));
                    if (n.flags & NF_SWIM) px[2] = 200;
                    else if (comp[start[ci] + k] == mainC) px[1] = v;
                    else px[0] = v;
                    if (n.flags & NF_CLIFF) { px[0] = 255; px[1] = 255; px[2] = 0; }
                }
                fwrite(px, 1, 3, pf);
            }
        fclose(pf);
    }
    // the file
    NavHeader hd{};
    memcpy(hd.magic, "GNAV", 4);
    hd.version = 2;
    hd.baseId = g_navBaseId;
    memcpy(hd.rect, m.rect, sizeof hd.rect);
    hd.x0 = x0; hd.y0 = y0; hd.cell = kCellIn;
    hd.w = W; hd.h = H;
    hd.nodes = (uint32_t)total;
    hd.coarse = 32;
    hd.cw = (W + 31) / 32; hd.chh = (H + 31) / 32;
    hd.walkable = (uint32_t)walk; hd.swim = (uint32_t)swim;
    hd.components = (uint32_t)compSize.size(); hd.mainComponent = mainSize;
    std::vector<int16_t> coarse((size_t)hd.cw * hd.chh * 2);
    for (size_t i = 0; i < coarse.size(); i += 2) { coarse[i] = 0x7fff; coarse[i + 1] = -0x7fff; }
    // the body in streams that compress well: node counts per column, then for every node its
    // height as the change from the node before, its flags, and its links as four byte planes
    std::vector<uint8_t> body;
    body.reserve((size_t)W * H + total * 7);
    for (auto& c : cols) body.push_back((uint8_t)c.size());
    std::vector<int16_t> hs;
    std::vector<uint8_t> fl;
    std::vector<uint32_t> lk;
    hs.reserve(total); fl.reserve(total); lk.reserve(total);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            for (auto& n : cols[(size_t)y * W + x]) {
                float hq = std::max(-32760.0f, std::min(32760.0f, n.h / kHeightUnit));
                int16_t q = (int16_t)lrintf(hq);
                hs.push_back(q);
                fl.push_back(n.flags);
                lk.push_back(n.links);
                size_t cc = (size_t)(y / 32) * hd.cw + x / 32;
                coarse[cc * 2] = std::min(coarse[cc * 2], q);
                coarse[cc * 2 + 1] = std::max(coarse[cc * 2 + 1], q);
            }
    int16_t prevH = 0;
    for (auto q : hs) {
        uint16_t d = (uint16_t)(q - prevH);
        prevH = q;
        body.push_back((uint8_t)(d & 0xff));
    }
    prevH = 0;
    for (auto q : hs) {
        uint16_t d = (uint16_t)(q - prevH);
        prevH = q;
        body.push_back((uint8_t)(d >> 8));
    }
    body.insert(body.end(), fl.begin(), fl.end());
    for (int plane = 0; plane < 4; ++plane)
        for (auto l : lk) body.push_back((uint8_t)(l >> (plane * 8)));    COMPRESSOR_HANDLE comp_ = nullptr;
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &comp_)) { err = "no compressor"; return false; }
    SIZE_T need = 0;
    Compress(comp_, body.data(), body.size(), nullptr, 0, &need);
    std::vector<uint8_t> packed(need);
    SIZE_T got = 0;
    if (!Compress(comp_, body.data(), body.size(), packed.data(), packed.size(), &got)) { CloseCompressor(comp_); err = "compression failed"; return false; }
    CloseCompressor(comp_);
    hd.bodyRaw = (uint32_t)body.size();
    hd.bodyPacked = (uint32_t)got;
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { err = "cannot write " + path; return false; }
    fwrite(&hd, sizeof hd, 1, f);
    fwrite(coarse.data(), 2, coarse.size(), f);
    fwrite(packed.data(), 1, got, f);
    fclose(f);
    char s[256];
    snprintf(s, sizeof s, "%dx%d m, %zu triangles, %zu walkable, %zu swim, %zu regions, main region %.0f%%, %zu walls, %.1f MB",
             (int)(W * kCellIn * 0.0254f), (int)(H * kCellIn * 0.0254f), tris, walk, swim, compSize.size(),
             total ? 100.0 * mainSize / total : 0.0, walls.size(), got / 1048576.0);
    summary = s;
    return true;
}
