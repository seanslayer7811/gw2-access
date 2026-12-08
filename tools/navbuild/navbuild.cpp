// navbuild: walking maps for GW2 Access, made from the game's own map files in Gw2.dat.
//   navbuild scan <Gw2.dat> <out dir>          lists every map file (mapc) into <out>\maps.txt
//   navbuild info <Gw2.dat> <file id>          a map file's chunks and what is in them
//   navbuild build <Gw2.dat> <out dir> [ids]   builds the walking map of every map file (or those)
#define NOMINMAX
#include "dat.h"
#include "pf.h"
#include "map.h"
#include "nav.h"
#include "navquery.h"
#include <windows.h>
#include <cmath>
#include <map>
#include <string>

static std::string Fcc(uint32_t m) {
    char s[5] = {};
    memcpy(s, &m, 4);
    for (auto& c : s)
        if (c && (c < 32 || c > 126)) c = '.';
    return s;
}

static std::vector<uint32_t> LoadList(const std::string& dir) {
    std::vector<uint32_t> ids;
    FILE* f = fopen((dir + "\\maps.txt").c_str(), "r");
    if (!f) return ids;
    unsigned idx, base, fid;
    unsigned long long sz;
    while (fscanf(f, "%u %u %u %llu", &idx, &base, &fid, &sz) == 4) ids.push_back(idx);
    fclose(f);
    return ids;
}

// Positions from a GW2 Access log: STATE lines "map N ... at X, Y, height H m" (meters).
struct LogPos { unsigned map; float x, y, up; };
static std::vector<LogPos> LogPositions(const char* path) {
    std::vector<LogPos> out;
    FILE* f = fopen(path, "r");
    if (!f) return out;
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        const char* s = strstr(line, "STATE map ");
        const char* a = strstr(line, "| at ");
        if (!s || !a) continue;
        LogPos p;
        if (sscanf(s, "STATE map %u", &p.map) == 1 && sscanf(a, "| at %f, %f, height %f", &p.x, &p.y, &p.up) == 3) {
            p.x /= 0.0254f; p.y /= 0.0254f; p.up /= 0.0254f;
            out.push_back(p);
        }
    }
    fclose(f);
    return out;
}

static std::vector<std::wstring> NavFiles(const char* dir) {
    std::vector<std::wstring> out;
    std::wstring d(dir, dir + strlen(dir));
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((d + L"\\*.nav").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do out.push_back(d + L"\\" + fd.cFileName); while (FindNextFileW(h, &fd));
    FindClose(h);
    return out;
}

// A picture of part of a walking map (columns cx0..cx1, cy0..cy1, s columns a pixel), north up:
// black nothing to walk on, blue water swum, gray ground (lighter higher), darker against walls,
// orange cliff edges; the route in red with its corners yellow.
static bool Picture(const NavMap& nm, const char* path, int cx0, int cy0, int cx1, int cy1, int s, const std::vector<NavPoint>* route) {
    cx0 = std::max(cx0, 0); cy0 = std::max(cy0, 0);
    cx1 = std::min(cx1, (int)nm.hd.w - 1); cy1 = std::min(cy1, (int)nm.hd.h - 1);
    int W = (cx1 - cx0) / s + 1, H = (cy1 - cy0) / s + 1;
    std::vector<uint8_t> px((size_t)W * H * 3, 0);
    float lo = 1e30f, hi = -1e30f;
    for (int y = cy0; y <= cy1; y += s)
        for (int x = cx0; x <= cx1; x += s) {
            size_t c = (size_t)y * nm.hd.w + x;
            if (nm.start[c + 1] > nm.start[c]) { float u = nm.Up(nm.start[c + 1] - 1); lo = std::min(lo, u); hi = std::max(hi, u); }
        }
    auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
        if (x < 0 || y < 0 || x >= W || y >= H) return;
        uint8_t* p = &px[((size_t)y * W + x) * 3];
        p[0] = b; p[1] = g; p[2] = r;
    };
    for (int y = cy0; y <= cy1; y += s)
        for (int x = cx0; x <= cx1; x += s) {
            size_t c = (size_t)y * nm.hd.w + x;
            if (nm.start[c + 1] == nm.start[c]) continue;
            uint32_t k = nm.start[c + 1] - 1;  // the highest floor
            uint8_t f = nm.nodes[k].flags;
            int X = (x - cx0) / s, Y = (y - cy0) / s;
            if (f & NF_SWIM) { put(X, Y, 30, 70, 200); continue; }
            if (f & NF_CLIFF) { put(X, Y, 230, 140, 30); continue; }
            int v = 70 + (int)(150 * (nm.Up(k) - lo) / std::max(hi - lo, 1.0f));
            int cl = nm.Clear(k);
            if (cl == 0) v = v * 45 / 100; else if (cl == 1) v = v * 75 / 100;
            if (f & NF_SHALLOW) put(X, Y, (uint8_t)(v / 2), (uint8_t)(v * 3 / 4), (uint8_t)v);
            else put(X, Y, (uint8_t)v, (uint8_t)v, (uint8_t)v);
        }
    if (route && !route->empty()) {
        for (size_t i = 1; i < route->size(); ++i) {
            const NavPoint &a = (*route)[i - 1], &b = (*route)[i];
            float ax = (a.x - nm.hd.x0) / nm.hd.cell, ay = (a.y - nm.hd.y0) / nm.hd.cell, bx = (b.x - nm.hd.x0) / nm.hd.cell, by = (b.y - nm.hd.y0) / nm.hd.cell;
            int n = (int)(sqrtf((bx - ax) * (bx - ax) + (by - ay) * (by - ay)) * 2) + 1;
            for (int t = 0; t <= n; ++t) {
                float x = ax + (bx - ax) * t / n, y = ay + (by - ay) * t / n;
                put((int)(x - cx0) / s, (int)(y - cy0) / s, 255, 0, 0);
            }
        }
        for (auto& p : *route) {
            int X = (int)((p.x - nm.hd.x0) / nm.hd.cell - cx0) / s, Y = (int)((p.y - nm.hd.y0) / nm.hd.cell - cy0) / s;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) put(X + dx, Y + dy, 255, 255, 0);
        }
    }
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    int stride = (W * 3 + 3) & ~3;
    uint32_t size = 54 + (uint32_t)stride * H;
    uint8_t hd[54] = {'B', 'M'};
    memcpy(hd + 2, &size, 4);
    uint32_t v32 = 54; memcpy(hd + 10, &v32, 4);
    v32 = 40; memcpy(hd + 14, &v32, 4);
    memcpy(hd + 18, &W, 4);
    memcpy(hd + 22, &H, 4);  // rows from the bottom: y grows up the picture (north up)
    uint16_t v16 = 1; memcpy(hd + 26, &v16, 2);
    v16 = 24; memcpy(hd + 28, &v16, 2);
    fwrite(hd, 1, 54, f);
    std::vector<uint8_t> row(stride, 0);
    for (int y = 0; y < H; ++y) {
        memcpy(row.data(), &px[(size_t)y * W * 3], (size_t)W * 3);
        fwrite(row.data(), 1, stride, f);
    }
    fclose(f);
    printf("picture %dx%d, %d cells a pixel, columns %d..%d, %d..%d\n", W, H, s, cx0, cx1, cy0, cy1);
    return true;
}

// The line a walk follows (from, then the corners), checked every quarter cell against the map:
// samples, samples with no floor near the line's height (through a wall), samples against a wall.
struct LineCheck { int samples = 0, through = 0, touching = 0, close = 0; };
static LineCheck CheckLine(const NavMap& nm, const NavPoint& from, const std::vector<NavPoint>& pts) {
    // walked cell by cell over the map's links, as the character would go
    LineCheck r;
    NavPoint prev = from;
    int64_t cur = nm.NearestNode(from.x, from.y, from.up, 4);
    if (cur < 0) return r;
    for (auto& p : pts) {
        float len = sqrtf((p.x - prev.x) * (p.x - prev.x) + (p.y - prev.y) * (p.y - prev.y)) / nm.hd.cell;
        int n = (int)(len * 4) + 1;
        for (int i = 1; i <= n; ++i) {
            float t = (float)i / n;
            float x = prev.x + (p.x - prev.x) * t, y = prev.y + (p.y - prev.y) * t;
            int c = nm.Col(x, y);
            if (c < 0 || (uint32_t)c == nm.colOf[cur]) continue;
            int cc = (int)nm.colOf[cur];
            int dx = c % (int)nm.hd.w - cc % (int)nm.hd.w, dy = c / (int)nm.hd.w - cc / (int)nm.hd.w, d = -1;
            for (int k = 0; k < 8; ++k)
                if (kNavDX[k] == dx && kNavDY[k] == dy) d = k;
            ++r.samples;
            int64_t nb = d >= 0 ? nm.Link((uint32_t)cur, d) : -1;
            if (nb < 0) {
                ++r.through;
                nb = nm.NodeAt(x, y, nm.Up((uint32_t)cur), 400);
                if (nb < 0) continue;
            }
            cur = nb;
            uint8_t cl = nm.Clear((uint32_t)cur);
            r.touching += cl == 0;
            r.close += cl <= 1;
        }
        prev = p;
    }
    return r;
}

static int NavTool(int argc, char** argv) {
    std::string cmd = argv[1];
    if (cmd == "points" && argc >= 4) {
        // points <nav file> <points file: lines "kind x y name", map inches> : whether each place
        // can be walked to from the first waypoint and back (floors within 3 m of the spot)
        NavMap nm;
        std::wstring f(argv[2], argv[2] + strlen(argv[2]));
        if (!nm.Load(f.c_str())) { printf("cannot load\n"); return 1; }
        struct Pt { std::string kind, name; float x, y; std::vector<uint32_t> cand; };
        std::vector<Pt> pts;
        FILE* pf = fopen(argv[3], "r");
        if (!pf) { printf("no points file\n"); return 1; }
        char line[1024];
        while (fgets(line, sizeof line, pf)) {
            char kind[32];
            float x, y;
            int used = 0;
            if (sscanf(line, "%31s %f %f %n", kind, &x, &y, &used) < 3) continue;
            std::string name = line + used;
            while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
            Pt p{kind, name, x, y, {}};
            int cx = (int)floorf((x - nm.hd.x0) / nm.hd.cell), cy = (int)floorf((y - nm.hd.y0) / nm.hd.cell);
            for (int dy = -3; dy <= 3; ++dy)
                for (int dx = -3; dx <= 3; ++dx) {
                    int x2 = cx + dx, y2 = cy + dy;
                    if (x2 < 0 || y2 < 0 || x2 >= (int)nm.hd.w || y2 >= (int)nm.hd.h) continue;
                    size_t c = (size_t)y2 * nm.hd.w + x2;
                    for (uint32_t k = nm.start[c]; k < nm.start[c + 1]; ++k) p.cand.push_back(k);
                }
            pts.push_back(p);
        }
        fclose(pf);
        size_t n = nm.nodes.size();
        // reverse links, for "and back"
        std::vector<uint32_t> rstart(n + 1, 0), radj;
        for (uint32_t i = 0; i < n; ++i)
            for (int d = 0; d < 8; ++d) { int64_t nb = nm.Link(i, d); if (nb >= 0) ++rstart[nb + 1]; }
        for (size_t i = 0; i < n; ++i) rstart[i + 1] += rstart[i];
        radj.resize(rstart[n]);
        {
            std::vector<uint32_t> fill(rstart.begin(), rstart.end() - 1);
            for (uint32_t i = 0; i < n; ++i)
                for (int d = 0; d < 8; ++d) { int64_t nb = nm.Link(i, d); if (nb >= 0) radj[fill[nb]++] = i; }
        }
        auto flood = [&](uint32_t s, bool back, std::vector<uint8_t>& seen) {
            seen.assign(n, 0);
            std::vector<uint32_t> q{s};
            seen[s] = 1;
            for (size_t i = 0; i < q.size(); ++i) {
                uint32_t c = q[i];
                if (back) {
                    for (uint32_t k = rstart[c]; k < rstart[c + 1]; ++k) if (!seen[radj[k]]) { seen[radj[k]] = 1; q.push_back(radj[k]); }
                } else {
                    for (int d = 0; d < 8; ++d) { int64_t nb = nm.Link(c, d); if (nb >= 0 && !seen[nb]) { seen[nb] = 1; q.push_back((uint32_t)nb); } }
                }
            }
            return q.size();
        };
        // the hub: of the waypoints' floors, the one from which the most waypoints can be reached
        std::vector<uint8_t> fwd, bwd, tmp;
        size_t bestReach = 0;
        int64_t hub = -1;
        int bestWps = -1;
        std::vector<uint8_t> tried(n, 0);
        for (auto& p : pts) {
            if (p.kind != "waypoint") continue;
            for (size_t i = 0; i < p.cand.size(); i += 3) {
                if (tried[p.cand[i]]) continue;
                size_t r = flood(p.cand[i], false, tmp);
                std::vector<uint8_t> back;
                flood(p.cand[i], true, back);
                int wps = 0;
                for (auto& q : pts) {
                    if (q.kind != "waypoint") continue;
                    bool hit = false;
                    for (auto k : q.cand) hit |= tmp[k] && back[k];
                    wps += hit;
                }
                for (auto k : p.cand) if (tmp[k] && back[k]) tried[k] = 1;  // the same region from here
                if (wps > bestWps || (wps == bestWps && r > bestReach)) { bestWps = wps; bestReach = r; hub = p.cand[i]; fwd.swap(tmp); }
            }
        }
        if (hub < 0) { printf("no waypoint on the map\n"); return 1; }
        flood((uint32_t)hub, true, bwd);
        printf("from the hub %zu of %zu floor spots can be walked to\n", bestReach, n);
        std::map<std::string, std::pair<int, int>> tally;
        for (auto& p : pts) {
            bool to = false, both = false;
            for (auto k : p.cand) { to |= fwd[k] != 0; both |= fwd[k] && bwd[k]; }
            auto& t = tally[p.kind];
            ++t.second;
            if (both) { ++t.first; continue; }
            printf("  %s %s (%.0f, %.0f m): %s\n", p.kind.c_str(), p.name.c_str(), p.x * 0.0254f, p.y * 0.0254f,
                   p.cand.empty() ? "no floor within 3 m" : to ? "can be reached but not walked back from" : "cannot be reached on foot");
        }
        for (auto& t : tally) printf("%s: %d of %d reachable\n", t.first.c_str(), t.second.first, t.second.second);
        return 0;
    }
    if (cmd == "stats" && argc >= 4) {
        // stats <nav file> <routes> : random routes 100-500 m long between dry spots, by the old
        // rules and the new: how much swimming, how near walls, how much longer
        NavMap nm;
        std::wstring f(argv[2], argv[2] + strlen(argv[2]));
        if (!nm.Load(f.c_str())) { printf("cannot load\n"); return 1; }
        int want = atoi(argv[3]);
        uint32_t seed = argc >= 5 ? (uint32_t)atoi(argv[4]) : 12345;
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return seed >> 8; };
        struct Tot { int routes = 0, swimRoutes = 0, swimNodes = 0; double len = 0; LineCheck lc; } tot[2];
        int tries = 0, done = 0;
        while (done < want && tries < want * 50) {
            ++tries;
            uint32_t a = rnd() % nm.nodes.size(), b = rnd() % nm.nodes.size();
            if ((nm.nodes[a].flags | nm.nodes[b].flags) & (NF_SWIM | NF_SHALLOW | NF_CLIFF)) continue;
            NavPoint pa, pb;
            nm.Center(a, pa);
            nm.Center(b, pb);
            float d = sqrtf((pa.x - pb.x) * (pa.x - pb.x) + (pa.y - pb.y) * (pa.y - pb.y)) * 0.0254f;
            if (d < 100 || d > 500) continue;
            std::vector<NavPoint> out[2];
            float len[2];
            int swim[2];
            bool ok = true;
            for (int m = 0; m < 2 && ok; ++m) {
                nm.oldRules = m == 0;
                bool partial;
                std::string why;
                ok = nm.Route(pa, pb, out[m], partial, why) && !partial;
                len[m] = nm.lastLength * 0.0254f;
                swim[m] = nm.lastSwim;
            }
            if (!ok) continue;
            ++done;
            if (swim[0] != swim[1])
                printf("  swimming differs: %.1f %.1f %.1f -> %.1f %.1f %.1f: old %d swum %.0f m, new %d swum %.0f m\n", pa.x * 0.0254f, pa.y * 0.0254f,
                       pa.up * 0.0254f, pb.x * 0.0254f, pb.y * 0.0254f, pb.up * 0.0254f, swim[0], len[0], swim[1], len[1]);
            for (int m = 0; m < 2; ++m) {
                Tot& t = tot[m];
                ++t.routes;
                t.swimRoutes += swim[m] > 0;
                t.swimNodes += swim[m];
                t.len += len[m];
                LineCheck lc = CheckLine(nm, pa, out[m]);
                t.lc.samples += lc.samples;
                t.lc.through += lc.through;
                t.lc.touching += lc.touching;
                t.lc.close += lc.close;
            }
        }
        for (int m = 0; m < 2; ++m) {
            Tot& t = tot[m];
            printf("%s: %d routes, %.0f m on average, %d swam (%d m swum), walked line: %.2f%% blocked, %.2f%% against walls, %.2f%% within a step of one\n",
                   m ? "new" : "old", t.routes, t.len / std::max(t.routes, 1), t.swimRoutes, t.swimNodes, 100.0 * t.lc.through / std::max(t.lc.samples, 1),
                   100.0 * t.lc.touching / std::max(t.lc.samples, 1), 100.0 * t.lc.close / std::max(t.lc.samples, 1));
        }
        return 0;
    }
    if (cmd == "strip" && argc >= 6) {
        // strip <nav file> x y up (meters): the fence test at that floor, axis by axis
        NavMap nm;
        std::wstring f(argv[2], argv[2] + strlen(argv[2]));
        if (!nm.Load(f.c_str())) { printf("cannot load\n"); return 1; }
        int64_t m = nm.NodeAt((float)atof(argv[3]) / 0.0254f, (float)atof(argv[4]) / 0.0254f, (float)atof(argv[5]) / 0.0254f, 60);
        if (m < 0) { printf("no floor there\n"); return 1; }
        printf("node %lld at %.2f m, strip %d; links:", (long long)m, nm.Up((uint32_t)m) * 0.0254f, (int)nm.IsStrip((uint32_t)m));
        for (int d = 0; d < 8; ++d) {
            int64_t nb = nm.Link((uint32_t)m, d);
            if (nb >= 0) printf(" %d:%.2f", d, nm.Up((uint32_t)nb) * 0.0254f); else printf(" %d:-", d);
        }
        printf("\n");
        { int count = 0, extent = 0; nm.TopRegion((uint32_t)m, count, extent); printf("top region: %d floors, %d long\n", count, extent); }
        for (int axis = 0; axis < 0; ++axis) {
            int across = (axis + 2) & 3;
            (void)across;
        }
        return 0;
    }
    if (cmd == "cols" && argc >= 6) {
        // cols <nav file> x y r (meters): the floors of each column round a point, top one first
        NavMap nm;
        std::wstring f(argv[2], argv[2] + strlen(argv[2]));
        if (!nm.Load(f.c_str())) { printf("cannot load\n"); return 1; }
        float x = (float)atof(argv[3]) / 0.0254f, y = (float)atof(argv[4]) / 0.0254f;
        int r = atoi(argv[5]);
        int cx = (int)((x - nm.hd.x0) / nm.hd.cell), cy = (int)((y - nm.hd.y0) / nm.hd.cell);
        for (int dy = r; dy >= -r; --dy) {
            for (int dx = -r; dx <= r; ++dx) {
                size_t c = (size_t)(cy + dy) * nm.hd.w + (cx + dx);
                if (nm.start[c + 1] == nm.start[c]) { printf("   ----"); continue; }
                uint32_t k = nm.start[c + 1] - 1;
                printf(" %5.1f%c", nm.Up(k) * 0.0254f, nm.nodes[k].flags & NF_SWIM ? 'w' : (nm.start[c + 1] - nm.start[c] > 1 ? '+' : ' '));
            }
            printf("\n");
        }
        return 0;
    }
    if (cmd == "picture" && argc >= 4) {
        // picture <nav file> <out.bmp> [x0 y0 x1 y1 meters] : the whole map, or that part of it
        NavMap nm;
        std::wstring f(argv[2], argv[2] + strlen(argv[2]));
        if (!nm.Load(f.c_str())) { printf("cannot load\n"); return 1; }
        int cx0 = 0, cy0 = 0, cx1 = (int)nm.hd.w - 1, cy1 = (int)nm.hd.h - 1;
        if (argc >= 8) {
            cx0 = (int)((atof(argv[4]) / 0.0254f - nm.hd.x0) / nm.hd.cell); cy0 = (int)((atof(argv[5]) / 0.0254f - nm.hd.y0) / nm.hd.cell);
            cx1 = (int)((atof(argv[6]) / 0.0254f - nm.hd.x0) / nm.hd.cell); cy1 = (int)((atof(argv[7]) / 0.0254f - nm.hd.y0) / nm.hd.cell);
        }
        int s = std::max(1, std::max(cx1 - cx0, cy1 - cy0) / 1400 + 1);
        printf("map %.0f..%.0f, %.0f..%.0f m\n", nm.hd.rect[0] * 0.0254f, nm.hd.rect[2] * 0.0254f, nm.hd.rect[1] * 0.0254f, nm.hd.rect[3] * 0.0254f);
        return Picture(nm, argv[3], cx0, cy0, cx1, cy1, s, nullptr) ? 0 : 1;
    }
    if (cmd == "locate" && argc >= 4) {
        // which walking map a log's positions are on, and how many of them stand on a floor node
        auto pos = LogPositions(argv[3]);
        printf("%zu positions\n", pos.size());
        if (pos.empty()) return 1;
        for (auto& file : NavFiles(argv[2])) {
            NavHeader hd;
            if (!NavMap::ReadHeader(file.c_str(), hd)) continue;
            int inside = 0;
            for (auto& p : pos) inside += p.x >= hd.rect[0] && p.x <= hd.rect[2] && p.y >= hd.rect[1] && p.y <= hd.rect[3];
            bool anyInside = inside >= (int)pos.size() * 9 / 10;
            for (auto& p : pos) {
                float ys = -p.y, xs = -p.x;
                (void)ys; (void)xs;
            }
            int insideFlip = 0;
            for (auto& p : pos) insideFlip += p.x >= hd.rect[0] && p.x <= hd.rect[2] && -p.y >= hd.rect[1] && -p.y <= hd.rect[3];
            if (!anyInside && insideFlip < (int)pos.size() * 9 / 10) continue;
            NavMap nm;
            if (!nm.Load(file.c_str())) continue;
            {
                // scores for a few ways the coordinates might be turned
                const char* names[6] = {"as is", "y flipped", "x flipped", "both flipped", "up flipped", "y flipped, up flipped"};
                for (int v = 0; v < 6; ++v) {
                    int on = 0;
                    for (auto& p : pos) {
                        float x = (v == 2 || v == 3) ? -p.x : p.x, y = (v == 1 || v == 3 || v == 5) ? -p.y : p.y, up = (v >= 4) ? -p.up : p.up;
                        on += nm.NearestNode(x, y, up, 2, 80) >= 0;
                    }
                    if (on > (int)pos.size() / 4) printf("%ls: %s %d of %zu within 2 m\n", file.c_str(), names[v], on, pos.size());
                }
            }
            int on = 0, near2 = 0;
            for (auto& p : pos) {
                on += nm.NodeAt(p.x, p.y, p.up, 30) >= 0;
                near2 += nm.NearestNode(p.x, p.y, p.up, 2, 80) >= 0;
            }
            if (on * 2 >= (int)pos.size()) printf("%ls: %d of %zu on a floor node, %d within 2 m\n", file.c_str(), on, pos.size(), near2);
        }
        return 0;
    }
    if (cmd == "heights" && argc >= 4) {
        // for each logged position: the floors in its column and the nearest one's height difference
        NavMap nm;
        std::wstring f(argv[2], argv[2] + strlen(argv[2]));
        if (!nm.Load(f.c_str())) { printf("cannot load\n"); return 1; }
        for (auto& p : LogPositions(argv[3])) {
            int c = nm.Col(p.x, p.y);
            printf("%.1f,%.1f up %.2f m:", p.x * 0.0254f, p.y * 0.0254f, p.up * 0.0254f);
            if (c >= 0)
                for (uint32_t k = nm.start[c]; k < nm.start[c + 1]; ++k) printf(" %.2f%s", nm.Up(k) * 0.0254f, nm.nodes[k].flags & NF_SWIM ? "w" : "");
            printf("\n");
        }
        return 0;
    }
    if (cmd == "route" && argc >= 9) {
        // route <nav file> x1 y1 up1 x2 y2 up2 (meters)
        NavMap nm;
        std::wstring f(argv[2], argv[2] + strlen(argv[2]));
        if (!nm.Load(f.c_str())) { printf("cannot load\n"); return 1; }
        NavPoint a{(float)atof(argv[3]) / 0.0254f, (float)atof(argv[4]) / 0.0254f, (float)atof(argv[5]) / 0.0254f, 0};
        NavPoint b{(float)atof(argv[6]) / 0.0254f, (float)atof(argv[7]) / 0.0254f, (float)atof(argv[8]) / 0.0254f, 0};
        // a height of "t": the top floor there
        for (NavPoint* p : {&a, &b}) {
            const char* arg = p == &a ? argv[5] : argv[8];
            int c = nm.Col(p->x, p->y);
            if (arg[0] == 't' && c >= 0 && nm.start[c + 1] > nm.start[c]) p->up = nm.Up(nm.start[c + 1] - 1);
        }
        std::vector<NavPoint> out;
        bool partial;
        std::string why;
        DWORD t0 = GetTickCount();
        nm.oldRules = getenv("NAV_OLD") != nullptr;
        // NAV_BLOCK=x,y,r (meters): steps from nodes within r of x,y cost 60 times as much, as where
        // the mod's walk was stopped
        std::function<float(uint32_t, int)> extra;
        float bx = 0, by = 0, br = 0;
        if (getenv("NAV_BLOCK") && sscanf(getenv("NAV_BLOCK"), "%f,%f,%f", &bx, &by, &br) == 3)
            extra = [&](uint32_t node, int) -> float {
                NavPoint p;
                nm.Center(node, p);
                float dx = p.x * 0.0254f - bx, dy = p.y * 0.0254f - by;
                return dx * dx + dy * dy <= br * br ? 60.0f : 1.0f;
            };
        // NAV_OPEN=x,y;x,y (meters): gates there (their fence pieces passable for this route)
        std::vector<NavPoint> gates;
        if (const char* go = getenv("NAV_OPEN")) {
            std::string s = go;
            size_t at = 0;
            while (at < s.size()) {
                size_t e = s.find(';', at);
                float gx, gy;
                if (sscanf(s.substr(at, e == std::string::npos ? std::string::npos : e - at).c_str(), "%f,%f", &gx, &gy) == 2) {
                    NavPoint g{gx / 0.0254f, gy / 0.0254f, a.up, 0};
                    gates.push_back(g);
                }
                if (e == std::string::npos) break;
                at = e + 1;
            }
        }
        std::vector<NavMap::CutLink> opened;
        nm.OpenNear(gates, 4.0f / 0.0254f, opened);
        if (!gates.empty()) printf("%zu fence ways opened for %zu gates\n", opened.size(), gates.size());
        bool ok = nm.Route(a, b, out, partial, why, extra ? &extra : nullptr);
        nm.CloseAgain(opened);
        printf("%s%s%s: %zu corners, cost %.0f, %zu nodes looked at, %lu ms\n", ok ? "route" : "no route", partial ? " (partial: " : "",
               partial ? (why + ")").c_str() : "", out.size(), nm.lastCost, nm.lastExpanded, GetTickCount() - t0);
        float len = 0;
        NavPoint prev = a;
        for (auto& p : out) {
            len += sqrtf((p.x - prev.x) * (p.x - prev.x) + (p.y - prev.y) * (p.y - prev.y)) * 0.0254f;
            printf("  %.1f, %.1f height %.1f%s%s%s  (%.0f m along)\n", p.x * 0.0254f, p.y * 0.0254f, p.up * 0.0254f, p.flags & NF_SWIM ? " swim" : "",
                   p.flags & NF_CLIFF ? " cliff edge" : "", (p.flags & NF_JUMP) ? " JUMP LANDING" : (p.flags & NF_EDGE ? " edge" : ""), len);
            prev = p;
        }
        printf("swum %d, drops %d, cliff-edge nodes %d, %.0f m along the nodes\n", nm.lastSwim, nm.lastDrops, nm.lastCliff, nm.lastLength * 0.0254f);
        if (argc >= 10 && !out.empty()) {
            // and a picture of it: the route's box and 40 m round it
            float mx0 = std::min(a.x, b.x), mx1 = std::max(a.x, b.x), my0 = std::min(a.y, b.y), my1 = std::max(a.y, b.y);
            for (auto& p : out) { mx0 = std::min(mx0, p.x); mx1 = std::max(mx1, p.x); my0 = std::min(my0, p.y); my1 = std::max(my1, p.y); }
            int m = (int)(40 / 0.0254f / nm.hd.cell);
            int cx0 = (int)((mx0 - nm.hd.x0) / nm.hd.cell) - m, cx1 = (int)((mx1 - nm.hd.x0) / nm.hd.cell) + m;
            int cy0 = (int)((my0 - nm.hd.y0) / nm.hd.cell) - m, cy1 = (int)((my1 - nm.hd.y0) / nm.hd.cell) + m;
            std::vector<NavPoint> line{a};
            line.insert(line.end(), out.begin(), out.end());
            Picture(nm, argv[9], cx0, cy0, cx1, cy1, std::max(1, std::max(cx1 - cx0, cy1 - cy0) / 1400 + 1), &line);
        }
        return 0;
    }
    return 1;
}

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: navbuild scan|info|build <Gw2.dat> ...\n"); return 1; }
    std::string cmd = argv[1];
    if (cmd == "locate" || cmd == "route" || cmd == "heights" || cmd == "picture" || cmd == "stats" || cmd == "points" || cmd == "cols" || cmd == "strip") return NavTool(argc, argv);
    Dat dat;
    try {
        dat.Open(argv[2]);
    } catch (std::exception& e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    fprintf(stderr, "%zu entries\n", dat.entries.size());
    if (getenv("NAV_CONV")) g_convention = atoi(getenv("NAV_CONV"));
    if (getenv("NAV_NOFLIP")) g_flipZ = false;
    if (cmd == "scan" && argc >= 4) {
        std::string out = argv[3];
        CreateDirectoryA(out.c_str(), nullptr);
        FILE* f = fopen((out + "\\maps.txt").c_str(), "w");
        size_t found = 0;
        for (uint32_t i = 16; i < dat.entries.size(); ++i) {
            const DatEntry& e = dat.entries[i];
            if (!(e.flags & 1) || e.size < 16) continue;
            try {
                auto head = dat.Peek(i, 12);
                if (head.size() >= 12 && head[0] == 'P' && head[1] == 'F' && !memcmp(&head[8], "mapc", 4)) {
                    fprintf(f, "%u %u %u %llu\n", i, dat.baseId[i], dat.fileId[i], (unsigned long long)e.size);
                    ++found;
                }
            } catch (...) {
            }
            if (i % 100000 == 0) fprintf(stderr, "  %u / %zu, %zu maps\n", i, dat.entries.size(), found);
        }
        fclose(f);
        fprintf(stderr, "%zu map files\n", found);
        return 0;
    }
    if (cmd == "info" && argc >= 4) {
        uint32_t id = (uint32_t)strtoul(argv[3], nullptr, 10);
        uint32_t idx = dat.byId.count(id) ? dat.byId[id] : id;
        auto data = dat.Read(idx);
        Pf pf;
        if (!pf.Parse(data)) { fprintf(stderr, "not a PF file\n"); return 1; }
        printf("entry %u, ids %u/%u, %zu bytes, type %s, %s pointers\n", idx, dat.baseId[idx], dat.fileId[idx], data.size(),
               Fcc(pf.type).c_str(), pf.wide ? "64-bit" : "32-bit");
        for (auto& c : pf.chunks) printf("  %s v%u %zu bytes\n", Fcc(c.magic).c_str(), c.version, c.size);
        MapData m;
        std::string err;
        if (!LoadMap(pf, m, err)) printf("map: %s\n", err.c_str());
        PrintMap(m);
        if (argc >= 5 && !strcmp(argv[4], "check")) CheckConventions(m);
        if (argc >= 5 && !strcmp(argv[4], "terrain"))
            for (int v = 0; v < 8; ++v) {
                g_terrainVariant = v;
                MapData t;
                LoadMap(pf, t, err);
                int ok = 0, total = 0;
                for (auto& p : t.places) {
                    if (p.kind != 1) continue;
                    float tz = TerrainZ(t, p.t.x, p.t.y);
                    if (tz == kHole) continue;
                    ++total;
                    ok += fabsf(p.t.z - tz) < 150;
                }
                printf("terrain layout %d: %d of %d props within 4 m of the ground\n", v, ok, total);
                {
                    // the fixed collision (obstacles and zones) against this terrain layout
                    const float sc2[2] = {1.0f, 32.0f};
                    for (float sc : sc2)
                        for (int flip = 0; flip < 2; ++flip) {
                            size_t onTerrain = 0, all = 0;
                            std::vector<uint32_t> ms;
                            for (auto& p : t.places) {
                                if (p.kind == 1) continue;
                                PlacementMeshes(t, p, ms);
                                for (auto mi : ms)
                                    for (size_t k = 0; k < t.meshes[mi].v.size(); k += 7) {
                                        auto& vv = t.meshes[mi].v[k];
                                        float wx = p.t.x + vv.x * sc, wy = p.t.y + vv.y * sc, wz = p.t.z + (flip ? -vv.z : vv.z) * sc;
                                        float tz = TerrainZ(t, wx, wy);
                                        if (tz == kHole) continue;
                                        ++all;
                                        onTerrain += fabsf(wz - tz) < 60;
                                    }
                            }
                            printf("   fixed collision scale %.0f flip %d: %zu of %zu vertices on the terrain\n", sc, flip, onTerrain, all);
                        }
                }
                if (v != 1) continue;
                const float scales[3] = {1.0f, 32.0f, 39.37f};
                for (float sc : scales) {
                    int c0 = 0, cf = 0, cn = 0, n = 0;
                    std::vector<uint32_t> ms;
                    for (auto& p : t.places) {
                        if (p.kind != 1 || fabsf(p.r.x) + fabsf(p.r.y) + fabsf(p.r.z) > 0.02f) continue;
                        float tz = TerrainZ(t, p.t.x, p.t.y);
                        if (tz == kHole) continue;
                        PlacementMeshes(t, p, ms);
                        if (ms.empty()) continue;
                        float lo = 1e30f, hi = -1e30f;
                        for (auto mi : ms) for (auto& vv : t.meshes[mi].v) { lo = std::min(lo, vv.z); hi = std::max(hi, vv.z); }
                        ++n;
                        c0 += fabsf(p.t.z - tz) < 60;
                        cf += fabsf(p.t.z - lo * sc * p.scale - tz) < 60;   // z flipped: model -z, lowest point is -lo
                        cn += fabsf(p.t.z + hi * sc * p.scale - tz) < 60;
                    }
                    printf("  unrotated props, scale %.2f: pivot %d, flipped bottom %d, unflipped bottom %d of %d within 1.5 m\n", sc, c0, cf, cn, n);
                }
            }
        return 0;
    }
    if (cmd == "build" && argc >= 4) {
        std::string out = argv[3];
        CreateDirectoryA(out.c_str(), nullptr);
        std::vector<uint32_t> ids;
        for (int a = 4; a < argc; ++a) {
            uint32_t id = (uint32_t)strtoul(argv[a], nullptr, 10);
            ids.push_back(dat.byId.count(id) ? dat.byId[id] : id);
        }
        if (ids.empty()) ids = LoadList(out);
        FILE* report = fopen((out + "\\report.txt").c_str(), ids.size() > 1 ? "w" : "a");
        int ok = 0, failed = 0;
        for (uint32_t idx : ids) {
            uint32_t fid = dat.fileId[idx] ? dat.fileId[idx] : dat.baseId[idx];
            uint32_t base = dat.baseId[idx];
            DWORD t0 = GetTickCount();
            std::string err, summary;
            try {
                auto data = dat.Read(idx);
                Pf pf;
                MapData m;
                if (!pf.Parse(data)) err = "not a PF file";
                else if (LoadMap(pf, m, err)) {
                    char name[64];
                    snprintf(name, sizeof name, "\\%u.nav", base);
                    g_navBaseId = base;
                    if (!BuildNav(m, out + name, summary, err)) summary.clear();
                }
            } catch (std::exception& e) {
                err = e.what();
            }
            if (err.empty()) ++ok; else ++failed;
            fprintf(report, "%u %u %s%s (%lu ms)\n", base, fid, err.empty() ? "ok " : "FAILED ", err.empty() ? summary.c_str() : err.c_str(),
                    GetTickCount() - t0);
            fflush(report);
            fprintf(stderr, "%u: %s%s\n", base, err.empty() ? "" : "FAILED ", err.empty() ? summary.c_str() : err.c_str());
        }
        fclose(report);
        fprintf(stderr, "%d built, %d failed\n", ok, failed);
        return failed ? 2 : 0;
    }
    fprintf(stderr, "unknown command\n");
    return 1;
}
