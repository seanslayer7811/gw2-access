// Using a walking map (navformat.h): loading it, finding where a point stands on it, and the
// best route between two points (A* over the floor nodes, then straightened). Shared by navbuild
// (offline checks) and the mod. Needs cabinet.lib (Windows' own decompression).
#pragma once
#include "navformat.h"
#include <windows.h>
#include <compressapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <queue>
#include <string>
#include <vector>

static const int kNavDX[8] = {0, 1, 1, 1, 0, -1, -1, -1};  // N NE E SE S SW W NW
static const int kNavDY[8] = {1, 1, 0, -1, -1, -1, 0, 1};

struct NavPoint { float x, y, up; uint8_t flags; };

struct NavMap {
    NavHeader hd{};
    std::vector<int16_t> coarse;
    std::vector<uint32_t> start;  // first node of each column; start[W*H] = node count
    std::vector<NavNode> nodes;
    std::vector<uint32_t> colOf;  // the column of each node
    // A* scratch, kept between searches
    std::vector<float> g;
    std::vector<int32_t> parent;
    std::vector<uint32_t> stamp;
    uint32_t search = 0;

    // Why the last ReadHeader / Load failed (for the mod's log): a step and a Windows error code.
    static inline const char* lastFail = "";
    static inline DWORD lastError = 0;

    // Windows' own file reading (no C runtime streams), shared with other readers.
    struct File {
        HANDLE h = INVALID_HANDLE_VALUE;
        explicit File(const wchar_t* path) {
            h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            if (h == INVALID_HANDLE_VALUE) { lastFail = "open"; lastError = GetLastError(); }
        }
        ~File() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
        bool Read(void* p, size_t n) {
            uint8_t* b = (uint8_t*)p;
            while (n) {
                DWORD want = n > (1u << 30) ? (1u << 30) : (DWORD)n, got = 0;
                if (!ReadFile(h, b, want, &got, nullptr) || !got) { lastFail = "read"; lastError = GetLastError(); return false; }
                b += got;
                n -= got;
            }
            return true;
        }
    };

    static bool ReadHeader(const wchar_t* path, NavHeader& hd) {
        lastFail = "";
        lastError = 0;
        File f(path);
        if (f.h == INVALID_HANDLE_VALUE || !f.Read(&hd, sizeof hd)) return false;
        if (memcmp(hd.magic, "GNAV", 4) || hd.version != 2) { lastFail = "not a version 2 walking map"; lastError = 0; return false; }
        return true;
    }

    bool Load(const wchar_t* path) {
        lastFail = "";
        lastError = 0;
        File f(path);
        if (f.h == INVALID_HANDLE_VALUE) return false;
        bool ok = false;
        if (f.Read(&hd, sizeof hd) && !memcmp(hd.magic, "GNAV", 4) && hd.version == 2) {
            coarse.resize((size_t)hd.cw * hd.chh * 2);
            std::vector<uint8_t> packed(hd.bodyPacked), body(hd.bodyRaw);
            DECOMPRESSOR_HANDLE dh = nullptr;
            SIZE_T got = 0;
            if (f.Read(coarse.data(), coarse.size() * 2) && f.Read(packed.data(), packed.size())) {
                if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &dh)) { lastFail = "decompressor"; lastError = GetLastError(); }
                else {
                    ok = Decompress(dh, packed.data(), packed.size(), body.data(), body.size(), &got) && got == body.size();
                    if (!ok) { lastFail = "decompress"; lastError = GetLastError(); }
                    CloseDecompressor(dh);
                }
            }
            size_t cols = (size_t)hd.w * hd.h;
            size_t nn = hd.nodes;
            if (ok && body.size() >= cols && (body.size() - cols) == nn * 7) {
                start.resize(cols + 1);
                start[0] = 0;
                for (size_t i = 0; i < cols; ++i) start[i + 1] = start[i] + body[i];
                nodes.resize(nn);
                const uint8_t* lo = body.data() + cols;
                const uint8_t* hi = lo + nn;
                const uint8_t* fl = hi + nn;
                const uint8_t* lp = fl + nn;
                int16_t prev = 0;
                for (size_t i = 0; i < nn; ++i) {
                    prev = (int16_t)(prev + (int16_t)(uint16_t)(lo[i] | (hi[i] << 8)));
                    nodes[i].h = prev;
                    nodes[i].flags = fl[i];
                    nodes[i].pad = 0;
                    nodes[i].links = (uint32_t)lp[i] | ((uint32_t)lp[nn + i] << 8) | ((uint32_t)lp[2 * nn + i] << 16) | ((uint32_t)lp[3 * nn + i] << 24);
                }
                colOf.resize(hd.nodes);
                for (size_t i = 0; i < cols; ++i)
                    for (uint32_t k = start[i]; k < start[i + 1]; ++k) colOf[k] = (uint32_t)i;
                ok = start[cols] == hd.nodes;
                if (ok) CutRidgeClimbs();
                if (ok) AddJumpLinks();
                if (ok) ComputeClearance();
                if (ok) ComputeCliffNear();
                else lastFail = "node counts do not add up";
            } else {
                if (ok) lastFail = "body size wrong";
                ok = false;
            }
        } else if (!*lastFail) {
            lastFail = "not a version 2 walking map";
        }
        return ok;
    }

    // Fences, rails and low walls: their tops are flat and within a climb of the ground, so the map
    // lets a route step up onto them and down the other side, and in the game the character stops
    // at them. A top that is a narrow strip (at most 3 steps across) with lower ground on both
    // sides (0.3 to 2.3 m down, not water), running on flat for 6 m or more the other way, is one: no
    // way onto it from off it at all (stepping off it stays). Slopes and stairs keep rising, so they are not strips;
    // a platform is not long and narrow; a bridge is walked onto at its ends, by small steps.
    static constexpr float kStripClimb = 12.0f;  // inches: more than this up onto a strip is a climb over a fence (curbs are less)
    int cutClimbs = 0, jumpLinks = 0;
    // A raised top's region: the floors joined to m by small steps (each within 0.65 m of the last:
    // a fence's top bumps at its posts; none more than 1.2 m off m's height), up to 80 of them;
    // extent its length in steps.
    void TopRegion(uint32_t m, int& count, int& extent) const {
        std::vector<uint32_t> q{m};
        float top = Up(m);
        int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
        for (size_t i = 0; i < q.size() && q.size() < 80; ++i) {
            uint32_t c = q[i];
            int x = (int)(colOf[c] % hd.w), y = (int)(colOf[c] / hd.w);
            minx = std::min(minx, x); maxx = std::max(maxx, x); miny = std::min(miny, y); maxy = std::max(maxy, y);
            for (int d = 0; d < 8; ++d) {
                int64_t nb = Link(c, d);
                if (nb < 0 || fabsf(Up((uint32_t)nb) - Up(c)) > 26.0f || fabsf(Up((uint32_t)nb) - top) > 48.0f) continue;
                if (std::find(q.begin(), q.end(), (uint32_t)nb) == q.end()) q.push_back((uint32_t)nb);
            }
        }
        count = (int)q.size();
        extent = std::max(maxx - minx, maxy - miny) + 1;
    }
    bool IsStrip(uint32_t m) const {
        float top = Up(m);
        bool narrow = false;
        for (int axis = 0; axis < 4 && !narrow; ++axis) {  // N-S, NE-SW, E-W, SE-NW
            bool lowBoth = true;
            for (int side = 0; side < 2 && lowBoth; ++side) {
                int d = axis + side * 4;
                uint32_t cur = m;
                bool low = false;
                for (int step = 0; step < 4; ++step) {
                    int64_t nb = Link(cur, d);
                    if (nb < 0) break;  // that way ends: a drop too deep for a link, or a wall
                    float u = Up((uint32_t)nb);
                    if (u < Up(cur) - kStripClimb) {
                        // down off the top: a fence's side is 0.3 to 2.3 m down and dry; deeper or
                        // water is under a bridge
                        low = u >= top - 90.0f && !(nodes[nb].flags & NF_SWIM);
                        break;
                    }
                    if (u > top + 30.0f || fabsf(u - Up(cur)) > 16.0f) break;  // rising on: a slope, not a top
                    cur = (uint32_t)nb;
                }
                lowBoth = low;
            }
            narrow = lowBoth;
        }
        if (!narrow) return false;
        // long and thin: a fence's top runs on (5 m or more) and is at most about four steps wide;
        // a platform or a crate is about as wide as it is long
        int count = 0, extent = 0;
        TopRegion(m, count, extent);
        return extent >= 5 && count <= 4 * extent;
    }
    void CutRidgeClimbs() {
        size_t n = nodes.size();
        std::vector<uint8_t> strip(n, 2);  // 2 not looked at yet
        std::vector<std::pair<uint32_t, int>> cut;
        for (uint32_t a = 0; a < n; ++a)
            for (int d = 0; d < 8; ++d) {
                int64_t b = Link(a, d);
                if (b < 0 || Up((uint32_t)b) < Up(a) - kStripClimb) continue;  // stepping down off it stays
                if (strip[b] == 2) strip[b] = IsStrip((uint32_t)b) ? 1 : 0;
                if (!strip[b]) continue;
                if (strip[a] == 2) strip[a] = IsStrip(a) ? 1 : 0;
                if (!strip[a]) cut.push_back({a, d});  // onto a fence's top from anywhere off it: no way
            }
        cutLinks.clear();
        for (auto& c : cut) {
            cutLinks.push_back({c.first, (uint8_t)c.second, (uint8_t)((nodes[c.first].links >> (c.second * 4)) & 15)});
            nodes[c.first].links &= ~(15u << (c.second * 4));
        }
        cutClimbs = (int)cut.size();
    }

    // Gates and doors in fences: the game's map data has a gate shut (its panel is a fence's top), and
    // in the game F opens it. For one route, the ways cut onto fence tops within reach of a gate the
    // game shows are opened again (spots: gates' and doors' positions); afterwards shut again.
    struct CutLink { uint32_t node; uint8_t d, value; };
    std::vector<CutLink> cutLinks;
    void OpenNear(const std::vector<NavPoint>& spots, float reach, std::vector<CutLink>& opened) {
        opened.clear();
        if (spots.empty()) return;
        for (auto& c : cutLinks) {
            NavPoint p;
            Center(c.node, p);
            for (auto& s : spots) {
                float dx = p.x - s.x, dy = p.y - s.y;
                if (dx * dx + dy * dy <= reach * reach && fabsf(p.up - s.up) < 120.0f) {
                    nodes[c.node].links |= (uint32_t)c.value << (c.d * 4);
                    opened.push_back(c);
                    break;
                }
            }
        }
    }
    void CloseAgain(const std::vector<CutLink>& opened) {
        for (auto& c : opened) nodes[c.node].links &= ~(15u << (c.d * 4));
    }

    // Jumps: a ledge, platform, step or rock too high to walk up (over 0.9 m) but low enough to
    // jump onto (1.5 m at most), straight ahead (N, E, S, W), when its top is not a fence's. Such a
    // step becomes a way, costing a little more; the route keeps its take-off and landing as corners
    // and marks the landing (NF_JUMP), and the walk presses Space there.
    static constexpr float kJumpUp = 60.0f;  // inches
    std::vector<uint64_t> jumps;  // node * 8 + direction, sorted
    bool IsJump(uint32_t a, int d) const { return std::binary_search(jumps.begin(), jumps.end(), (uint64_t)a * 8 + d); }
    void AddJumpLinks() {
        size_t n = nodes.size();
        std::vector<std::pair<uint32_t, uint32_t>> add;  // (node, direction | link value << 8)
        for (uint32_t a = 0; a < n; ++a) {
            if (nodes[a].flags & NF_SWIM) continue;
            uint32_t c = colOf[a];
            int x = (int)(c % hd.w), y = (int)(c / hd.w);
            for (int d = 0; d < 8; d += 2) {
                if ((nodes[a].links >> (d * 4)) & 15) continue;  // a way already
                int x2 = x + kNavDX[d], y2 = y + kNavDY[d];
                if (x2 < 0 || y2 < 0 || x2 >= (int)hd.w || y2 >= (int)hd.h) continue;
                size_t c2 = (size_t)y2 * hd.w + x2;
                int best = -1;
                float bestUp = 1e30f;
                for (uint32_t k = start[c2]; k < start[c2 + 1]; ++k) {
                    float dh = Up(k) - Up(a);
                    if (dh > 36.0f && dh <= kJumpUp && dh < bestUp && !(nodes[k].flags & NF_SWIM)) { bestUp = dh; best = (int)(k - start[c2]); }
                }
                if (best < 0 || best > 14) continue;
                if (IsStrip(start[c2] + best)) continue;  // a fence's top: not jumped onto
                add.push_back({a, (uint32_t)d | (uint32_t)(best + 1) << 8});
            }
        }
        jumps.clear();
        for (auto& j : add) {
            int d = j.second & 255;
            nodes[j.first].links |= (j.second >> 8) << (d * 4);
            jumps.push_back((uint64_t)j.first * 8 + d);
        }
        std::sort(jumps.begin(), jumps.end());
        jumpLinks = (int)jumps.size();
    }
    // How far each node is from the nearest wall, fence, ledge or bank (a side with no way on), in
    // steps: 0 right against it, 1, 2, 3 or more. Routes keep off walls by this, so the walk does
    // not catch on a building's corner or run along a fence.
    std::vector<uint8_t> clear;
    void ComputeClearance() {
        size_t n = nodes.size();
        clear.assign(n, 3);
        std::vector<uint32_t> q;
        for (uint32_t i = 0; i < n; ++i) {
            uint32_t l = nodes[i].links;
            if (!(l & 0xF) || !(l >> 8 & 0xF) || !(l >> 16 & 0xF) || !(l >> 24 & 0xF)) { clear[i] = 0; q.push_back(i); }
        }
        for (size_t at = 0; at < q.size(); ++at) {
            uint32_t c = q[at];
            uint8_t v = clear[c];
            if (v >= 2) continue;
            for (int d = 0; d < 8; ++d) {
                int64_t nb = Link(c, d);
                if (nb >= 0 && clear[nb] > v + 1) { clear[nb] = (uint8_t)(v + 1); q.push_back((uint32_t)nb); }
            }
        }
    }
    uint8_t Clear(uint32_t node) const { return clear.empty() ? 3 : clear[node]; }

    // How near each node is to the edge of a drop (a cliff edge node): 0 on it, 1, 2, 3 or more.
    // Routes keep a step or two back from it where there is room, so a slip does not go over.
    std::vector<uint8_t> cliffNear;
    void ComputeCliffNear() {
        size_t n = nodes.size();
        cliffNear.assign(n, 3);
        std::vector<uint32_t> q;
        for (uint32_t i = 0; i < n; ++i)
            if (nodes[i].flags & NF_CLIFF) { cliffNear[i] = 0; q.push_back(i); }
        for (size_t at = 0; at < q.size(); ++at) {
            uint32_t c = q[at];
            uint8_t v = cliffNear[c];
            if (v >= 2) continue;
            for (int d = 0; d < 8; ++d) {
                int64_t nb = Link(c, d);
                if (nb >= 0 && cliffNear[nb] > v + 1) { cliffNear[nb] = (uint8_t)(v + 1); q.push_back((uint32_t)nb); }
            }
        }
    }

    // Where a route from a character starts: the floor nearest under it, or, when it stands where the
    // map has no floor (a steep bank, a rock's side, after a slip), the nearest floor around, one at
    // or below its feet first: it can always step or drop down to that, not climb up to one above.
    int64_t StartNode(const NavPoint& from) const {
        int64_t n = NodeAt(from.x, from.y, from.up, 60);
        if (n >= 0) return n;
        int cx = (int)floorf((from.x - hd.x0) / hd.cell), cy = (int)floorf((from.y - hd.y0) / hd.cell);
        float bestD = 1e30f;
        int64_t best = -1;
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                int x2 = cx + dx, y2 = cy + dy;
                if (x2 < 0 || y2 < 0 || x2 >= (int)hd.w || y2 >= (int)hd.h) continue;
                size_t c = (size_t)y2 * hd.w + x2;
                for (uint32_t k = start[c]; k < start[c + 1]; ++k) {
                    float dz = Up(k) - from.up;  // + above the feet
                    if (dz > 200.0f || dz < -400.0f) continue;
                    float d = sqrtf((float)(dx * dx + dy * dy)) * hd.cell + (dz > 12.0f ? dz * 4.0f : fabsf(dz) * 0.5f);
                    if (d < bestD) { bestD = d; best = k; }
                }
            }
        return best >= 0 ? best : NearestNode(from.x, from.y, from.up, 4);
    }

    float Up(uint32_t node) const { return nodes[node].h * kHeightUnit; }
    int Col(float x, float y) const {
        int cx = (int)floorf((x - hd.x0) / hd.cell), cy = (int)floorf((y - hd.y0) / hd.cell);
        if (cx < 0 || cy < 0 || cx >= (int)hd.w || cy >= (int)hd.h) return -1;
        return cy * (int)hd.w + cx;
    }
    // the node a character at (x, y, up) stands on: in its column, the floor nearest under its
    // feet (or a little above), within tol inches
    int64_t NodeAt(float x, float y, float up, float tol = 60) const {
        int c = Col(x, y);
        if (c < 0) return -1;
        int64_t bestN = -1;
        float bestD = tol;
        for (uint32_t k = start[c]; k < start[c + 1]; ++k) {
            float d = fabsf(Up(k) - up);
            if (Up(k) > up) d *= 1.5f;  // a floor above the feet is less likely
            if (d <= bestD) { bestD = d; bestN = k; }
        }
        return bestN;
    }
    // the same, searching outward up to radius cells when the column itself has nothing
    int64_t NearestNode(float x, float y, float up, int radius, float tol = 160) const {
        int64_t n = NodeAt(x, y, up, tol);
        if (n >= 0) return n;
        int cx = (int)floorf((x - hd.x0) / hd.cell), cy = (int)floorf((y - hd.y0) / hd.cell);
        float bestD = 1e30f;
        int64_t best = -1;
        for (int r = 1; r <= radius && best < 0; ++r)
            for (int dy = -r; dy <= r; ++dy)
                for (int dx = -r; dx <= r; ++dx) {
                    if (abs(dx) != r && abs(dy) != r) continue;
                    int x2 = cx + dx, y2 = cy + dy;
                    if (x2 < 0 || y2 < 0 || x2 >= (int)hd.w || y2 >= (int)hd.h) continue;
                    size_t c = (size_t)y2 * hd.w + x2;
                    for (uint32_t k = start[c]; k < start[c + 1]; ++k) {
                        float dz = fabsf(Up(k) - up);
                        if (dz > tol) continue;
                        float d = sqrtf((float)(dx * dx + dy * dy)) * hd.cell + dz;
                        if (d < bestD) { bestD = d; best = k; }
                    }
                }
        return best;
    }
    int64_t Link(uint32_t node, int d) const {
        uint32_t k = (nodes[node].links >> (d * 4)) & 15;
        if (!k) return -1;
        uint32_t c = colOf[node];
        int x = (int)(c % hd.w) + kNavDX[d], y = (int)(c / hd.w) + kNavDY[d];
        return start[(size_t)y * hd.w + x] + k - 1;
    }
    void Center(uint32_t node, NavPoint& p) const {
        uint32_t c = colOf[node];
        p.x = hd.x0 + ((c % hd.w) + 0.5f) * hd.cell;
        p.y = hd.y0 + ((c / hd.w) + 0.5f) * hd.cell;
        p.up = Up(node);
        p.flags = nodes[node].flags;
    }

    // What one step costs, in cells: plain ground 1 (1.41 across); swimming, wading, walls, the
    // edge of a cliff and every drop cost more, so the route keeps to safe open ground and takes
    // a bridge or a ramp over swimming, a drop or a cliff path when one is near. Going into the
    // water costs as much as 150 m of walking and every meter swum 5, so a bridge up to a few
    // hundred meters off wins over swimming a river. Ground right against a wall or fence costs
    // twice as much, one step off it 1.4 times, two 1.15: the route keeps a body's width or two
    // off buildings and fences where there is room. extra(node, dir) can scale it (the mod's own
    // memory of where walks were blocked); <0 shuts the way.
    static constexpr float kSwimMul = 5.0f, kSwimEntry = 150.0f;
    bool oldRules = false;  // navbuild's comparisons: the costs before walls and swimming were weighed
    float StepCost(uint32_t a, uint32_t b, int d, const std::function<float(uint32_t, int)>* extra) const {
        float c = (d & 1) ? 1.4142f : 1.0f;
        uint8_t fb = nodes[b].flags;
        if (fb & NF_SWIM) c *= oldRules ? 3.0f : kSwimMul;
        else if (fb & NF_SHALLOW) c *= 1.4f;
        uint8_t cl = oldRules ? 3 : Clear(b);
        float wall = cl == 0 ? 2.0f : cl == 1 ? 1.4f : cl == 2 ? 1.15f : 1.0f;
        if ((fb & NF_EDGE) && wall < 1.5f) wall = 1.5f;
        if (!cliffNear.empty() && !oldRules) {  // a step or two back from a drop's edge
            float cliff = cliffNear[b] == 1 ? 2.0f : cliffNear[b] == 2 ? 1.4f : 1.0f;
            if (cliff > wall) wall = cliff;
        }
        if (fb & NF_CLIFF) c *= 6.0f;
        else c *= wall;
        if ((fb & NF_SWIM) && !(nodes[a].flags & NF_SWIM) && !oldRules) c += kSwimEntry;
        if (!jumps.empty() && IsJump(a, d)) c += 25.0f;  // a jump: only when there is no walk round worth 25 m
        float dh = Up(b) - Up(a);
        if (!(fb & NF_SWIM) && !(nodes[a].flags & NF_SWIM) && dh < -36) c += 12.0f + (-dh - 36) / 10.0f;  // a drop: avoided when there is another way
        if (dh > 12) c += dh / 40.0f;  // climbing is a little slower
        if (extra && *extra) {
            float k = (*extra)(a, d);
            if (k < 0) return -1;
            c *= k;
        }
        return c;
    }

    // The best route from one point to another. Returns the corners to head for (the last the
    // goal's spot); partial: the goal could not be reached, the route goes as near as it can.
    bool Route(const NavPoint& from, const NavPoint& to, std::vector<NavPoint>& out, bool& partial, std::string& why,
               const std::function<float(uint32_t, int)>* extra = nullptr, size_t maxExpand = 2500000) {
        out.clear();
        partial = false;
        int64_t s = StartNode(from);
        int64_t t = NearestNode(to.x, to.y, to.up, 8, 240);
        if (s < 0) { why = "not on the walking map here"; return false; }
        if (t < 0) { why = "the place is not on the walking map"; return false; }
        size_t n = nodes.size();
        if (g.size() != n) { g.assign(n, 0); parent.assign(n, -1); stamp.assign(n, 0); search = 0; }
        if (++search == 0) { std::fill(stamp.begin(), stamp.end(), 0); search = 1; }
        uint32_t closedMark = 0x80000000u;
        (void)closedMark;
        NavPoint tp;
        Center((uint32_t)t, tp);
        auto hfun = [&](uint32_t k) {
            uint32_t c = colOf[k];
            float dx = (float)((int)(c % hd.w) - (int)(colOf[t] % hd.w)), dy = (float)((int)(c / hd.w) - (int)(colOf[t] / hd.w));
            return sqrtf(dx * dx + dy * dy);
        };
        typedef std::pair<float, uint32_t> QE;
        std::priority_queue<QE, std::vector<QE>, std::greater<QE>> open;
        std::vector<uint8_t>& closed = closedScratch;
        if (closed.size() != n) closed.assign(n, 0);
        std::vector<uint32_t> touched;
        auto visit = [&](uint32_t k, float gv, int32_t par) {
            if (stamp[k] != search) { stamp[k] = search; g[k] = 1e30f; closed[k] = 0; }
            if (gv < g[k]) { g[k] = gv; parent[k] = par; return true; }
            return false;
        };
        visit((uint32_t)s, 0, -1);
        open.push({hfun((uint32_t)s), (uint32_t)s});
        size_t expanded = 0;
        uint32_t bestNode = (uint32_t)s;
        float bestH = hfun((uint32_t)s);
        bool found = false;
        while (!open.empty() && expanded < maxExpand) {
            uint32_t cur = open.top().second;
            open.pop();
            if (closed[cur]) continue;
            closed[cur] = 1;
            ++expanded;
            if (cur == (uint32_t)t) { found = true; break; }
            float hc = hfun(cur);
            if (hc < bestH) { bestH = hc; bestNode = cur; }
            for (int d = 0; d < 8; ++d) {
                int64_t nb = Link(cur, d);
                if (nb < 0) continue;
                if (stamp[nb] == search && closed[nb]) continue;
                float c = StepCost(cur, (uint32_t)nb, d, extra);
                if (c < 0) continue;
                if (visit((uint32_t)nb, g[cur] + c, (int32_t)cur)) open.push({g[nb] + hfun((uint32_t)nb), (uint32_t)nb});
            }
        }
        uint32_t end = found ? (uint32_t)t : bestNode;
        partial = !found;
        if (!found) why = expanded >= maxExpand ? "the search ran too long" : "no way there on the walking map";
        std::vector<uint32_t> path;
        for (int64_t k = end; k >= 0; k = parent[k]) path.push_back((uint32_t)k);
        std::reverse(path.begin(), path.end());
        lastExpanded = expanded;
        lastCost = g[end];
        // every node of it, with its floor's height: the walk checks the player's height against it
        lastPath.clear();
        for (uint32_t k : path) {
            NavPoint q;
            Center(k, q);
            lastPath.push_back(q);
        }
        lastSwim = lastDrops = lastCliff = 0;
        lastLength = 0;
        for (size_t i = 0; i < path.size(); ++i) {
            uint8_t fl = nodes[path[i]].flags;
            lastSwim += (fl & NF_SWIM) != 0;
            lastCliff += (fl & NF_CLIFF) != 0;
            if (i) {
                lastDrops += Up(path[i]) < Up(path[i - 1]) - 36 && !(fl & NF_SWIM);
                NavPoint p0, p1;
                Center(path[i - 1], p0);
                Center(path[i], p1);
                lastLength += sqrtf((p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y));
            }
        }
        // straightened: from each corner, the farthest later node reachable in a straight line over
        // linked nodes with nothing worse on the way (no swimming, cliff edge or drop it did not
        // have, no more swimming and no nearer to walls than the route it replaces)
        size_t at = 0;
        while (at + 1 < path.size()) {
            size_t bestJ = at + 1;
            uint8_t worst = 0;
            bool drops = false, touch = false, marked = false;
            int low = 0, swum = 0;
            for (size_t j = at + 1; j < path.size() && j <= at + 120; ++j) {
                worst |= nodes[path[j]].flags & (NF_SWIM | NF_CLIFF);
                drops |= Up(path[j]) < Up(path[j - 1]) - 36;
                // a step the walk was stopped on (extra > 1) that the route itself takes
                if (extra && *extra)
                    for (int d = 0; d < 8 && !marked; ++d)
                        if (Link(path[j - 1], d) == (int64_t)path[j] && (*extra)(path[j - 1], d) > 1.0f) marked = true;
                if (j - 1 > at) {
                    uint8_t cl = Clear(path[j - 1]);
                    low += 2 - std::min<int>(cl, 2);
                    touch |= cl == 0;
                    swum += (nodes[path[j - 1]].flags & NF_SWIM) != 0;
                }
                if (j == at + 1) continue;
                if (oldRules ? !Straight(path[at], path[j], worst, drops)
                             : !Straight(path[at], path[j], worst, drops, low, touch, swum, marked ? nullptr : extra))
                    break;
                bestJ = j;
            }
            at = bestJ;
            NavPoint p;
            Center(path[at], p);
            for (int d = 0; d < 8 && at > 0; ++d)  // landing after a jump: the walk jumps there
                if (Link(path[at - 1], d) == (int64_t)path[at] && IsJump(path[at - 1], d)) p.flags |= NF_JUMP;
            out.push_back(p);
        }
        if (out.empty()) { NavPoint p; Center(path.back(), p); out.push_back(p); }
        if (found) { out.back().x = to.x; out.back().y = to.y; }
        return true;
    }

    // Whether a straight line from node a reaches node b over linked nodes, none with flags
    // outside allowed, no drop unless allowed; on the way no node against a wall unless touchOk,
    // nearness to walls (2 - clearance, summed) at most lowMax, at most swimMax nodes swum.
    // With extra, no step the walk was stopped on (the route went round those; so does the line).
    bool Straight(uint32_t a, uint32_t b, uint8_t allowed, bool dropsOk, int lowMax = 1 << 30, bool touchOk = true,
                  int swimMax = 1 << 30, const std::function<float(uint32_t, int)>* extra = nullptr) const {
        int low = 0, swum = 0;
        uint32_t ca = colOf[a], cb = colOf[b];
        float ax = (float)(ca % hd.w) + 0.5f, ay = (float)(ca / hd.w) + 0.5f, bx = (float)(cb % hd.w) + 0.5f, by = (float)(cb / hd.w) + 0.5f;
        float len = sqrtf((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
        int steps = (int)(len * 3) + 1;
        uint32_t cur = a;
        int px = (int)ax, py = (int)ay;
        for (int i = 1; i <= steps; ++i) {
            float t = (float)i / steps;
            int qx = (int)floorf(ax + (bx - ax) * t), qy = (int)floorf(ay + (by - ay) * t);
            if (qx == px && qy == py) continue;
            int dx = qx - px, dy = qy - py, d = -1;
            for (int k = 0; k < 8; ++k)
                if (kNavDX[k] == dx && kNavDY[k] == dy) d = k;
            if (d < 0) return false;
            int64_t nb = Link(cur, d);
            if (nb < 0) return false;
            if ((nodes[nb].flags & (NF_SWIM | NF_CLIFF)) & ~allowed) return false;
            if (!dropsOk && Up((uint32_t)nb) < Up(cur) - 36) return false;
            if (extra && *extra && (*extra)(cur, d) > 1.0f) return false;
            if (!jumps.empty() && IsJump(cur, d)) return false;  // a jump's take-off and landing stay corners
            if ((uint32_t)nb != b) {
                uint8_t cl = Clear((uint32_t)nb);
                if (cl == 0 && !touchOk) return false;
                low += 2 - std::min<int>(cl, 2);
                swum += (nodes[nb].flags & NF_SWIM) != 0;
                if (low > lowMax || swum > swimMax) return false;
            }
            cur = (uint32_t)nb;
            px = qx;
            py = qy;
        }
        return cur == b;
    }

    // Out of the water: the nearest dry floor reachable from here over links (breadth first),
    // open ground a step or more back from the bank's lip if there is some nearly as near.
    bool NearestLand(const NavPoint& from, NavPoint& out, int maxNodes = 400000) {
        int64_t s = NearestNode(from.x, from.y, from.up, 4, 200);
        if (s < 0) return false;
        size_t n = nodes.size();
        if (g.size() != n) { g.assign(n, 0); parent.assign(n, -1); stamp.assign(n, 0); search = 0; }
        if (++search == 0) { std::fill(stamp.begin(), stamp.end(), 0); search = 1; }
        std::vector<uint32_t> q{(uint32_t)s};
        stamp[s] = search;
        int64_t first = -1;
        size_t firstAt = 0;
        for (size_t i = 0; i < q.size() && (int)i < maxNodes; ++i) {
            uint32_t cur = q[i];
            if (!(nodes[cur].flags & (NF_SWIM | NF_SHALLOW))) {
                if (Clear(cur) >= 1) { Center(cur, out); return true; }
                if (first < 0) { first = cur; firstAt = i; }
            }
            if (first >= 0 && i > firstAt + 600) break;
            for (int d = 0; d < 8; ++d) {
                int64_t nb = Link(cur, d);
                if (nb < 0 || stamp[nb] == search) continue;
                stamp[nb] = search;
                q.push_back((uint32_t)nb);
            }
        }
        if (first >= 0) { Center((uint32_t)first, out); return true; }
        return false;
    }

    std::vector<uint8_t> closedScratch;
    std::vector<NavPoint> lastPath;  // the last route's every node (about a meter apart), with heights
    size_t lastExpanded = 0;
    float lastCost = 0, lastLength = 0;
    int lastSwim = 0, lastDrops = 0, lastCliff = 0;
};
