// A map file's ground: the rectangle (parm), the terrain heights (trn), the water (watr) and the
// collision the game's physics uses (havk, PackMapCollideV16: triangle meshes placed as
// obstacles, props and zones, invisible walls, water volumes).
#pragma once
#include "pf.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

struct V3 { float x, y, z; };
struct V2 { float x, y; };

struct WaterSurface { uint32_t flags; float z; std::vector<V2> outline; };
struct WaterVolume { uint32_t flags; float zMin, zMax; std::vector<V2> outline; };
struct ColMesh { std::vector<V3> v; std::vector<uint16_t> idx; std::vector<uint16_t> surf; };
struct ColAnim { uint64_t seq; std::vector<uint32_t> meshes, blockers; };
struct ColGeom { std::vector<uint32_t> anims; };
struct Placement { float scale; V3 t, r; uint32_t geom; int kind; };  // kind 0 obstacle, 1 prop, 2 zone

struct MapData {
    float rect[4] = {};
    int tcols = 0, trows = 0;
    std::vector<float> heights;  // row 0 at the minimum y
    bool hasWaterPlane = false;
    uint32_t waterFlags = 0;
    float waterPlaneZ = 0;
    std::vector<WaterSurface> surfaces;
    // collision
    V3 bmin{}, bmax{};
    uint32_t colFlags = 0;
    float colWaterZ = 0;
    std::vector<ColMesh> meshes;
    std::vector<std::vector<V3>> blockers;
    std::vector<ColAnim> anims;
    std::vector<ColGeom> geoms;
    std::vector<Placement> places;
    std::vector<WaterVolume> volumes;
};

static const float kHole = 10000.0f;

static int g_terrainVariant = 1;  // bit 0: rows stored from the maximum y; bit 1: chunks column-major; bit 2: samples column-major
static bool LoadTerrain(const Pf& pf, const PfChunk& c, MapData& m, std::string& err) {
    Cur k{&pf, c.off};
    uint32_t tx = k.U32(), ty = k.U32();
    k.F32();
    Cur s;
    size_t count = k.Array(s);
    if (!tx || !ty || !count) return true;
    int tiles = 0, edge = 0;
    size_t cx = 0, cy = 0;
    for (int t : {32, 64}) {
        size_t ax = (tx + t - 1) / t, ay = (ty + t - 1) / t;
        if (count == ax * ay * (t + 3) * (t + 3)) { tiles = t; edge = t + 3; cx = ax; cy = ay; break; }
    }
    if (!tiles) { err = "terrain layout not understood"; return false; }
    s.Need(count * 4);
    const float* st = (const float*)(pf.d + s.p);
    m.tcols = (int)(cx * tiles + 1);
    m.trows = (int)(cy * tiles + 1);
    m.heights.resize((size_t)m.tcols * m.trows);
    auto split = [&](size_t i, size_t chunks, size_t& ch, size_t& local) {
        if (i == chunks * tiles) { ch = chunks - 1; local = tiles; }
        else { ch = i / tiles; local = i % tiles; }
    };
    size_t outRow = 0;
    for (int y = m.trows - 1; y >= 0; --y, ++outRow) {  // stored from the maximum y down
        size_t chy, ly;
        split((size_t)y, cy, chy, ly);
        for (int x = 0; x < m.tcols; ++x) {
            size_t chx, lx;
            split((size_t)x, cx, chx, lx);
            float h;
            size_t chunk = (g_terrainVariant & 2) ? chx * cy + chy : chy * cx + chx;
            size_t local = (g_terrainVariant & 4) ? lx * edge + ly : ly * edge + lx;
            memcpy(&h, &st[chunk * edge * edge + local], 4);
            int row = (g_terrainVariant & 1) ? m.trows - 1 - y : y;
            m.heights[(size_t)row * m.tcols + x] = h;
        }
    }
    // (rows were filled by y directly; outRow only counts)
    return true;
}

static bool LoadCollision(const Pf& pf, const PfChunk& c, MapData& m, std::string& err) {
    // versions 14 (no flags or water height; Havok navigation meshes after the blockers), 15 and 16
    if (c.version < 14 || c.version > 16) { err = "collision chunk version " + std::to_string(c.version); return false; }
    Cur k{&pf, c.off};
    m.bmin = {k.F32(), k.F32(), k.F32()};
    m.bmax = {k.F32(), k.F32(), k.F32()};
    if (c.version >= 15) {
        m.colFlags = k.U32();
        m.colWaterZ = k.F32();
    }
    Cur a;
    size_t n = k.Array(a);
    m.meshes.resize(n);
    for (size_t i = 0; i < n; ++i) {
        ColMesh& cm = m.meshes[i];
        Cur e;
        size_t ni = a.Array(e);
        e.Need(ni * 2);
        cm.idx.resize(ni);
        memcpy(cm.idx.data(), pf.d + e.p, ni * 2);
        size_t nv = a.Array(e);
        e.Need(nv * 12);
        cm.v.resize(nv);
        memcpy(cm.v.data(), pf.d + e.p, nv * 12);
        size_t ns = a.Array(e);
        e.Need(ns * 2);
        cm.surf.resize(ns);
        memcpy(cm.surf.data(), pf.d + e.p, ns * 2);
        a.Array(e);  // MOPP code
        for (auto ix : cm.idx)
            if (ix >= nv) { err = "collision index outside its mesh"; return false; }
    }
    n = k.Array(a);
    m.blockers.resize(n);
    for (size_t i = 0; i < n; ++i) {
        Cur e;
        size_t nv = a.Array(e);
        e.Need(nv * 12);
        m.blockers[i].resize(nv);
        memcpy(m.blockers[i].data(), pf.d + e.p, nv * 12);
    }
    if (c.version == 14) k.Array(a);  // navigation meshes
    n = k.Array(a);
    m.anims.resize(n);
    for (size_t i = 0; i < n; ++i) {
        m.anims[i].seq = a.U64();
        Cur e;
        size_t c1 = a.Array(e);
        for (size_t j = 0; j < c1; ++j) m.anims[i].meshes.push_back(e.U32());
        size_t c2 = a.Array(e);
        for (size_t j = 0; j < c2; ++j) m.anims[i].blockers.push_back(e.U32());
    }
    n = k.Array(a);
    m.geoms.resize(n);
    for (size_t i = 0; i < n; ++i) {
        a.U8();
        Cur e;
        size_t c1 = a.Array(e);
        for (size_t j = 0; j < c1; ++j) m.geoms[i].anims.push_back(e.U32());
        a.U16();
    }
    n = k.Array(a);
    for (size_t i = 0; i < n; ++i) {
        Placement p{1.0f, {a.F32(), a.F32(), a.F32()}, {0, 0, 0}, 0, 0};
        p.geom = a.U32();
        m.places.push_back(p);
    }
    n = k.Array(a);
    for (size_t i = 0; i < n; ++i) {
        a.U64();
        a.U64();
        Placement p;
        p.scale = a.F32();
        p.t = {a.F32(), a.F32(), a.F32()};
        p.r = {a.F32(), a.F32(), a.F32()};
        p.geom = a.U32();
        p.kind = 1;
        m.places.push_back(p);
    }
    n = k.Array(a);
    for (size_t i = 0; i < n; ++i) {
        Placement p;
        p.scale = a.F32();
        p.t = {a.F32(), a.F32(), a.F32()};
        p.r = {a.F32(), a.F32(), a.F32()};
        p.geom = a.U32();
        p.kind = 2;
        m.places.push_back(p);
    }
    if (c.version < 16) return true;
    n = k.Array(a);
    for (size_t i = 0; i < n; ++i) {
        WaterVolume w;
        a.U64();
        a.Ptr();
        w.flags = a.U32();
        w.zMin = a.F32();
        w.zMax = a.F32();
        Cur e;
        size_t nv = a.Array(e);
        for (size_t j = 0; j < nv; ++j) w.outline.push_back({e.F32(), e.F32()});
        m.volumes.push_back(w);
    }
    return true;
}

static bool LoadMap(const Pf& pf, MapData& m, std::string& err) {
    const PfChunk* parm = pf.Find("parm");
    if (!parm) { err = "no parm chunk"; return false; }
    Cur k{&pf, parm->off};
    for (auto& r : m.rect) r = k.F32();
    if (const PfChunk* t = pf.Find("trn\0")) {
        if (!LoadTerrain(pf, *t, m, err)) return false;
    }
    if (const PfChunk* w = pf.Find("watr")) {
        Cur c{&pf, w->off};
        m.hasWaterPlane = true;
        m.waterFlags = c.U32();
        m.waterPlaneZ = c.F32();
        Cur a;
        size_t n = c.Array(a);
        for (size_t i = 0; i < n; ++i) {
            WaterSurface s;
            a.U64();
            s.flags = a.U32();
            s.z = a.F32();
            Cur e;
            size_t nv = a.Array(e);
            for (size_t j = 0; j < nv; ++j) s.outline.push_back({e.F32(), e.F32()});
            m.surfaces.push_back(s);
        }
    }
    if (const PfChunk* h = pf.Find("havk")) {
        if (!LoadCollision(pf, *h, m, err)) return false;
    }
    return true;
}

// Terrain z at a world point (bilinear), or kHole.
static float TerrainZ(const MapData& m, float x, float y) {
    if (m.heights.empty()) return kHole;
    float fx = (x - m.rect[0]) / (m.rect[2] - m.rect[0]) * (m.tcols - 1), fy = (y - m.rect[1]) / (m.rect[3] - m.rect[1]) * (m.trows - 1);
    if (fx < 0 || fy < 0 || fx > m.tcols - 1 || fy > m.trows - 1) return kHole;
    int ix = std::min((int)fx, m.tcols - 2), iy = std::min((int)fy, m.trows - 2);
    float ax = fx - ix, ay = fy - iy;
    float h00 = m.heights[(size_t)iy * m.tcols + ix], h10 = m.heights[(size_t)iy * m.tcols + ix + 1];
    float h01 = m.heights[(size_t)(iy + 1) * m.tcols + ix], h11 = m.heights[(size_t)(iy + 1) * m.tcols + ix + 1];
    if (h00 == kHole || h10 == kHole || h01 == kHole || h11 == kHole) return kHole;
    return (h00 * (1 - ax) + h10 * ax) * (1 - ay) + (h01 * (1 - ax) + h11 * ax) * ay;
}

// A placed model's rotation: Direct3D yaw-pitch-roll as the map viewers use it (z first, then
// x, then y, each angle negated), as a 3x3 matrix applied to column vectors.
struct M3 { float m[9]; };
static M3 RotX(float a) { float c = cosf(a), s = sinf(a); return {{1, 0, 0, 0, c, -s, 0, s, c}}; }
static M3 RotY(float a) { float c = cosf(a), s = sinf(a); return {{c, 0, s, 0, 1, 0, -s, 0, c}}; }
static M3 RotZ(float a) { float c = cosf(a), s = sinf(a); return {{c, -s, 0, s, c, 0, 0, 0, 1}}; }
static M3 Mul(const M3& a, const M3& b) {
    M3 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r.m[i * 3 + j] = a.m[i * 3] * b.m[j] + a.m[i * 3 + 1] * b.m[3 + j] + a.m[i * 3 + 2] * b.m[6 + j];
    return r;
}
static V3 Apply(const M3& r, V3 v) {
    return {r.m[0] * v.x + r.m[1] * v.y + r.m[2] * v.z, r.m[3] * v.x + r.m[4] * v.y + r.m[5] * v.z, r.m[6] * v.x + r.m[7] * v.y + r.m[8] * v.z};
}
static int g_convention = 0;
static M3 PlaceRotation(const V3& r) {
    switch (g_convention) {
    case 1: return Mul(Mul(RotY(r.y), RotX(r.x)), RotZ(r.z));
    case 2: return Mul(Mul(RotZ(-r.z), RotX(-r.x)), RotY(-r.y));
    case 3: return Mul(Mul(RotZ(r.z), RotY(r.y)), RotX(r.x));
    default: return Mul(Mul(RotY(-r.y), RotX(-r.x)), RotZ(-r.z));
    }
}
static bool g_flipZ = true;
static const float kHavokScale = 32.0f;
static V3 PlaceVertex(const Placement& p, const M3& r, V3 v) {
    V3 mv{v.x * kHavokScale * p.scale, v.y * kHavokScale * p.scale, (g_flipZ ? -v.z : v.z) * kHavokScale * p.scale};
    V3 w = Apply(r, mv);
    return {w.x + p.t.x, w.y + p.t.y, w.z + p.t.z};
}

// The meshes a placement shows in its first (resting) state.
static void PlacementMeshes(const MapData& m, const Placement& p, std::vector<uint32_t>& meshes, std::vector<uint32_t>* blockers = nullptr) {
    meshes.clear();
    if (blockers) blockers->clear();
    if (p.geom >= m.geoms.size()) return;
    const ColGeom& g = m.geoms[p.geom];
    if (g.anims.empty() || g.anims[0] >= m.anims.size()) return;
    const ColAnim& a = m.anims[g.anims[0]];
    for (auto i : a.meshes)
        if (i < m.meshes.size()) meshes.push_back(i);
    if (blockers)
        for (auto i : a.blockers)
            if (i < m.blockers.size()) blockers->push_back(i);
}

// Which rotation convention puts tilted props down on the terrain: for each, how many props'
// lowest point is within 1 meter of the ground under them.
static void CheckConventions(const MapData& m) {
    for (int variant = 0; variant < 4; ++variant) {
        int ok = 0, total = 0;
        for (auto& p : m.places) {
            if (p.kind != 1) continue;
            float x = p.t.x, y = p.t.y;
            if (variant & 1) y = m.rect[1] + m.rect[3] - y;
            if (variant & 2) x = m.rect[0] + m.rect[2] - x;
            float tz = TerrainZ(m, x, y);
            if (tz == kHole) continue;
            ++total;
            ok += fabsf(p.t.z - tz) < 150;
        }
        printf("terrain variant %d (flip y %d, flip x %d): %d of %d props within 4 m of the ground\n", variant, variant & 1, (variant >> 1) & 1, ok, total);
    }
    int shown = 0;
    std::vector<uint32_t> ms0;
    for (auto& p : m.places) {
        if (p.kind != 1 || fabsf(p.r.x) + fabsf(p.r.y) > 0.05f || shown >= 12) continue;
        float tz = TerrainZ(m, p.t.x, p.t.y);
        if (tz == kHole) continue;
        PlacementMeshes(m, p, ms0);
        if (ms0.empty()) continue;
        V3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
        for (auto mi : ms0)
            for (auto& v : m.meshes[mi].v) {
                lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
                hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
            }
        ++shown;
        printf("prop geom %u scale %.2f: t.z %.0f terrain %.0f (t.z - terrain %.0f); mesh x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f\n", p.geom, p.scale, p.t.z,
               tz, p.t.z - tz, lo.x, hi.x, lo.y, hi.y, lo.z, hi.z);
    }
    for (int flip = 1; flip >= 0; --flip)
        for (int conv = 0; conv < 4; ++conv) {
            g_convention = conv;
            g_flipZ = flip != 0;
            int tilted = 0, tiltedOk = 0, flat = 0, flatOk = 0;
            std::vector<uint32_t> ms;
            for (auto& p : m.places) {
                if (p.kind == 0) continue;
                float tz = TerrainZ(m, p.t.x, p.t.y);
                if (tz == kHole) continue;
                PlacementMeshes(m, p, ms);
                if (ms.empty()) continue;
                M3 r = PlaceRotation(p.r);
                float bottom = -1e30f;  // z down: the largest z is the lowest point
                for (auto mi : ms)
                    for (auto& v : m.meshes[mi].v) bottom = std::max(bottom, PlaceVertex(p, r, v).z);
                bool ok = fabsf(bottom - tz) < 40 || (bottom > tz && bottom - tz < 200);  // resting on or sunk a little into it
                bool tiltedProp = fabsf(p.r.x) + fabsf(p.r.y) > 0.3f;
                if (tiltedProp) { ++tilted; tiltedOk += ok; } else { ++flat; flatOk += ok; }
            }
            printf("convention %d flipZ %d: tilted %d/%d on the ground, flat %d/%d\n", conv, flip, tiltedOk, tilted, flatOk, flat);
        }
}

static void PrintMap(const MapData& m) {
    printf("rect %.0f,%.0f .. %.0f,%.0f (%.0f x %.0f m)\n", m.rect[0], m.rect[1], m.rect[2], m.rect[3], (m.rect[2] - m.rect[0]) * 0.0254f,
           (m.rect[3] - m.rect[1]) * 0.0254f);
    if (!m.heights.empty()) {
        float lo = 1e30f, hi = -1e30f;
        size_t holes = 0;
        for (float h : m.heights) {
            if (h == kHole) { ++holes; continue; }
            lo = std::min(lo, h);
            hi = std::max(hi, h);
        }
        printf("terrain %d x %d samples (%.2f m apart), z %.0f..%.0f, %zu holes\n", m.tcols, m.trows,
               (m.rect[2] - m.rect[0]) / (m.tcols - 1) * 0.0254f, lo, hi, holes);
        printf("  middle sample z %.1f\n", m.heights[(size_t)(m.trows / 2) * m.tcols + m.tcols / 2]);
    }
    printf("water: plane %d flags %x z %.1f, %zu surfaces\n", m.hasWaterPlane, m.waterFlags, m.waterPlaneZ, m.surfaces.size());
    for (size_t i = 0; i < m.surfaces.size() && i < 5; ++i) printf("  surface z %.1f flags %x, %zu points\n", m.surfaces[i].z, m.surfaces[i].flags, m.surfaces[i].outline.size());
    size_t tris = 0, verts = 0;
    for (auto& c : m.meshes) { tris += c.idx.size() / 3; verts += c.v.size(); }
    int kinds[3] = {};
    for (auto& p : m.places) ++kinds[p.kind];
    printf("collision: bounds %.1f,%.1f,%.1f .. %.1f,%.1f,%.1f flags %x waterZ %.2f\n", m.bmin.x, m.bmin.y, m.bmin.z, m.bmax.x, m.bmax.y, m.bmax.z,
           m.colFlags, m.colWaterZ);
    printf("  %zu meshes (%zu triangles, %zu vertices), %zu blockers, %zu animations, %zu geometries\n", m.meshes.size(), tris, verts,
           m.blockers.size(), m.anims.size(), m.geoms.size());
    printf("  placed: %d obstacles, %d props, %d zones; %zu water volumes\n", kinds[0], kinds[1], kinds[2], m.volumes.size());
    for (size_t i = 0, shown = 0; i < m.places.size() && shown < 8; ++i) {
        auto& p = m.places[i];
        if (i % (m.places.size() / 8 + 1)) continue;
        ++shown;
        printf("  place kind %d geom %u scale %.2f t %.1f,%.1f,%.1f r %.2f,%.2f,%.2f\n", p.kind, p.geom, p.scale, p.t.x, p.t.y, p.t.z, p.r.x, p.r.y, p.r.z);
    }
    for (size_t i = 0; i < m.volumes.size() && i < 4; ++i)
        printf("  volume flags %x z %.1f..%.1f %zu points, first %.1f,%.1f\n", m.volumes[i].flags, m.volumes[i].zMin, m.volumes[i].zMax,
               m.volumes[i].outline.size(), m.volumes[i].outline.empty() ? 0 : m.volumes[i].outline[0].x, m.volumes[i].outline.empty() ? 0 : m.volumes[i].outline[0].y);
    if (!m.meshes.empty() && !m.meshes[0].v.empty())
        printf("  mesh 0 vertex 0: %.2f,%.2f,%.2f\n", m.meshes[0].v[0].x, m.meshes[0].v[0].y, m.meshes[0].v[0].z);
    if (!m.blockers.empty() && !m.blockers[0].empty())
        printf("  blocker 0: %zu points, first %.1f,%.1f,%.1f\n", m.blockers[0].size(), m.blockers[0][0].x, m.blockers[0][0].y, m.blockers[0][0].z);
}
