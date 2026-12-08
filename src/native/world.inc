// Included by gw2access.cpp: the world around the player (characters, markers, places) and the
// player's own position and facing.

// ---------------------------------------------------------------- MumbleLink
// The game writes the player's position, facing and camera into the "MumbleLink" shared memory
// every frame (for Mumble's positional audio). Positions are in meters: x east, y up, z north.

#pragma pack(push, 1)
struct MumbleContext {
    uint8_t serverAddress[28];
    uint32_t mapId, mapType, shardId, instance, buildId;
    uint32_t uiState;  // 1 map open, 2 compass top right, 4 compass rotates, 8 game focused, 16 competitive, 32 typing, 64 in combat
    uint16_t compassWidth, compassHeight;
    float compassRotation;
    float playerX, playerY;  // continent coordinates
    float mapCenterX, mapCenterY, mapScale;
    uint32_t processId;
    uint8_t mountIndex;
};
struct MumbleLinkedMem {
    uint32_t uiVersion, uiTick;
    float avatarPosition[3], avatarFront[3], avatarTop[3];
    wchar_t name[256];
    float cameraPosition[3], cameraFront[3], cameraTop[3];
    wchar_t identity[256];
    uint32_t contextLen;
    uint8_t context[256];
    wchar_t description[2048];
};
#pragma pack(pop)

static MumbleLinkedMem* g_mumble;

static void InitMumble() {
    // Made here, before the game starts writing, so it is always there for the game to fill.
    HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(MumbleLinkedMem), L"MumbleLink");
    if (h) g_mumble = (MumbleLinkedMem*)MapViewOfFile(h, FILE_MAP_READ, 0, 0, sizeof(MumbleLinkedMem));
    Log("MumbleLink %s", g_mumble ? "mapped" : "not available");
}

static const MumbleContext* MumbleCtx() { return g_mumble ? (const MumbleContext*)g_mumble->context : nullptr; }

// ---------------------------------------------------------------- game contexts
// The context collection is per thread (thread-local storage, slot index at rva 0x281e600, +0x10):
// read it on the game's main thread only (the window thread, where Tick and commands run).

namespace ctxoff {
const uintptr_t tlsIndex = 0x281e600;  // dword: the game's TLS slot
const uintptr_t charClient = 0x98;     // CharClient::CContext in the collection
const uintptr_t charArray = 0x60;      // CharClient: m_characterArray (ICharacter*[agentId]), count at +0x6c
const uintptr_t charCount = 0x6c;
const uintptr_t controlled = 0x98;     // CharClient: m_controlledCharacter
const uintptr_t controlledPlayer = 0xa0;
const uintptr_t charAgent = 0x98;      // character: its agent
const uintptr_t playerArray = 0x80;    // CharClient: m_playerArray (players, other people), count at +0x8c
const uintptr_t playerCount = 0x8c;
const uintptr_t playerChar = 0x20;     // player: its character
const uintptr_t vtAttitude = 0x58;     // CharClient vtable: GetAttitudeToward(agent) 0..3
}  // namespace ctxoff

static uintptr_t ContextCollection() {
    uint32_t idx = 0;
    if (!Read(g_base + ctxoff::tlsIndex, idx)) return 0;
    uintptr_t tls = __readgsqword(0x58), slot = 0, coll = 0;
    if (!Read(tls + idx * 8, slot) || !Read(slot + 0x10, coll)) return 0;
    return coll;
}

static uintptr_t CharClient() {
    uintptr_t c = ContextCollection(), cc = 0;
    return (c && Read(c + ctxoff::charClient, cc)) ? cc : 0;
}

typedef uint32_t(__fastcall* Attitude_t)(uintptr_t self, uintptr_t agent);
static int AttitudeToward(uintptr_t agent) {
    uintptr_t cc = CharClient(), vt = 0, fn = 0;
    if (!cc || !agent || !Read(cc, vt) || !Read(vt + ctxoff::vtAttitude, fn)) return -1;
    __try { return (int)((Attitude_t)fn)(cc, agent); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

// ---------------------------------------------------------------- characters around the player

struct Vec3 { float x, y, z; };  // inches: x east, y north, z down

static const uintptr_t kAgentPos = 0x120;  // agent: position (Vec3)

// Characters (agent type 0) keep their position at +0x120; gadgets (10) and attack targets (11)
// in their transform (+0xb0) at +0x70.
static bool AgentPos(uintptr_t agent, Vec3& p) {
    uint32_t type = 0;
    if (!agent || !Read(agent + 8, type)) return false;
    if (type == 0) return Read(agent + kAgentPos, p) && std::isfinite(p.x);
    uintptr_t tr = 0;
    return Read(agent + 0xb0, tr) && tr && Read(tr + 0x70, p) && std::isfinite(p.x) && fabsf(p.x) < 1e7f && fabsf(p.y) < 1e7f;
}

static uintptr_t MyAgent() {
    uintptr_t cc = CharClient(), me = 0, agent = 0;
    if (!cc || !Read(cc + ctxoff::controlled, me) || !me || !Read(me + ctxoff::charAgent, agent)) return 0;
    return agent;
}

static bool MyPos(Vec3& p) { return AgentPos(MyAgent(), p); }

// Whether a character is in water (swimming at the surface or under it): its vtable +0x3f8,
// IsInWater (MvCliContext calls it next to IsDowned, +0x370). -1 when unknown.
typedef int(__fastcall* CharBool_t)(uintptr_t ch);
static int CharInWater(uintptr_t ch) {
    if (!ch) return -1;
    __try {
        uintptr_t vt = *(uintptr_t*)ch, fn = *(uintptr_t*)(vt + 0x3f8);
        if (fn < g_base || fn > g_base + 0x4000000) return -1;  // not the game's code: not a character
        return ((CharBool_t)fn)(ch) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static uintptr_t MyCharacter() {
    uintptr_t cc = CharClient(), me = 0;
    return (cc && Read(cc + ctxoff::controlled, me)) ? me : 0;
}

// ---------------------------------------------------------------- every agent
// AgentView (checked by signature) starts `push rbx; sub rsp,20; mov rbx,rcx; call AvTable`, and
// AvTable is `lea rax,[table]; ret`: the table of agent views (AvBase), +8 array indexed by agent id,
// +0x14 count. Characters, usable objects, gadgets and items lying on the ground all have one.
static uintptr_t AgentViewTable() {
    static uintptr_t table;
    if (table || !g_addrOk) return table;
    uintptr_t call = g_base + rva::AgentView + 9;
    int32_t rel = 0, lea = 0;
    uint8_t op = 0, l0 = 0, l1 = 0, l2 = 0;
    if (!Read(call, op) || op != 0xE8 || !Read(call + 1, rel)) return 0;
    uintptr_t fn = call + 5 + rel;
    if (!Read(fn, l0) || !Read(fn + 1, l1) || !Read(fn + 2, l2) || l0 != 0x48 || l1 != 0x8D || l2 != 0x05 || !Read(fn + 3, lea)) return 0;
    table = fn + 7 + lea;
    return table;
}

// A view's agent: the view's id getter (vtable +0x88) is
//   sub rsp,28; mov rax,[rcx+8]; add rcx,8; call [rax+N]; mov eax,[rax+0xc]
// so its interface at +8 answers GetAgent through vtable +N (0x140 for characters, 0x148 for
// gadgets). N is read from that code for each kind of view.
typedef uintptr_t(__fastcall* ViewAgent_t)(uintptr_t iface);
static uint32_t ViewAgentSlot(uintptr_t vt) {
    static std::unordered_map<uintptr_t, uint32_t> slots;
    auto it = slots.find(vt);
    if (it != slots.end()) return it->second;
    static const uint8_t pre[] = {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x41, 0x08, 0x48, 0x83, 0xC1, 0x08, 0xFF, 0x90};
    uintptr_t fn = 0;
    uint32_t slot = 0;
    struct { uint8_t b[sizeof pre]; } code{};
    if (Read(vt + 0x88, fn) && Read(fn, code) && memcmp(code.b, pre, sizeof pre) == 0) Read(fn + sizeof pre, slot);
    if (slot > 0x1000) slot = 0;
    slots[vt] = slot;
    return slot;
}

static uintptr_t CallViewAgent(uintptr_t iface, uint32_t slot) {
    __try {
        uintptr_t vt = *(uintptr_t*)iface;
        return ((ViewAgent_t)(*(uintptr_t*)(vt + slot)))(iface);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static uintptr_t ViewAgent(uintptr_t view) {
    uintptr_t vt = 0;
    if (!Read(view, vt)) return 0;
    uint32_t slot = ViewAgentSlot(vt);
    return slot ? CallViewAgent(view + 8, slot) : 0;
}

struct AnyAgent { uint32_t id; uintptr_t agent; uint32_t type; };
static std::vector<AnyAgent> AllAgents() {
    std::vector<AnyAgent> out;
    uintptr_t t = AgentViewTable(), arr = 0;
    uint32_t n = 0;
    if (!t || !Read(t + 8, arr) || !Read(t + 0x14, n) || n > 200000) return out;
    for (uint32_t i = 0; i < n; ++i) {
        uintptr_t view = 0, agent = 0;
        uint32_t id = 0, type = 0;
        if (!Read(arr + i * 8ull, view) || !view || !(agent = ViewAgent(view))) continue;
        if (!Read(agent + 0xc, id) || id != i || !Read(agent + 8, type)) continue;
        out.push_back({i, agent, type});
    }
    return out;
}

// Names and quest markers come from the nameplates (the game keeps one for each character near the
// player, drawn or not): floater (0x3ad480) > name widget (0x398fd0), whose object (+0x228) holds
// its agent at +0xa8 (CAsName::m_agent), with the name label (0x2908b0) inside it (another widget
// may hold only the level); an overhead quest marker (0x3bce90) shown in the floater marks someone
// with something for the player.
namespace plate {
const uintptr_t floater = 0x3ad480;
const uintptr_t nameWidget = 0x398fd0;
const uintptr_t questMarker = 0x3bce90;
}  // namespace plate

struct PlateInfo { std::wstring name; bool quest; uint32_t label; };

static uintptr_t NameWidgetAgent(uint32_t widget) {
    uintptr_t f = FramePtr(widget), obj = 0, agent = 0;
    if (!f || !Read(f + 0x228, obj) || !obj || !Read(obj + 0xa8, agent)) return 0;
    return agent;
}

static bool AllDigits(const std::wstring& s) {
    for (wchar_t c : s) if (!iswdigit(c)) return false;
    return !s.empty();
}

static std::unordered_map<uintptr_t, PlateInfo> ReadNameplates(Snapshot& s) {
    std::unordered_map<uintptr_t, PlateInfo> out;
    for (auto& kv : s.kids) {
        uint32_t floater = kv.first;
        if (FrameProc(floater) != plate::floater) continue;
        uintptr_t agent = 0;
        std::wstring name;
        uint32_t label = 0;
        bool quest = false;
        for (uint32_t c : kv.second) {
            uintptr_t p = FrameProc(c);
            if (p == plate::questMarker && !(FrameState(c) & frame::STATE_HIDDEN)) quest = true;
            if (p != plate::nameWidget) continue;
            for (uint32_t l : s.Kids(c)) {
                std::wstring t = TextOf(l);
                if (!t.empty() && !AllDigits(t) && name.empty()) { name = t; label = l; agent = NameWidgetAgent(c); }
            }
            if (!agent) agent = NameWidgetAgent(c);
        }
        if (agent) {
            auto& e = out[agent];
            if (!name.empty()) { e.name = name; e.label = label; }
            e.quest = e.quest || quest;
        }
    }
    return out;
}

// ---------------------------------------------------------------- markers on characters
// The marker context (collection +0x1b8) keeps the markers attached to agents (the story star over
// an NPC, a heart NPC's icon) in a sorted array at +0xd8 (pointer +0xe0, count +0xec) of 0x28-byte
// entries: +0 agent id, +0x10 its markers ({marker*, type} 16 bytes each), +0x1c their count.
// The number next to each marker is a running id. What a marker is comes from the marker itself:
// its category at +0x64 (29 a service icon: merchant, scout, trainer; 10 the scout's overhead mark;
// 27 a point of interest; 28 decoration; others quest marks) and its definition (+0x30) id at +0x14
// (3530 scout, 1151 / 1394 / 2306 merchants).

namespace mkoff {
const uintptr_t context = 0x1b8;
const uintptr_t entries = 0xe0, count = 0xec, entrySize = 0x28;
const uintptr_t eAgent = 0x0, eMarkers = 0x10, eMarkerCount = 0x1c;
const uintptr_t markerCat = 0x64, markerDef = 0x30, defId = 0x14;
const uint32_t catService = 29, catScoutMark = 10, catPoi = 27, catDecoration = 28;
const uint32_t defScout = 3530;
// Place markers of category 10 are renown hearts still to do: 385 one not started (revealed by a
// scout), 2831 one you have worked on.
const uint32_t defHeart = 2831, defHeartNew = 385;
// Markers at places (a story step's "Head to the bridge"): a sorted array at +0xf8 (pointer +0x100,
// count +0x10c) of 16-byte entries {id, marker*}; the marker's world position is at +0x6c.
const uintptr_t placeEntries = 0x100, placeCount = 0x10c, placeEntrySize = 0x10, placeMarker = 0x8;
const uintptr_t markerPos = 0x6c;
}  // namespace mkoff

struct MarkerInfo { uint32_t cat, def; };

static bool ReadMarker(uintptr_t m, MarkerInfo& mi) {
    uintptr_t d = 0;
    mi = {0, 0};
    if (!m || !Read(m + mkoff::markerCat, mi.cat)) return false;
    if (Read(m + mkoff::markerDef, d) && d) Read(d + mkoff::defId, mi.def);
    return true;
}

static std::unordered_map<uint32_t, std::vector<MarkerInfo>> AgentMarkers() {
    std::unordered_map<uint32_t, std::vector<MarkerInfo>> out;
    uintptr_t coll = ContextCollection(), mk = 0, arr = 0;
    uint32_t n = 0;
    if (!coll || !Read(coll + mkoff::context, mk) || !mk || !Read(mk + mkoff::entries, arr) || !Read(mk + mkoff::count, n) || n > 10000) return out;
    for (uint32_t i = 0; i < n; ++i) {
        uintptr_t e = arr + i * mkoff::entrySize, list = 0;
        uint32_t agent = 0, mc = 0;
        if (!Read(e + mkoff::eAgent, agent) || !Read(e + mkoff::eMarkers, list) || !Read(e + mkoff::eMarkerCount, mc) || mc > 64) continue;
        for (uint32_t k = 0; k < mc; ++k) {
            uintptr_t m = 0;
            MarkerInfo mi;
            if (Read(list + k * 16, m) && ReadMarker(m, mi)) out[agent].push_back(mi);
        }
    }
    return out;
}

// What a service icon says the character is (definitions seen in the game; others are "service").
static const wchar_t* MarkerRole(uint32_t def) {
    switch (def) {
    case mkoff::defScout: return L"scout";
    case 1151: case 1394: case 2306: return L"merchant";
    default: return nullptr;
    }
}

// ---------------------------------------------------------------- places
// The point-of-interest context (collection +0x1e8) lists waypoints (type 2) and landmarks (type 0)
// at +0x60 (pointer) / +0x6c (count); each has its position in continent (map) coordinates at +0x18.
// Continent units are 24 inches, y growing south; MumbleLink gives the player's continent position,
// which ties the two together.

namespace poioff {
const uintptr_t context = 0x1e8;
const uintptr_t array = 0x60, count = 0x6c;
const uintptr_t pos = 0x18, type = 0x38;
}  // namespace poioff

static bool ContinentToWorld(float cx, float cy, Vec3& out) {
    auto* c = MumbleCtx();
    Vec3 me;
    if (!c || !MyPos(me) || (c->playerX == 0 && c->playerY == 0)) return false;
    out.x = me.x + (cx - c->playerX) * 24.0f;
    out.y = me.y - (cy - c->playerY) * 24.0f;
    out.z = me.z;
    return true;
}

static std::wstring PlaceName(uint32_t type) {
    switch (type) {
    case 0: return L"Point of interest";
    case 2: return L"Waypoint";
    default: return L"Place";
    }
}

// ---------------------------------------------------------------- scanner

enum ScanCategory { CAT_QUEST_GIVERS, CAT_OBJECTIVES, CAT_FRIENDLY, CAT_ENEMIES, CAT_SERVICES, CAT_PLAYERS, CAT_OBJECTS,
                    CAT_LOCATIONS, CAT_COUNT };
static const wchar_t* kCategoryNames[CAT_COUNT] = {L"Quest givers", L"Quest objectives", L"Friendly", L"Enemies",
                                                   L"Merchants and services", L"Players", L"Objects and items", L"Locations"};

struct ScanResult {
    uint64_t key;  // agent id (characters) or a place's id, to keep the place in the list
    std::wstring name;
    Vec3 pos;      // inches
    uintptr_t agent;  // 0 for places
    std::wstring detail;  // the quest it belongs to or offers, said after the direction
};

static int g_scanCat = CAT_ENEMIES;
static uint64_t g_scanKey;
static bool g_scanHasPick;

static bool MyPos(Vec3& p);

static float DistMeters(const Vec3& a, const Vec3& b) {
    float dx = b.x - a.x, dy = b.y - a.y;
    return sqrtf(dx * dx + dy * dy) * 0.0254f;
}

// The camera's heading in degrees (0 north, 90 east), from MumbleLink's camera direction.
static bool CameraHeading(float& deg) {
    if (!g_mumble) return false;
    float fx = g_mumble->cameraFront[0], fz = g_mumble->cameraFront[2];
    if (fabsf(fx) + fabsf(fz) < 0.01f) return false;
    deg = atan2f(fx, fz) * 57.29578f;
    return true;
}

static float HeadingTo(const Vec3& from, const Vec3& to) { return atan2f(to.x - from.x, to.y - from.y) * 57.29578f; }

static float AngleDiff(float a, float b) {  // b - a in (-180, 180]
    float d = fmodf(b - a + 540.0f, 360.0f) - 180.0f;
    return d;
}

static std::wstring Where(const Vec3& me, const Vec3& p) {
    float m = DistMeters(me, p);
    std::wstring s = std::to_wstring((int)(m + 0.5f)) + (((int)(m + 0.5f)) == 1 ? L" meter" : L" meters");
    float cam;
    if (CameraHeading(cam)) {
        int clock = (int)floorf(AngleDiff(cam, HeadingTo(me, p)) / 30.0f + 0.5f);
        clock = ((clock % 12) + 12) % 12;
        s += L", " + std::to_wstring(clock == 0 ? 12 : clock) + L" o'clock";
    }
    float up = (me.z - p.z) * 0.0254f;  // z is down
    if (up > 4) s += L", " + std::to_wstring((int)up) + L" meters up";
    else if (up < -4) s += L", " + std::to_wstring((int)-up) + L" meters down";
    return s;
}

// Characters that are other players (they can carry markers too: party, squad).
static std::unordered_map<uintptr_t, bool> PlayerCharacters() {
    std::unordered_map<uintptr_t, bool> out;
    uintptr_t cc = CharClient(), arr = 0;
    uint32_t n = 0;
    if (!cc || !Read(cc + ctxoff::playerArray, arr) || !Read(cc + ctxoff::playerCount, n) || n > 100000) return out;
    for (uint32_t i = 0; i < n; ++i) {
        uintptr_t p = 0, ch = 0;
        if (Read(arr + i * 8, p) && p && Read(p + ctxoff::playerChar, ch) && ch) out[ch] = true;
    }
    return out;
}

static std::wstring TrackerText();
static std::wstring AgentName(uintptr_t agent);

static std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = towlower(c);
    return s;
}

struct TrackerLine;
static std::vector<std::wstring> TrackerLines();
static std::vector<std::wstring> OpenTasks();

// The step's tasks still to do, lower case.
static std::vector<std::wstring> StepTasks() {
    std::vector<std::wstring> out;
    for (auto& t : OpenTasks()) out.push_back(Lower(t));
    return out;
}

static bool HasWord(const std::wstring& text, const std::wstring& word) {
    if (word.size() < 4) return false;
    for (size_t p = text.find(word); p != std::wstring::npos; p = text.find(word, p + 1)) {
        bool startOk = p == 0 || !iswalpha(text[p - 1]);
        size_t e = p + word.size();
        bool endOk = e >= text.size() || !iswalpha(text[e]) || text.compare(e, 1, L"s") == 0 || text.compare(e, 2, L"es") == 0;
        if (startOk && endOk) return true;
    }
    return false;
}

// Something that opens the way (a door, gate, portcullis, hatch, or the lever or switch that works
// one), by its name; kind gets the word ("gate"). Auto walk opens these; they are not objectives
// unless a task names them ("Open the gate").
static bool IsOpener(const std::wstring& name, std::wstring* kind = nullptr) {
    static const wchar_t* kinds[] = {L"door", L"gate", L"portcullis", L"hatch", L"lever", L"switch", nullptr};
    std::wstring l = Lower(name);
    if (l.find(L"asura gate") != std::wstring::npos || l.find(L"portal") != std::wstring::npos || l.find(L"waypoint") != std::wstring::npos)
        return false;  // places to travel
    for (const wchar_t* const* k = kinds; *k; ++k)
        if (HasWord(l, *k) || l.find(*k) == 0) {
            if (kind) *kind = *k;
            return true;
        }
    return false;
}

// Whether a task line is about this name: the whole name ("Speak with Caithe's spirit"), or its
// last word after one of the verbs ("Defeat the hounds" for "Nightmare Hound").
// With verbOnly, only a task that starts with one of the verbs counts ("Run past the nightmare
// hounds" does not make them something to kill).
// A word's stem, so plurals meet their singular: termites / termite, larvae / larva, berries /
// berry, boxes / box.
static std::wstring Stem(std::wstring w) {
    size_t n = w.size();
    if (n > 4 && w.compare(n - 3, 3, L"ies") == 0) return w.substr(0, n - 3) + L"y";
    if (n > 4 && w.compare(n - 2, 2, L"ae") == 0) return w.substr(0, n - 1);
    if (n > 4 && w.compare(n - 2, 2, L"es") == 0) {
        wchar_t c = w[n - 3];
        if (c == L's' || c == L'x' || c == L'z' || (n > 5 && (w.compare(n - 4, 2, L"ch") == 0 || w.compare(n - 4, 2, L"sh") == 0)))
            return w.substr(0, n - 2);
    }
    if (n > 3 && w[n - 1] == L's' && w[n - 2] != L's' && w[n - 2] != L'\'') return w.substr(0, n - 1);
    if (n > 3 && w.compare(n - 2, 2, L"'s") == 0) return w.substr(0, n - 2);
    return w;
}

// The words that say what something is: not filler ("the", "of"), not too short, and for objects
// not a bare kind ("tree", "door"), which alone says nothing about the task.
static std::vector<std::wstring> KeyWords(const std::wstring& text, bool object) {
    static const wchar_t* filler[] = {L"the", L"and", L"for", L"with", L"from", L"into", L"onto", L"your", L"their", L"them",
                                      L"this", L"that", L"these", L"those", L"some", L"any", L"all", L"his", L"her", L"its",
                                      L"near", L"around", L"out", L"off", L"over", L"under", L"back", L"help", L"keep", nullptr};
    static const wchar_t* kinds[] = {L"tree", L"door", L"rock", L"stone", L"pile", L"chest", L"crate", L"box", L"plant", L"bush",
                                     L"wall", L"gate", L"sign", L"board", L"table", L"barrel", L"bag", L"portal", L"waypoint", nullptr};
    std::vector<std::wstring> out;
    std::wstring w;
    auto flush = [&]() {
        if (w.size() >= 3) {
            bool skip = false;
            for (const wchar_t* const* f = filler; *f; ++f) skip = skip || w == *f;
            if (object)
                for (const wchar_t* const* k = kinds; *k; ++k) skip = skip || Stem(w) == *k;
            if (!skip) out.push_back(Stem(w));
        }
        w.clear();
    };
    for (wchar_t c : Lower(text)) {
        if (iswalpha(c) || c == L'\'') w += c;
        else flush();
    }
    flush();
    return out;
}

// Whether a task line and a name share a key word ("uproot termite larvae" and "Larva Tail").
static bool SharesKeyWord(const std::wstring& task, const std::wstring& name, bool object) {
    auto tw = KeyWords(task, false), nw = KeyWords(name, object);
    for (auto& a : nw)
        for (auto& b : tw)
            if (a == b) return true;
    return false;
}

// The index of the task that names it, or -1: the whole name in the task ("Speak with Caithe's
// spirit"), or, for a task that starts with one of the verbs, a key word of the name ("Kill
// termites" for "Termite Larva"). With verbOnly, only such tasks count ("Run past the nightmare
// hounds" does not make them something to kill).
static int TaskMatch(const std::vector<std::wstring>& tasks, const std::wstring& name, const wchar_t* const* verbs, bool verbOnly = false) {
    if (name.empty()) return -1;
    std::wstring n = Lower(name);
    for (size_t i = 0; i < tasks.size(); ++i) {
        const std::wstring& t = tasks[i];
        bool verb = false;
        for (const wchar_t* const* v = verbs; *v; ++v)
            if (t.rfind(*v, 0) == 0) verb = true;
        if (verbOnly && !verb) continue;
        if (t.find(n) != std::wstring::npos) return (int)i;
        if (verb && SharesKeyWord(t, name, false)) return (int)i;
    }
    return -1;
}


static bool TaskNames(const std::vector<std::wstring>& tasks, const std::wstring& name, const wchar_t* const* verbs, bool verbOnly = false) {
    return TaskMatch(tasks, name, verbs, verbOnly) >= 0;
}

// ---------------------------------------------------------------- the quest database
// data\questdb.txt (tools\questdb.ps1, from the official Guild Wars 2 API): every renown heart
// (title as the tracker shows it, level, middle, the outline of its ground) and every dynamic event
// (name, level, middle, size), in the game's own coordinates. It says which tracker titles are
// hearts and which events, and where each one's ground is, so objectives are only what is on it.
struct DbArea {
    uint32_t map;
    int level;
    Vec3 c;       // the middle (z down; 0 when not known)
    float r;      // inches round the middle (events)
    std::vector<std::pair<float, float>> poly;  // the outline (hearts, some events), inches
    std::wstring title, key;
    bool heart;
};
static std::vector<DbArea> g_db;
static std::unordered_map<uint32_t, bool> g_dbMaps;  // maps the database has hearts for
static bool g_dbLoaded;

// GW2 Access\<name> next to the mod in the game's folder if it is there, else in %LOCALAPPDATA%.
static std::wstring ModFile(const std::wstring& name) {
    wchar_t p[MAX_PATH] = {};
    GetModuleFileNameW(g_self, p, MAX_PATH);
    std::wstring d(p);
    size_t slash = d.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        std::wstring f = d.substr(0, slash) + L"\\GW2 Access\\" + name;
        if (GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES) return f;
    }
    return DataDir() + L"\\" + name;
}

// A title as a key: lower case, no "[Group Event]" in front, no full stop.
static std::wstring TitleKey(std::wstring t) {
    for (auto& ch : t) ch = towlower(ch);
    while (!t.empty() && t[0] == L'[') {
        size_t e = t.find(L']');
        if (e == std::wstring::npos) break;
        t.erase(0, e + 1);
    }
    while (!t.empty() && (t[0] == L' ')) t.erase(0, 1);
    while (!t.empty() && (t.back() == L'.' || t.back() == L' ' || t.back() == L'!')) t.pop_back();
    return t;
}

static void LoadDb() {
    if (g_dbLoaded) return;
    g_dbLoaded = true;
    std::wstring path = ModFile(L"questdb.txt");
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) { Log("questdb: none at %s", Narrow(path).c_str()); return; }
    std::string all;
    char buf[65536];
    size_t got;
    while ((got = fread(buf, 1, sizeof buf, f)) > 0) all.append(buf, got);
    fclose(f);
    size_t pos = 0;
    while (pos < all.size()) {
        size_t e = all.find('\n', pos);
        if (e == std::string::npos) e = all.size();
        std::string line = all.substr(pos, e - pos);
        pos = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> col;
        size_t s = 0;
        for (;;) {
            size_t t = line.find('\t', s);
            col.push_back(line.substr(s, t == std::string::npos ? std::string::npos : t - s));
            if (t == std::string::npos) break;
            s = t + 1;
        }
        DbArea a{};
        std::string poly;
        if (col.size() == 7 && col[0] == "H") {
            a.heart = true;
            a.map = (uint32_t)strtoul(col[1].c_str(), nullptr, 10);
            a.level = atoi(col[2].c_str());
            a.c = {(float)atof(col[3].c_str()), (float)atof(col[4].c_str()), 0};
            poly = col[5];
            a.title = Widen(col[6]);
        } else if (col.size() == 9 && col[0] == "E") {
            a.map = (uint32_t)strtoul(col[1].c_str(), nullptr, 10);
            a.level = atoi(col[2].c_str());
            a.c = {(float)atof(col[3].c_str()), (float)atof(col[4].c_str()), (float)atof(col[5].c_str())};
            a.r = (float)atof(col[6].c_str());
            poly = col[7];
            a.title = Widen(col[8]);
        } else {
            continue;
        }
        for (size_t p = 0; p < poly.size();) {
            size_t sp = poly.find(' ', p);
            std::string pt = poly.substr(p, sp == std::string::npos ? std::string::npos : sp - p);
            float x, y;
            if (sscanf(pt.c_str(), "%f,%f", &x, &y) == 2) a.poly.push_back({x, y});
            if (sp == std::string::npos) break;
            p = sp + 1;
        }
        a.key = TitleKey(a.title);
        if (a.heart) g_dbMaps[a.map] = true;
        g_db.push_back(std::move(a));
    }
    Log("questdb: %zu hearts and events from %s", g_db.size(), Narrow(path).c_str());
}

// The heart or event of this map with this tracker title (heart: 1 hearts only, 0 events only).
// Some events share one name in several places ("Defeat the holograms" 35 times on one map): the
// one whose ground you are on, else the nearest.
static bool InDbArea(const DbArea& a, const Vec3& p, float marginM);
static const DbArea* DbFind(const std::wstring& title, int heart = -1) {
    LoadDb();
    auto* mc = MumbleCtx();
    if (!mc || title.empty()) return nullptr;
    std::wstring k = TitleKey(title);
    Vec3 me{};
    bool havePos = MyPos(me);
    const DbArea* best = nullptr;
    float bestD = 1e30f;
    for (auto& a : g_db) {
        if (a.map != mc->mapId || a.key != k || (heart >= 0 && a.heart != (heart == 1))) continue;
        if (!havePos) return &a;
        if (InDbArea(a, me, 0)) return &a;
        float dx = a.c.x - me.x, dy = a.c.y - me.y, d = dx * dx + dy * dy;
        if (d < bestD) { bestD = d; best = &a; }
    }
    return best;
}

// Whether the database knows this map's hearts (then it, not what the mod learned, says what is one).
static bool DbHasMap() {
    LoadDb();
    auto* mc = MumbleCtx();
    return mc && g_dbMaps.count(mc->mapId);
}

// Whether p is on the area's ground, or within margin meters of it.
static bool InDbArea(const DbArea& a, const Vec3& p, float marginM) {
    float m = marginM / 0.0254f;
    if (a.poly.size() >= 3) {
        bool in = false;
        for (size_t i = 0, j = a.poly.size() - 1; i < a.poly.size(); j = i++) {
            float xi = a.poly[i].first, yi = a.poly[i].second, xj = a.poly[j].first, yj = a.poly[j].second;
            if ((yi > p.y) != (yj > p.y) && p.x < (xj - xi) * (p.y - yi) / (yj - yi) + xi) in = !in;
        }
        if (in) return true;
        for (size_t i = 0, j = a.poly.size() - 1; i < a.poly.size(); j = i++) {  // near an edge
            float ax = a.poly[j].first, ay = a.poly[j].second, bx = a.poly[i].first, by = a.poly[i].second;
            float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
            float t = l2 > 0 ? ((p.x - ax) * vx + (p.y - ay) * vy) / l2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            float dx = p.x - (ax + vx * t), dy = p.y - (ay + vy * t);
            if (dx * dx + dy * dy <= m * m) return true;
        }
        return false;
    }
    float dx = p.x - a.c.x, dy = p.y - a.c.y, r = a.r + m;
    return a.r > 0 && dx * dx + dy * dy <= r * r;
}

// ---------------------------------------------------------------- a task's parts
// A heart's or step's task often asks several things in one line: "Help Diah by tending corn,
// stomping wurm mounds, entertaining cattle, and defending the fields." Each part is said with the
// things that are for it ("Wurm Mound: stomping wurm mounds"). A part with no verb of its own takes
// the one before ("Squish spiders and spider egg sacs": squish spider egg sacs).
struct TaskPart { std::wstring text, lower; bool kill; };

static bool IsVerbWord(const std::wstring& w);
static bool IsKnownVerb(const std::wstring& w);
static bool IsKillWord(const std::wstring& w);

static std::vector<TaskPart> SplitParts(const std::wstring& line) {
    std::wstring t = line;
    while (!t.empty() && (t.back() == L'.' || t.back() == L' ' || t.back() == L'!')) t.pop_back();
    std::wstring low = t;
    for (auto& ch : low) ch = towlower(ch);
    // "Help Diah by tending ..." / "Help the Seraph: ..." : the asking part off the front
    size_t by = low.find(L" by ");
    bool asking = low.rfind(L"help ", 0) == 0 || low.rfind(L"assist ", 0) == 0 || low.rfind(L"aid ", 0) == 0 || low.rfind(L"support ", 0) == 0;
    if (asking && by != std::wstring::npos && by < 40) { t = t.substr(by + 4); low = low.substr(by + 4); }
    std::vector<std::wstring> raw;
    size_t s = 0;
    for (size_t i = 0; i <= low.size(); ++i) {
        bool cut = i == low.size() || low[i] == L',' || low[i] == L';' || (low.compare(i, 5, L" and ") == 0) || (low.compare(i, 4, L" or ") == 0);
        if (!cut) continue;
        std::wstring part = t.substr(s, i - s);
        while (!part.empty() && part[0] == L' ') part.erase(0, 1);
        if (part.rfind(L"and ", 0) == 0) part.erase(0, 4);
        if (part.rfind(L"or ", 0) == 0) part.erase(0, 3);
        while (!part.empty() && part.back() == L' ') part.pop_back();
        if (!part.empty()) raw.push_back(part);
        if (i < low.size()) s = i + (low[i] == L',' || low[i] == L';' ? 1 : (low.compare(i, 5, L" and ") == 0 ? 5 : 4));
    }
    std::vector<TaskPart> out;
    std::wstring verb;
    for (auto& p : raw) {
        std::wstring first = p.substr(0, p.find(L' '));
        std::wstring fl = first;
        for (auto& ch : fl) ch = towlower(ch);
        std::wstring text = p;
        // a word ending in -ing starts a part of its own only when it is a known verb or nothing came
        // before ("and lightning elementals" keeps the verb before it)
        bool own = IsVerbWord(fl) && (verb.empty() || !(fl.size() > 5 && fl.compare(fl.size() - 3, 3, L"ing") == 0) || IsKnownVerb(fl));
        if (own) verb = first;
        else if (!verb.empty()) text = verb + L" " + p;
        TaskPart tp{text, L"", false};
        tp.lower = text;
        for (auto& ch : tp.lower) ch = towlower(ch);
        std::wstring v = tp.lower.substr(0, tp.lower.find(L' '));
        tp.kill = IsKillWord(v);
        out.push_back(tp);
    }
    if (out.empty()) {
        TaskPart tp{t, low, false};
        out.push_back(tp);
    }
    return out;
}

// "3 of 5" in a task line (the tracker's count, "3/5" read out), or "".
static std::wstring CountIn(const std::wstring& s) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (!iswdigit(s[i]) || (i && iswdigit(s[i - 1]))) continue;
        size_t j = i;
        while (j < s.size() && iswdigit(s[j])) ++j;
        if (s.compare(j, 4, L" of ") != 0) continue;
        size_t k = j + 4, m = k;
        while (m < s.size() && iswdigit(s[m])) ++m;
        if (m > k) return s.substr(i, m - i);
    }
    return L"";
}

// A task line without its count ("Defeat centaurs, 3 of 5": "Defeat centaurs"), to tell a count
// going up from a new task.
static std::wstring WithoutCount(const std::wstring& s) {
    std::wstring c = CountIn(s);
    if (c.empty()) return s;
    std::wstring t = s;
    size_t at = t.find(c);
    t.erase(at, c.size());
    while (at > 0 && at <= t.size() && (t[at - 1] == L' ' || t[at - 1] == L',' || t[at - 1] == L':')) t.erase(--at, 1);
    return t;
}

// What the tracker asks for, said with an objective: its open tasks (with the story or event they
// belong to) and its guidance sentences ("Speak to this scout to reveal new renown hearts.").
struct QuestLine {
    std::wstring text, lower, quest;
    int percent;
    bool hint = false;  // the tracker's suggestion of what to do next (a heart to go to, a scout), not a quest you are on
    bool heart = false;  // the renown heart you are in
    const DbArea* area = nullptr;  // its heart or event in the quest database: where its ground is
    bool event = false;            // a dynamic event (its bar may be an enemy's health, not progress)
};
// The quests you are on: no suggestions of what to do next (hearts not started, scouts).
static std::vector<QuestLine> ActiveQuestLines();
static bool ActiveHeartPos(Vec3& out);
static bool InQuestArea(const QuestLine& q, const Vec3& p, bool haveHeart, const Vec3& heartPos, bool named = false);
static std::wstring TrackerTitle();
static std::vector<QuestLine> QuestLines();
static std::wstring SuggestedHeart();

static std::wstring TrimEnd(std::wstring t) {
    while (!t.empty() && (t.back() == L'.' || t.back() == L' ')) t.pop_back();
    return t;
}

// ", 24 percent done" for a heart; an event's bar can be an enemy's health: ", bar at 100 percent".
static std::wstring QuestPercent(const QuestLine& q) {
    return L", " + std::to_wstring(q.percent) + (q.event ? L" percent on its bar" : L" percent done");
}

// Said after an objective's name and direction: the quest it is for, how far along, then the task
// ("Help Delilah keep the farmer's fields safe, 18 percent done. Kill termites, ...").
static std::wstring QuestDetail(const QuestLine& q) {
    std::wstring t = TrimEnd(q.text);
    if (q.hint) return L"Suggested next: " + t;
    if (q.quest.empty() || TrimEnd(q.quest) == t) return q.percent >= 0 ? t + QuestPercent(q) : t;
    // what to do first (with its count, "Defeat centaurs, 3 of 5"), then the quest it is for
    std::wstring s = t + L". For " + TrimEnd(q.quest);
    if (q.percent >= 0) s += QuestPercent(q);
    return s;
}

static std::wstring CharacterName(uintptr_t ch);

static const wchar_t* const kKillVerbs[] = {L"kill", L"defeat", L"slay", L"destroy", L"fight", L"stop", L"hunt", L"eliminate", nullptr};
static const wchar_t* const kTalkVerbs[] = {L"speak", L"talk", L"meet", L"find", L"follow", L"escort", L"help", L"protect", L"rescue", L"save", L"revive", nullptr};
static const wchar_t* const kObjectVerbs[] = {L"collect", L"gather", L"pick", L"get", L"take", L"retrieve", L"find", L"search", L"inspect",
                                              L"examine", L"interact", L"use", L"activate", L"open", L"destroy", L"repair", L"plant",
                                              L"place", L"light", L"read", L"investigate", L"check", L"loot", L"grab", L"uproot",
                                              L"feed", L"fill", L"harvest", L"dig", L"burn", L"clean", L"fix", L"build", L"chop",
                                              L"mine", L"deliver", L"carry", L"throw", L"ring", L"extinguish", L"douse", L"free",
                                              L"water", L"bring", L"recover", L"salvage", L"sabotage", L"disable", L"defuse", nullptr};
// Verbs a heart's parts start with besides those ("tending corn", "entertaining cattle").
static const wchar_t* const kPartVerbs[] = {L"tend", L"stomp", L"entertain", L"defend", L"squish", L"drive", L"cull", L"clear", L"smash",
                                            L"attack", L"thin", L"guard", L"patrol", L"scout", L"assist", L"train", L"spar", L"play",
                                            L"pet", L"feed", L"herd", L"round", L"chase", L"scare", L"catch", L"capture", L"trap", L"check",
                                            L"break", L"bless", L"heal", L"cure", L"calm", L"distract", L"sell", L"buy", L"craft", L"cook",
                                            L"keep", L"hold", L"secure", L"retake", L"reclaim", L"support", L"aid", nullptr};
static const wchar_t* const kKillWords[] = {L"kill", L"defeat", L"slay", L"hunt", L"fight", L"eliminate", L"squish", L"cull", L"defend",
                                            L"attack", L"thin", L"clear", L"drive", L"stop", L"guard", L"protect", L"secure", L"retake",
                                            L"reclaim", nullptr};  // not stomp, smash, break: those are done to things

// A verb's root: "tending" tend, "stomping" stomp, "kills" kill, "entertaining" entertain.
static std::wstring VerbRoot(std::wstring w) {
    size_t n = w.size();
    if (n > 5 && w.compare(n - 3, 3, L"ing") == 0) {
        w = w.substr(0, n - 3);
        n = w.size();
        if (n > 2 && w[n - 1] == w[n - 2] && w[n - 1] != L'l' && w[n - 1] != L's') w.pop_back();  // stopping: stop
        return w;
    }
    return Stem(w);
}

static bool InList(const std::wstring& w, const wchar_t* const* list) {
    for (const wchar_t* const* v = list; *v; ++v)
        if (w == *v) return true;
    return false;
}

// A word's root in a list, with a silent e put back ("driving" drive, "securing" secure).
static bool RootIn(const std::wstring& w, const wchar_t* const* list) {
    std::wstring r = VerbRoot(w);
    return InList(r, list) || InList(r + L"e", list);
}

// A verb the mod knows (not just any word ending in -ing).
static bool IsKnownVerb(const std::wstring& w) {
    return RootIn(w, kKillVerbs) || RootIn(w, kTalkVerbs) || RootIn(w, kObjectVerbs) || RootIn(w, kPartVerbs) || RootIn(w, kKillWords);
}

static bool IsVerbWord(const std::wstring& w) { return IsKnownVerb(w) || (w.size() > 5 && w.compare(w.size() - 3, 3, L"ing") == 0); }

static bool IsKillWord(const std::wstring& w) { return RootIn(w, kKillWords); }

// Words that name the same things ("entertaining cattle" is about the Brown Cow): a kind word and
// its members, both ways; members are not each other's (a cow is not a moa).
static std::vector<std::wstring> WordAndKin(const std::wstring& w) {
    static const wchar_t* kin[][6] = {{L"cattle", L"cow", L"bull", L"calf", L"ox", nullptr},
                                      {L"livestock", L"cow", L"sheep", L"pig", L"moa", nullptr},
                                      {L"bandit", L"thug", L"cutpurse", L"thief", nullptr},
                                      {L"crop", L"corn", L"wheat", L"pumpkin", L"cabbage", nullptr},
                                      {L"vermin", L"rat", L"spider", L"wurm", nullptr},
                                      {L"undead", L"risen", L"ghost", L"skeleton", nullptr}};
    std::vector<std::wstring> out{w};
    for (auto& row : kin) {
        if (w == row[0]) {
            for (int i = 1; row[i]; ++i) out.push_back(row[i]);
        } else {
            for (int i = 1; row[i]; ++i)
                if (w == row[i]) out.push_back(row[0]);
        }
    }
    return out;
}

// Which part of a task a thing is for, -1 none. att: the character's attitude (1 hostile, 2 the
// yellow creatures you can attack, 0 / 3 friendly or neutral), -1 for an object.
//  1. an enemy (or a yellow creature the task names): a part to defeat that names what it is, then
//     one that names it at all, then any part to defeat ("defending the fields")
//  2. the part about what it is, by its last name word ("Brown Cow" a cow: "entertaining cattle";
//     "Wurm Mound" a mound: "stomping wurm mounds"); for an object, a part to do something to it
//     before a part to fight ("squish spider egg sacs" still counts for the egg sacs)
//  3. a character: a part that shares another word ("Farmer Diah")
// A part's own verb is not one of its words for this ("check traps": traps, not check).
static int PartFor(const std::vector<TaskPart>& parts, const std::wstring& name, int att, bool object) {
    auto nw = KeyWords(name, object);
    if (nw.empty()) return -1;
    std::vector<std::vector<std::wstring>> pws;
    for (auto& p : parts) {
        auto pw = KeyWords(p.lower, false);
        std::wstring verb = Stem(p.lower.substr(0, p.lower.find(L' ')));
        if (!pw.empty() && pw[0] == verb) pw.erase(pw.begin());
        pws.push_back(pw);
    }
    // A word the task puts before the matched one says which ("lost moas", "drake eggs", "spider egg
    // sacs"): the name has to have it too ("Lost Moa Chick", not "Golden Moa" or "Domesticated Moa").
    auto describedOk = [&](size_t i, const std::wstring& matched) {
        std::vector<std::wstring> raw;
        std::wstring w;
        for (wchar_t ch : parts[i].lower + L" ") {
            if (iswalpha(ch) || ch == L'\'') { w += ch; continue; }
            if (!w.empty()) raw.push_back(w);
            w.clear();
        }
        for (size_t k = 1; k < raw.size(); ++k) {
            if (Stem(raw[k]) != matched) continue;
            const std::wstring& before = raw[k - 1];
            if (KeyWords(before, false).empty() || IsVerbWord(before)) return true;  // "for", "the", a verb: nothing said about which
            std::wstring m = Stem(before);
            for (auto& a : nw)
                for (auto& kin : WordAndKin(a))
                    if (kin == m) return true;
            return false;
        }
        return true;
    };
    auto hasWord = [&](size_t i, const std::wstring& a) {
        for (auto& k : WordAndKin(a))
            for (auto& b : pws[i])
                if (k == b && describedOk(i, b)) return true;
        return false;
    };
    auto hasAny = [&](size_t i) {
        for (auto& a : nw)
            if (hasWord(i, a)) return true;
        return false;
    };
    const std::wstring& head = nw.back();
    if (!object && (att == 1 || att == 2)) {
        bool named = false;
        for (size_t i = 0; i < parts.size(); ++i) named = named || hasAny(i);
        if (att == 1 || named) {
            for (size_t i = 0; i < parts.size(); ++i)
                if (parts[i].kill && hasWord(i, head)) return (int)i;
            for (size_t i = 0; i < parts.size(); ++i)
                if (parts[i].kill && hasAny(i)) return (int)i;
            // a fight part about any enemy ("eliminate threats", "defeat enemies") before one about
            // some other kind ("kill vermin" is not about the Awakened)
            static const wchar_t* general[] = {L"threat", L"enemy", L"foe", L"hostile", L"creature", L"monster", L"invader",
                                               L"attacker", L"field", L"area", L"route", L"road", nullptr};
            for (size_t i = 0; i < parts.size(); ++i) {
                if (!parts[i].kill) continue;
                for (auto& w : KeyWords(parts[i].lower, false))
                    for (const wchar_t* const* g = general; *g; ++g)
                        if (w == *g) return (int)i;
            }
            for (size_t i = 0; i < parts.size(); ++i)
                if (parts[i].kill) return (int)i;
        }
    }
    for (size_t i = 0; i < parts.size(); ++i)
        if (!parts[i].kill && hasWord(i, head)) return (int)i;
    for (size_t i = 0; i < parts.size(); ++i)
        if (hasWord(i, head)) return (int)i;
    if (!object)
        for (size_t i = 0; i < parts.size(); ++i)
            if (hasAny(i)) return (int)i;
    return -1;
}

static std::wstring Capital(std::wstring s) {
    if (!s.empty()) s[0] = towupper(s[0]);
    return s;
}

// Said after an objective's name and direction when it is for one part of a task: that part (with
// the tracker's count when it has one), then the quest and how far along ("Stomping wurm mounds.
// For Help Diah tend her farm, 24 percent done").
static std::wstring PartDetail(const QuestLine& q, const std::vector<TaskPart>& parts, int part) {
    if (part < 0 || part >= (int)parts.size() || parts.size() < 2) return QuestDetail(q);
    std::wstring s = Capital(parts[part].text);
    std::wstring count = CountIn(q.text);
    if (!count.empty() && s.find(count) == std::wstring::npos) s += L", " + count;
    if (!q.quest.empty() && TrimEnd(q.quest) != TrimEnd(q.text)) {
        s += L". For " + TrimEnd(q.quest);
        if (q.percent >= 0) s += QuestPercent(q);
    }
    return s;
}

// An object the tracker is about: its name in a task, or a key word of it in a task that has an
// object verb anywhere ("Kill termites, uproot termite larvae, and feed prickly fruit to hungry
// moas": Larva Tail, Prickly Tree).
static int ObjectTaskMatch(const std::vector<std::wstring>& tasks, const std::wstring& name) {
    int whole = TaskMatch(tasks, name, kObjectVerbs);
    if (whole >= 0) return whole;
    for (size_t i = 0; i < tasks.size(); ++i) {
        bool verb = false;
        for (auto& w : KeyWords(tasks[i], false))
            for (const wchar_t* const* v = kObjectVerbs; *v; ++v)
                if (w == Stem(*v)) verb = true;
        if (verb && SharesKeyWord(tasks[i], name, true)) return (int)i;
    }
    return -1;
}

// Everything the scanner knows about one character around the player.
struct CharInfo {
    uint32_t id;
    uintptr_t agent, ch;
    std::wstring name;
    Vec3 pos;
    int att;  // 0 friendly, 1 hostile, 2 indifferent, 3 neutral
    bool player, service, questMark, objective, giver;
    const wchar_t* role;  // "scout", "merchant", or null
    std::wstring detail;  // the quest line it is the objective of, or the quest it offers
};

static std::vector<CharInfo> ScanCharacterInfo() {
    std::vector<CharInfo> out;
    Snapshot s;
    s.Take();
    auto plates = ReadNameplates(s);
    auto markers = AgentMarkers();
    auto players = PlayerCharacters();
    auto quests = ActiveQuestLines();  // quests you are on: not the tracker's suggestions
    std::vector<std::wstring> lower;
    for (auto& q : quests) lower.push_back(q.lower);
    Vec3 heartPos{};
    bool haveHeart = ActiveHeartPos(heartPos);
    std::vector<std::vector<TaskPart>> parts;
    for (auto& q : quests) parts.push_back(SplitParts(q.text));
    uintptr_t cc = CharClient(), arr = 0, mine = MyAgent();
    uint32_t n = 0;
    if (!cc || !Read(cc + ctxoff::charArray, arr) || !Read(cc + ctxoff::charCount, n)) return out;
    for (uint32_t i = 0; i < n && i < 200000; ++i) {
        uintptr_t ch = 0, agent = 0;
        if (!Read(arr + i * 8, ch) || !ch || !Read(ch + ctxoff::charAgent, agent) || !agent || agent == mine) continue;
        CharInfo c{};
        c.id = i;
        c.agent = agent;
        c.ch = ch;
        if (!AgentPos(agent, c.pos)) continue;
        c.att = AttitudeToward(agent);
        c.name = AgentName(agent);  // the game's own name for it, near or far
        if (c.name.empty()) {
            auto pl = plates.find(agent);
            if (pl != plates.end()) c.name = pl->second.name;
        }
        if (c.name.empty()) c.name = CharacterName(ch);
        if (c.name.empty()) continue;  // nothing the game calls it: not something to go to
        c.player = players.count(ch) != 0;
        auto mk = markers.find(i);
        if (mk != markers.end())
            for (auto& m : mk->second) {
                if (m.cat == mkoff::catService) {
                    c.service = true;
                    if (!c.role) c.role = MarkerRole(m.def);
                } else if (m.cat == mkoff::catScoutMark) {
                    if (!c.role) c.role = L"scout";
                } else if (m.cat != mkoff::catPoi && m.cat != mkoff::catDecoration) {
                    c.questMark = true;
                }
                static std::unordered_map<uint64_t, bool> logged;  // learn the marker kinds as they come
                uint64_t k = ((uint64_t)m.cat << 32) | m.def;
                if (!logged[k]) { logged[k] = true; Log("marker category %u definition %u on %s%s", m.cat, m.def, Narrow(c.name).c_str(), c.player ? " (player)" : ""); }
            }
        if (!c.player) {
            // A character the tracker names is an objective: someone to speak to or help ("Speak with
            // Caithe's spirit"), or enemies to defeat ("Kill 5 Nightmare Hounds").
            int t = TaskMatch(lower, c.name, c.att == 1 ? kKillVerbs : kTalkVerbs, c.att == 1);
            if (t >= 0 && !InQuestArea(quests[t], c.pos, haveHeart, heartPos)) t = -1;
            // On a heart's or event's ground: what one of its parts is about ("entertaining cattle":
            // the Brown Cow), or for an enemy a part that asks to defeat ("defending the fields").
            int part = -1;
            for (size_t i = 0; i < quests.size() && t < 0; ++i) {
                if (!quests[i].area && !quests[i].heart) continue;
                if (!InQuestArea(quests[i], c.pos, haveHeart, heartPos)) continue;
                int pi = PartFor(parts[i], c.name, c.att, false);
                if (pi >= 0) { t = (int)i; part = pi; }
            }
            if (t >= 0) {
                if (part < 0) part = PartFor(parts[t], c.name, c.att, false);
                c.objective = true;
                c.detail = PartDetail(quests[t], parts[t], part);
            }
            // A quest mark on someone the tracker does not name: a quest to pick up. Scouts reveal the
            // renown hearts around them.
            bool scout = c.role && wcscmp(c.role, L"scout") == 0;
            if (!c.objective && c.att != 1 && (c.questMark || scout)) {
                c.giver = true;
                c.detail = scout ? L"Scout: reveals the renown hearts of this area" : L"Has a quest for you";
            }
        }
        out.push_back(c);
    }
    // "Speak to this scout": the nearest character of the role the tracker names is the objective.
    Vec3 me;
    if (MyPos(me))
        for (auto& q : quests)
            for (const wchar_t* role : {L"scout", L"merchant"}) {
                if (!HasWord(q.lower, role)) continue;
                CharInfo* best = nullptr;
                for (auto& c : out)
                    if (!c.player && c.role && wcscmp(c.role, role) == 0 && (!best || DistMeters(me, c.pos) < DistMeters(me, best->pos))) best = &c;
                if (best && !best->objective) { best->objective = true; best->giver = false; best->detail = QuestDetail(q); }
            }
    // Someone named in the step who also carries a quest mark is the one: others of the same name
    // (another "Caithe" further off) are not objectives.
    std::unordered_map<std::wstring, bool> markedNames;
    for (auto& c : out)
        if (c.objective && c.questMark) markedNames[c.name] = true;
    for (auto& c : out)
        if (c.objective && !c.questMark && markedNames.count(c.name)) c.objective = false;
    return out;
}

static std::vector<ScanResult> ScanCharacters(int cat) {
    std::vector<ScanResult> out;
    for (auto& c : ScanCharacterInfo()) {
        bool keep = false;
        if (cat == CAT_ENEMIES) keep = c.att == 1;
        else if (cat == CAT_FRIENDLY) keep = c.att != 1 && c.att >= 0 && !c.player;
        else if (cat == CAT_PLAYERS) keep = c.player;
        else if (cat == CAT_SERVICES) keep = c.service && !c.player;
        else if (cat == CAT_QUEST_GIVERS) keep = c.giver;
        else if (cat == CAT_OBJECTIVES) keep = c.objective;
        if (!keep) continue;
        std::wstring name = c.name;
        if (c.role && cat != CAT_ENEMIES) name += std::wstring(L", ") + c.role;
        else if (cat == CAT_SERVICES) name += L", service";
        if (cat == CAT_FRIENDLY && c.att >= 2) name += L", neutral";
        if (cat == CAT_OBJECTIVES && c.att == 1) name += L", enemy";
        if (cat == CAT_ENEMIES && c.objective) name += L", objective";
        std::wstring detail = (cat == CAT_OBJECTIVES || cat == CAT_QUEST_GIVERS || (cat == CAT_ENEMIES && c.objective)) ? c.detail : L"";
        out.push_back({(uint64_t)c.id, name, c.pos, c.agent, detail});
    }
    return out;
}

// Objects in the world: every agent that is not a character (gadgets, type 10: usable objects,
// gathering spots, waypoints, portals, items to pick up; 11: attack targets), with the game's name
// for it. Nameless ones (scenery the game does not name) are left out.
static const uintptr_t kAgentType = 0x8;  // agent: 0 character, 10 gadget, 11 attack target
struct ObjectInfo { uintptr_t agent; uint32_t id; std::wstring name; Vec3 pos; };
static std::vector<ObjectInfo> WorldObjects() {
    std::vector<ObjectInfo> out;
    Vec3 me;
    if (!MyPos(me)) return out;
    for (auto& a : AllAgents()) {
        if (a.type == 0) continue;
        Vec3 p;
        if (!AgentPos(a.agent, p) || (fabsf(p.x) < 1 && fabsf(p.y) < 1)) continue;  // not placed in the world
        if (!std::isfinite(p.z) || fabsf((me.z - p.z) * 0.0254f) > 2000.0f) continue;  // no real position (millions of meters down)
        if (DistMeters(me, p) < 0.3f && fabsf(me.z - p.z) < 40) continue;  // riding on the player
        std::wstring name = AgentName(a.agent);
        if (name.empty()) continue;
        out.push_back({a.agent, a.id, name, p});
    }
    return out;
}

static bool EndsWith(const std::wstring& s, const wchar_t* tail) {
    size_t n = wcslen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

static std::vector<ScanResult> ScanPlaces() {
    std::vector<ScanResult> out;
    Vec3 me;
    if (!MyPos(me)) return out;
    // Waypoints are objects too, with their names ("Astorea Waypoint").
    std::vector<ObjectInfo> waypoints;
    for (auto& o : WorldObjects())
        if (EndsWith(o.name, L"Waypoint")) waypoints.push_back(o);
    uintptr_t coll = ContextCollection(), poi = 0, arr = 0;
    uint32_t n = 0;
    // In an instance (map type 4) or a tutorial instance (7, the story's start) the open world's
    // points of interest are listed but out of reach.
    auto* mc = MumbleCtx();
    bool instance = mc && (mc->mapType == 4 || mc->mapType == 7);
    std::unordered_map<uintptr_t, bool> named;
    if (!instance && coll && Read(coll + poioff::context, poi) && poi && Read(poi + poioff::array, arr) && Read(poi + poioff::count, n) && n <= 5000)
        for (uint32_t i = 0; i < n; ++i) {
            uintptr_t e = 0;
            struct { float x, y; } c;
            uint32_t type = 0;
            Vec3 w;
            if (!Read(arr + i * 8, e) || !e || !Read(e + poioff::pos, c) || !Read(e + poioff::type, type)) continue;
            if (!ContinentToWorld(c.x, c.y, w) || DistMeters(me, w) > 2000) continue;  // this map's places
            std::wstring name = PlaceName(type);
            if (type == 2)  // the waypoint object standing there gives its name and height
                for (auto& wp : waypoints)
                    if (DistMeters(wp.pos, w) < 40) { name = wp.name; w = wp.pos; named[wp.agent] = true; break; }
            out.push_back({(uint64_t)e, name, w, 0});
        }
    for (auto& wp : waypoints)
        if (!named[wp.agent]) out.push_back({(uint64_t)wp.id, wp.name, wp.pos, 0});
    return out;
}

static std::vector<std::wstring> TrackerLines();
struct TrackerLine { std::wstring text; bool task, done; };
static std::vector<TrackerLine> TrackerItems();

// ---------------------------------------------------------------- renown hearts
// A heart still to do is a place marker (category 10, definition 2831) at the heart's middle. Its
// title shows only in the tracker while you are in it, so the mod remembers each title with where
// you were (per map), in %LOCALAPPDATA%\GW2 Access\hearts.txt, and names the marker after the
// remembered heart nearest it.
struct HeartMemory { uint32_t map; Vec3 pos; std::wstring title; };
static std::vector<HeartMemory> g_hearts;
static bool g_heartsLoaded;

static std::wstring HeartsFile() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    return (n ? std::wstring(buf, n) : std::wstring(L".")) + L"\\GW2 Access\\hearts.txt";
}

static void LoadHearts() {
    if (g_heartsLoaded) return;
    g_heartsLoaded = true;
    FILE* f = _wfopen(HeartsFile().c_str(), L"r, ccs=UTF-8");
    if (!f) return;
    wchar_t line[1024];
    while (fgetws(line, 1024, f)) {
        HeartMemory h{};
        wchar_t title[900] = {};
        if (swscanf(line, L"%u\t%f\t%f\t%f\t%899[^\n]", &h.map, &h.pos.x, &h.pos.y, &h.pos.z, title) == 5) {
            h.title = title;
            g_hearts.push_back(h);
        }
    }
    fclose(f);
}

static void RememberHeartAt(const std::wstring& title, const Vec3& me) {
    LoadHearts();
    auto* mc = MumbleCtx();
    if (!mc || title.empty()) return;
    for (auto& h : g_hearts)
        if (h.map == mc->mapId && h.title == title) return;  // known
    g_hearts.push_back({mc->mapId, me, title});
    FILE* f = _wfopen(HeartsFile().c_str(), L"a, ccs=UTF-8");
    if (!f) return;
    fwprintf(f, L"%u\t%.1f\t%.1f\t%.1f\t%ls\n", mc->mapId, me.x, me.y, me.z, title.c_str());
    fclose(f);
    Log("heart remembered: %s", Narrow(title).c_str());
}

static void RememberHeart(const std::wstring& title) {
    Vec3 me;
    if (MyPos(me)) RememberHeartAt(title, me);
}

struct HeartPlace { uintptr_t marker; Vec3 pos; std::wstring title; bool started; };
static std::vector<HeartPlace> HeartPlaces() {
    std::vector<HeartPlace> out;
    LoadHearts();
    uintptr_t coll = ContextCollection(), mk = 0, arr = 0;
    uint32_t n = 0;
    auto* mc = MumbleCtx();
    if (!coll || !Read(coll + mkoff::context, mk) || !mk || !Read(mk + mkoff::placeEntries, arr) || !Read(mk + mkoff::placeCount, n) || n > 1000) return out;
    for (uint32_t i = 0; i < n; ++i) {
        uintptr_t marker = 0;
        MarkerInfo mi;
        Vec3 p;
        if (!Read(arr + i * mkoff::placeEntrySize + mkoff::placeMarker, marker) || !marker || !ReadMarker(marker, mi) ||
            mi.cat != mkoff::catScoutMark || !Read(marker + mkoff::markerPos, p) || !std::isfinite(p.x))
            continue;
        // every place marker of category 10 is a heart (definitions differ by map and state: 385 not
        // started; 2831, 261 worked on)
        HeartPlace h{marker, p, L"", mi.def != mkoff::defHeartNew};
        LoadDb();
        if (mc && g_dbMaps.count(mc->mapId)) {
            // the quest database's heart whose ground it is on
            for (auto& a : g_db)
                if (a.heart && a.map == mc->mapId && InDbArea(a, p, 30.0f)) { h.title = a.title; break; }
        } else {
            float best = 150;  // meters: a heart's area
            for (auto& m : g_hearts)
                if (mc && m.map == mc->mapId && DistMeters(m.pos, p) < best) { best = DistMeters(m.pos, p); h.title = m.title; }
        }
        out.push_back(h);
    }
    return out;
}

static bool IsHeartMarker(uintptr_t marker) {
    MarkerInfo mi;
    return ReadMarker(marker, mi) && mi.cat == mkoff::catScoutMark;
}

struct TrackerGroup;
static std::vector<TrackerGroup> TrackerGroups();
static std::wstring CurrentHeartTitle();  // the heart you are in (the tracker's group with a progress bar), or ""

// The heart you are in is an objective; the others are quest givers.
static bool HeartActive(const Vec3& heartPos, const std::wstring& title, const std::wstring& current) {
    if (current.empty()) return false;
    if (!title.empty()) return TitleKey(title) == TitleKey(current);
    Vec3 me;
    return MyPos(me) && DistMeters(me, heartPos) < 120;
}

// The middle of the renown heart you are in: its map marker, else the quest database's middle.
static bool ActiveHeartPos(Vec3& out) {
    std::wstring now = CurrentHeartTitle();
    if (now.empty()) return false;
    for (auto& h : HeartPlaces())
        if (HeartActive(h.pos, h.title, now)) { out = h.pos; return true; }
    if (const DbArea* a = DbFind(now, 1)) {
        Vec3 me{};
        MyPos(me);
        out = {a->c.x, a->c.y, me.z};
        return true;
    }
    return false;
}

static const float kHeartArea = 250.0f;  // meters round a heart's marker that are its ground

// Whether something at p can be what this quest line is about: for a heart, it has to be on the
// heart's ground (another field's Wurm Mound 800 m off is not this heart's).
static bool InQuestArea(const QuestLine& q, const Vec3& p, bool haveHeart, const Vec3& heartPos, bool named) {
    if (!std::isfinite(p.z) || fabsf(p.z) > 1e6f) return false;  // no real position
    // the heart's ground and 25 m round it; a thing the task names (death markers, stakes) up to
    // 120 m round it (a heart's tasks go along roads and rivers out of its outline: "along the
    // trade route"); an event's ground and 40 m
    if (q.area) return InDbArea(*q.area, p, q.area->heart ? (named ? 120.0f : 25.0f) : 40.0f);
    if (!q.heart) return true;
    if (haveHeart) return DistMeters(p, heartPos) <= kHeartArea;
    Vec3 me;
    return !MyPos(me) || DistMeters(p, me) <= kHeartArea;
}

// Whether a task is about defeating enemies ("Kill drakes", "Squish spiders", "defending the fields").
static bool IsKillTask(const std::wstring& lower) {
    static const wchar_t* verbs[] = {L"kill", L"defeat", L"slay", L"hunt", L"fight", L"eliminate", L"squish", L"cull", L"stomp",
                                     L"smash", L"defend", L"defending", L"attack", L"thin", L"clear", L"drive", L"stop", nullptr};
    for (auto& w : KeyWords(lower, false))
        for (const wchar_t* const* v = verbs; *v; ++v)
            if (w == Stem(*v)) return true;
    return false;
}

// Objectives that are places: the place markers of the marker context that belong to a quest you
// are on. Points of interest (Locations) and hearts you are not in (Quest givers) never; a marker
// on the ground of the heart you are in is that heart's; another marker is the story step's or
// event's you are on, and with none of those it is nobody's (a marker for something not started).
// The heart you are in is listed as its area ("Help Diah tend her farm, heart area"), the place to
// go to find what it asks for. Each place says which quest line it is for (quest, index into lines).
struct ObjectivePlace { ScanResult r; int quest; bool area; };
static std::vector<ObjectivePlace> ScanObjectivePlaces(const std::vector<QuestLine>& quests) {
    std::vector<ObjectivePlace> out;
    uintptr_t coll = ContextCollection(), mk = 0, arr = 0;
    uint32_t n = 0;
    if (!coll || !Read(coll + mkoff::context, mk) || !mk || !Read(mk + mkoff::placeEntries, arr) ||
        !Read(mk + mkoff::placeCount, n) || n > 1000)
        return out;
    Vec3 me;
    if (!MyPos(me)) return out;
    std::wstring heartNow = CurrentHeartTitle();
    std::vector<HeartPlace> hearts;
    if (!heartNow.empty()) hearts = HeartPlaces();
    Vec3 heartPos{};
    bool haveHeart = false;
    for (auto& h : hearts)
        if (HeartActive(h.pos, h.title, heartNow)) { heartPos = h.pos; haveHeart = true; }
    int heartQ = -1, otherQ = -1;
    for (size_t i = 0; i < quests.size(); ++i) {
        if (quests[i].heart) { if (heartQ < 0) heartQ = (int)i; }
        else if (!quests[i].area) otherQ = (int)i;  // the last story line (no ground of its own): the one being worked on
    }
    static std::unordered_map<uint64_t, bool> logged;  // learn the place marker kinds as they come
    for (uint32_t i = 0; i < n; ++i) {
        uintptr_t marker = 0;
        Vec3 p;
        MarkerInfo mi;
        if (!Read(arr + i * mkoff::placeEntrySize + mkoff::placeMarker, marker) || !marker || !ReadMarker(marker, mi) ||
            mi.cat == mkoff::catPoi || mi.cat == mkoff::catDecoration || !Read(marker + mkoff::markerPos, p) ||
            !std::isfinite(p.x) || !std::isfinite(p.z) || fabsf(p.z) > 1e6f || DistMeters(me, p) > 5000)
            continue;
        uint64_t k = ((uint64_t)mi.cat << 32) | mi.def;
        if (!logged[k]) { logged[k] = true; Log("place marker category %u definition %u, %.0f m away", mi.cat, mi.def, DistMeters(me, p)); }
        if (IsHeartMarker(marker)) {
            bool active = false;
            for (auto& h : hearts)
                if (h.marker == marker) active = HeartActive(h.pos, h.title, heartNow);
            if (!active || heartQ < 0) continue;  // a heart you are not in: a quest giver
            out.push_back({{(uint64_t)marker, L"", p, 0}, heartQ, true});
            continue;
        }
        // whose it is: the quest whose ground (quest database) it is on; else the heart you are in
        // when it is near its middle; else the story step you are on (story steps have no ground in
        // the database); a marker on no quest's ground is nobody's
        int q = -1;
        for (size_t j = 0; j < quests.size() && q < 0; ++j)
            if (quests[j].area && InDbArea(*quests[j].area, p, 30.0f)) q = (int)j;
        if (q < 0 && heartQ >= 0 && !quests[heartQ].area && haveHeart && DistMeters(p, heartPos) <= kHeartArea) q = heartQ;
        if (q < 0 && otherQ >= 0) q = otherQ;
        if (q < 0) continue;  // belongs to no quest you are on
        out.push_back({{(uint64_t)marker, L"", p, 0}, q, false});
    }
    // the heart's and the events' grounds from the quest database, when no marker stands for them
    std::unordered_map<std::wstring, bool> areaDone;
    for (auto& o : out)
        if (o.area) areaDone[quests[o.quest].quest] = true;
    for (size_t j = 0; j < quests.size(); ++j) {
        const QuestLine& q = quests[j];
        if (!q.area || areaDone[q.quest] || !(q.heart || q.event)) continue;
        areaDone[q.quest] = true;
        Vec3 c{q.area->c.x, q.area->c.y, q.area->heart || q.area->c.z == 0 ? me.z : q.area->c.z};
        uint64_t key = std::hash<std::wstring>()(q.quest) | 1ull << 63;
        out.push_back({{key, L"", c, 0}, (int)j, true});
    }
    // names: the task, numbered when one task has several places; the heart's area by its title
    std::unordered_map<int, int> count, seen;
    for (auto& o : out)
        if (!o.area) ++count[o.quest];
    for (auto& o : out) {
        const QuestLine& q = quests[o.quest];
        std::wstring detail;
        if (!q.quest.empty()) {
            detail = L"For " + TrimEnd(q.quest);
            if (q.percent >= 0) detail += QuestPercent(q);
        }
        if (o.area) {
            o.r.name = TrimEnd(q.quest.empty() ? q.text : q.quest) + (q.event ? L", event area" : L", heart area");
            o.r.detail = detail.empty() ? TrimEnd(q.text) : detail + L". " + TrimEnd(q.text);
            continue;
        }
        std::wstring name = TrimEnd(q.text);
        if (count[o.quest] > 1) name += L", place " + std::to_wstring(++seen[o.quest]);
        o.r.name = name;
        o.r.detail = detail;
    }
    return out;
}

// Objectives: characters (above), objects the tracker names ("Collect the seeds"), and the
// objective markers at places, for quests you are on only. A marker on an object becomes that
// object, so walking there ends at the object itself. A quest that asks you to defeat enemies and
// has none close enough to list gets its area ("Kill area: ...", or the heart's area) to walk to.
static void AddObjectiveObjectsAndPlaces(std::vector<ScanResult>& r) {
    auto quests = ActiveQuestLines();
    std::vector<std::wstring> tasks;
    for (auto& q : quests) tasks.push_back(q.lower);
    Vec3 heartPos{};
    bool haveHeart = ActiveHeartPos(heartPos);
    auto places = ScanObjectivePlaces(quests);
    std::unordered_map<uintptr_t, bool> added;
    for (auto& x : r) added[x.agent] = true;
    // A character standing at an objective place is the objective (the scout to speak to).
    {
        uintptr_t cc = CharClient(), arr = 0, mine = MyAgent();
        uint32_t n = 0;
        auto players = PlayerCharacters();
        if (cc && Read(cc + ctxoff::charArray, arr) && Read(cc + ctxoff::charCount, n))
            for (auto it = places.begin(); it != places.end();) {
                if (it->area) { ++it; continue; }  // a heart's middle: the area, whoever stands there
                uintptr_t best = 0;
                uint32_t bestId = 0;
                float bestD = 4.0f;
                for (uint32_t i = 0; i < n && i < 200000; ++i) {
                    uintptr_t ch = 0, agent = 0;
                    Vec3 p;
                    if (!Read(arr + i * 8, ch) || !ch || players.count(ch) || !Read(ch + ctxoff::charAgent, agent) || agent == mine || !AgentPos(agent, p)) continue;
                    float d = DistMeters(it->r.pos, p);
                    if (d < bestD && fabsf(it->r.pos.z - p.z) * 0.0254f < 4) { bestD = d; best = agent; bestId = i; }
                }
                if (best) {
                    if (!added[best]) {
                        added[best] = true;
                        std::wstring nm = AgentName(best);
                        Vec3 p;
                        AgentPos(best, p);
                        std::wstring detail = it->r.detail.empty() ? it->r.name : it->r.detail + L". " + it->r.name;
                        r.push_back({(uint64_t)bestId, nm.empty() ? it->r.name : nm, p, best, detail});
                    }
                    it = places.erase(it);
                } else {
                    ++it;
                }
            }
    }
    std::vector<std::vector<TaskPart>> parts;
    for (auto& q : quests) parts.push_back(SplitParts(q.text));
    for (auto& o : WorldObjects()) {
        if (EndsWith(o.name, L"Waypoint")) continue;  // places to travel, under Locations
        int t = ObjectTaskMatch(tasks, o.name), part = -1;
        if (t >= 0 && !InQuestArea(quests[t], o.pos, haveHeart, heartPos, true)) t = -1;
        for (size_t i = 0; i < quests.size() && t < 0; ++i) {  // a part of a heart's or event's task names it
            if ((!quests[i].area && !quests[i].heart) || !InQuestArea(quests[i], o.pos, haveHeart, heartPos, true)) continue;
            int pi = PartFor(parts[i], o.name, -1, true);
            if (pi >= 0) { t = (int)i; part = pi; }
        }
        // a door or gate is only an objective when the task names one ("Moa Farm Gate" is not for
        // "search bushes for lost moas")
        std::wstring kind;
        if (IsOpener(o.name, &kind) && (t < 0 || !HasWord(quests[t].lower, kind))) continue;
        if (t >= 0 && part < 0) part = PartFor(parts[t], o.name, -1, true);
        std::wstring detail = t >= 0 ? PartDetail(quests[t], parts[t], part) : L"";
        bool marked = false;
        for (auto it = places.begin(); it != places.end();) {
            if (!it->area && DistMeters(it->r.pos, o.pos) < 3.0f && fabsf(it->r.pos.z - o.pos.z) * 0.0254f < 4) {
                marked = true;
                if (detail.empty()) detail = it->r.name;
                it = places.erase(it);
            } else {
                ++it;
            }
        }
        if ((t >= 0 || marked) && !added[o.agent]) {
            added[o.agent] = true;
            r.push_back({(uint64_t)o.id, o.name + L", object", o.pos, o.agent, detail});
        }
    }
    // Enemies to defeat and none listed (too far off to be seen yet): the quest's area is where to go.
    for (size_t i = 0; i < quests.size(); ++i) {
        if (!IsKillTask(quests[i].lower)) continue;
        std::wstring qd = QuestDetail(quests[i]), forQuest = L"For " + TrimEnd(quests[i].quest);
        bool enemies = false;
        for (auto& x : r)
            enemies = enemies || (EndsWith(x.name, L", enemy") && (x.detail == qd || (!quests[i].quest.empty() && x.detail.find(forQuest) != std::wstring::npos)));
        for (auto& pl : places) {
            if (pl.quest != (int)i) continue;
            if (pl.area) {
                pl.r.detail += enemies ? L". Enemies to defeat are listed too" : L". Enemies to defeat are around here; none close enough to list yet";
            } else if (!enemies) {
                pl.r.name = L"Kill area: " + pl.r.name;
                pl.r.detail += pl.r.detail.empty() ? L"Enemies to defeat are around here" : L". Enemies to defeat are around here";
            }
        }
    }
    for (auto& pl : places) r.push_back(pl.r);

    // A heart's part that no thing here is listed for ("clean up the trading post" names nothing to
    // look for): the things you can use on the heart's ground are listed as maybe for it ("Spider
    // Egg Sac, object, maybe. Maybe for: clean up the trading post"). Not gathering (ore, saplings,
    // plants, fish), not places to travel, not doors.
    static const wchar_t* notQuest[] = {L"ore", L"sapling", L"log", L"plant", L"herb", L"fish", L"mushroom", L"vegetable", L"tree",
                                        L"waypoint", L"vista", L"portal", L"gate", L"door", L"chest", L"node", L"wood", L"lumber",
                                        L"vein", L"deposit", L"strawberry", L"carrot", L"potato", L"onion", L"lettuce", L"herbs", nullptr};
    for (size_t i = 0; i < quests.size(); ++i) {
        if (!quests[i].heart || parts[i].size() < 2) continue;
        for (size_t pi = 0; pi < parts[i].size(); ++pi) {
            if (parts[i][pi].kill) continue;  // enemies: listed by what they are
            std::wstring head = Capital(parts[i][pi].text);
            bool listed = false;
            for (auto& x : r) listed = listed || x.detail.rfind(head, 0) == 0;
            if (listed) continue;
            std::wstring forQuest = TrimEnd(quests[i].quest);
            for (auto& o : WorldObjects()) {
                // (inside the heart's own outline only: the 120 m round it is for things the task names)
                bool onGround = quests[i].area ? InDbArea(*quests[i].area, o.pos, 10.0f) : InQuestArea(quests[i], o.pos, haveHeart, heartPos);
                if (added[o.agent] || IsOpener(o.name) || !onGround) continue;
                bool skip = false;
                for (auto& w : KeyWords(o.name, false))  // whole words ("Copper Ore": ore)
                    for (const wchar_t* const* k = notQuest; *k && !skip; ++k) skip = w == *k || w == Stem(*k);
                if (skip) continue;
                added[o.agent] = true;
                std::wstring detail = L"Maybe for: " + parts[i][pi].text + L". For " + forQuest;
                if (quests[i].percent >= 0) detail += QuestPercent(quests[i]);
                r.push_back({(uint64_t)o.id, o.name + L", object, maybe", o.pos, o.agent, detail});
            }
        }
    }
}
// Objects and items: everything named that is not a character or a waypoint (those are under
// Locations); an object the tracker names says so.
static std::vector<ScanResult> ScanObjects() {
    std::vector<ScanResult> out;
    auto quests = ActiveQuestLines();
    std::vector<std::wstring> tasks;
    for (auto& q : quests) tasks.push_back(q.lower);
    Vec3 heartPos{};
    bool haveHeart = ActiveHeartPos(heartPos);
    std::vector<std::vector<TaskPart>> parts;
    for (auto& q : quests) parts.push_back(SplitParts(q.text));
    for (auto& o : WorldObjects()) {
        if (EndsWith(o.name, L"Waypoint")) continue;
        int t = ObjectTaskMatch(tasks, o.name), part = -1;
        if (t >= 0 && !InQuestArea(quests[t], o.pos, haveHeart, heartPos, true)) t = -1;
        for (size_t i = 0; i < quests.size() && t < 0; ++i) {
            if ((!quests[i].area && !quests[i].heart) || !InQuestArea(quests[i], o.pos, haveHeart, heartPos, true)) continue;
            int pi = PartFor(parts[i], o.name, -1, true);
            if (pi >= 0) { t = (int)i; part = pi; }
        }
        std::wstring kind;
        if (t >= 0 && IsOpener(o.name, &kind) && !HasWord(quests[t].lower, kind)) t = -1;  // a gate is not "lost moas"
        if (t >= 0) {
            if (part < 0) part = PartFor(parts[t], o.name, -1, true);
            out.push_back({(uint64_t)o.id, o.name + L", objective", o.pos, o.agent, PartDetail(quests[t], parts[t], part)});
            continue;
        }
        out.push_back({(uint64_t)o.id, t >= 0 ? o.name + L", objective" : o.name, o.pos, o.agent, t >= 0 ? QuestDetail(quests[t]) : L""});
    }
    return out;
}

// The renown heart the tracker suggests next ("Help Danador manage his kennel."), or "".
static std::wstring SuggestedHeart() {
    for (auto& q : QuestLines())
        if (q.hint && q.lower.find(L"scout") == std::wstring::npos) return q.text;
    return L"";
}

// The tracker's suggestion names a heart the scout revealed: the nearest heart marker not started
// and not yet named is that heart (the game suggests the nearest one), remembered from then on.
static void LearnSuggestedHeart() {
    std::wstring s = SuggestedHeart();
    if (s.empty()) return;
    auto hearts = HeartPlaces();
    for (auto& h : hearts)
        if (h.title == s) return;  // known already
    Vec3 me;
    if (!MyPos(me)) return;
    const HeartPlace* best = nullptr;
    for (auto& h : hearts)
        if (h.title.empty() && !h.started && (!best || DistMeters(me, h.pos) < DistMeters(me, best->pos))) best = &h;
    if (best) RememberHeartAt(s, best->pos);
}

// Renown hearts still to do, as quest givers: the heart's character standing at its marker
// ("Warden Delilah, renown heart. Help Delilah keep the farmer's fields safe"), or the place.
static void AddHeartGivers(std::vector<ScanResult>& r) {
    std::wstring heartNow = CurrentHeartTitle(), suggested = SuggestedHeart();
    auto infos = ScanCharacterInfo();
    for (auto& h : HeartPlaces()) {
        if (HeartActive(h.pos, h.title, heartNow)) continue;  // the one you are in is an objective
        const CharInfo* npc = nullptr;
        float best = 8;
        for (auto& c : infos)
            if (!c.player && c.att != 1 && DistMeters(c.pos, h.pos) < best && fabsf(c.pos.z - h.pos.z) * 0.0254f < 6) {
                best = DistMeters(c.pos, h.pos);
                npc = &c;
            }
        std::wstring detail = h.title.empty() ? L"Renown heart. Its tasks show when you get there" : L"Renown heart: " + TrimEnd(h.title);
        if (!h.title.empty() && h.title == suggested) detail += L". The game suggests this one next";
        if (npc) {
            r.erase(std::remove_if(r.begin(), r.end(), [&](const ScanResult& x) { return x.agent == npc->agent; }), r.end());
            r.push_back({(uint64_t)npc->id, npc->name + L", renown heart", npc->pos, npc->agent, detail});
        } else {
            r.push_back({(uint64_t)h.marker, h.title.empty() ? L"Renown heart" : TrimEnd(h.title), h.pos, 0, h.title.empty() ? detail : L"Renown heart"});
        }
    }
}

static std::vector<ScanResult> ScanResults(int cat) {
    std::vector<ScanResult> r;
    if (cat == CAT_LOCATIONS) r = ScanPlaces();
    else if (cat == CAT_OBJECTS) r = ScanObjects();
    else r = ScanCharacters(cat);
    if (cat == CAT_OBJECTIVES) AddObjectiveObjectsAndPlaces(r);
    if (cat == CAT_QUEST_GIVERS) AddHeartGivers(r);
    Vec3 me;
    if (MyPos(me))
        std::sort(r.begin(), r.end(), [&](const ScanResult& a, const ScanResult& b) { return DistMeters(me, a.pos) < DistMeters(me, b.pos); });
    return r;
}

static bool g_walking;
static void StopWalk(const wchar_t* why);

static bool CategoryReady(int) { return true; }

// Every scanner list it reads, in full, in the log.
static void LogScan(const std::vector<ScanResult>& r) {
    Vec3 me{};
    MyPos(me);
    Log("SCAN %s: %zu results", Narrow(kCategoryNames[g_scanCat]).c_str(), r.size());
    for (size_t i = 0; i < r.size(); ++i)
        Log("  %zu: %s | %s | %s", i + 1, Narrow(r[i].name).c_str(), Narrow(Where(me, r[i].pos)).c_str(), Narrow(r[i].detail).c_str());
}

static void ScanCategory(int dir) {
    g_scanCat = (g_scanCat + CAT_COUNT + dir) % CAT_COUNT;
    g_scanHasPick = false;
    if (!CategoryReady(g_scanCat)) { Say(std::wstring(kCategoryNames[g_scanCat]) + L", not read yet"); return; }
    auto r = ScanResults(g_scanCat);
    Say(std::wstring(kCategoryNames[g_scanCat]) + L", " + (r.empty() ? L"none" : std::to_wstring(r.size())));
    LogScan(r);
}

static bool CurrentResult(ScanResult& out, size_t* index = nullptr, size_t* count = nullptr) {
    if (!g_scanHasPick) return false;
    auto r = ScanResults(g_scanCat);
    for (size_t i = 0; i < r.size(); ++i)
        if (r[i].key == g_scanKey) {
            out = r[i];
            if (index) *index = i;
            if (count) *count = r.size();
            return true;
        }
    return false;
}

static void SpeakResult(const ScanResult& r, size_t i, size_t n) {
    Vec3 me;
    std::wstring s = r.name;
    if (MyPos(me)) s += L", " + Where(me, r.pos);
    if (!r.detail.empty()) s += L". " + r.detail;
    // "in the list", so it is not taken for a task's count ("3 of 5")
    s += L". " + std::to_wstring(i + 1) + L" of " + std::to_wstring(n) + L" in the list";
    Say(s);
}

static void ScanStep(int dir) {
    if (!CategoryReady(g_scanCat)) { Say(std::wstring(kCategoryNames[g_scanCat]) + L", not read yet"); return; }
    auto r = ScanResults(g_scanCat);
    LogScan(r);
    if (r.empty()) { Say(std::wstring(kCategoryNames[g_scanCat]) + L", none"); g_scanHasPick = false; return; }
    size_t i = 0;
    bool found = false;
    if (g_scanHasPick)
        for (size_t k = 0; k < r.size(); ++k)
            if (r[k].key == g_scanKey) { i = k; found = true; }
    if (!found) i = dir > 0 ? 0 : r.size() - 1;
    else i = (i + r.size() + dir) % r.size();
    g_scanKey = r[i].key;
    g_scanHasPick = true;
    SpeakResult(r[i], i, r.size());
}

static void ScanRepeat() {
    ScanResult r;
    size_t i, n;
    if (!CurrentResult(r, &i, &n)) { Say(L"Nothing picked. Page Down picks the nearest"); return; }
    SpeakResult(r, i, n);
}

// ---------------------------------------------------------------- ground memory
// The game keeps no walking map on the player's side, so the mod learns one: every character in
// sight (people walking the roads, NPCs on their rounds, monsters, the player) shows where the
// ground can be walked, at what height, and which way across. A grid of 2 meter cells per map:
// land and water sightings, the land's height, the ways characters have been seen going from a
// cell to the next (links: bridges, ramps, doorways, roads all get walked), the ways the player's
// walk was blocked, and the shore cells where characters climbed out of the water. Saved per map in
// %LOCALAPPDATA%\GW2 Access\ground\.
static const float kCell = 80.0f;                       // inches: about 2 meters
static const int kDX[8] = {0, 1, 1, 1, 0, -1, -1, -1};  // N NE E SE S SW W NW (+y north, +x east)
static const int kDY[8] = {1, 1, 0, -1, -1, -1, 0, 1};
enum : uint8_t { GF_EXIT = 1 };  // characters came up out of the water here
struct GCell {
    uint16_t land, water;  // sightings (a standing character once; a moving one each time)
    float z;               // height of the land here (game z, down is +)
    uint8_t links;         // directions characters were seen going from here (one way: drops count)
    uint8_t blocked;       // directions the player's walk was stopped going from here
    uint8_t flags, pad;
};
static std::unordered_map<int64_t, GCell> g_ground;
static uint32_t g_groundMap;
static bool g_groundDirty;
static std::recursive_mutex g_groundLock;
struct GLast { Vec3 p; DWORD t; int water; };
static std::unordered_map<uintptr_t, GLast> g_groundLast;

static inline int64_t CellKey(int cx, int cy) { return ((int64_t)cx << 32) | (uint32_t)cy; }
static inline int CellOf(float v) { return (int)floorf(v / kCell); }
static inline int DirOf(int dx, int dy) {
    for (int d = 0; d < 8; ++d)
        if (kDX[d] == dx && kDY[d] == dy) return d;
    return -1;
}
static inline int DirOfHeading(float deg) { return ((int)floorf(fmodf(deg + 360.0f + 22.5f, 360.0f) / 45.0f)) & 7; }
static const GCell* FindCell(int cx, int cy) {
    auto it = g_ground.find(CellKey(cx, cy));
    return it == g_ground.end() ? nullptr : &it->second;
}
static inline bool IsLand(const GCell* c) { return c && c->land > 0; }
static inline bool IsWater(const GCell* c) { return c && c->land == 0 && c->water > 0; }

static std::wstring GroundFile(uint32_t map, bool tmp = false) {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    std::wstring dir = (n ? std::wstring(buf, n) : std::wstring(L".")) + L"\\GW2 Access\\ground";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\map" + std::to_wstring(map) + (tmp ? L".tmp" : L".bin");
}

static void SaveGround() {
    std::lock_guard<std::recursive_mutex> lk(g_groundLock);
    if (!g_groundDirty || !g_groundMap) return;
    std::wstring tmp = GroundFile(g_groundMap, true), path = GroundFile(g_groundMap);
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return;
    uint32_t head[2] = {0x31444e47, (uint32_t)g_ground.size()};  // "GND1", count
    fwrite(head, sizeof head, 1, f);
    for (auto& e : g_ground) {
        int32_t xy[2] = {(int32_t)(e.first >> 32), (int32_t)(uint32_t)e.first};
        fwrite(xy, sizeof xy, 1, f);
        fwrite(&e.second, sizeof(GCell), 1, f);
    }
    bool ok = !ferror(f);
    fclose(f);
    if (ok) MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    g_groundDirty = false;
}

static void LoadGround(uint32_t map) {
    std::lock_guard<std::recursive_mutex> lk(g_groundLock);
    SaveGround();
    g_ground.clear();
    g_groundLast.clear();
    g_groundMap = map;
    FILE* f = _wfopen(GroundFile(map).c_str(), L"rb");
    if (!f) return;
    uint32_t head[2] = {};
    if (fread(head, sizeof head, 1, f) == 1 && head[0] == 0x31444e47 && head[1] < 20000000) {
        g_ground.reserve(head[1]);
        for (uint32_t i = 0; i < head[1]; ++i) {
            int32_t xy[2];
            GCell c;
            if (fread(xy, sizeof xy, 1, f) != 1 || fread(&c, sizeof c, 1, f) != 1) break;
            g_ground[CellKey(xy[0], xy[1])] = c;
        }
    }
    fclose(f);
    Log("ground: map %u, %zu cells known", map, g_ground.size());
}

// A character went from a to b: each step from one cell into the next on the way was walked.
static void GroundLink(const Vec3& a, const Vec3& b) {
    float len = sqrtf((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
    int steps = (int)(len / (kCell * 0.25f)) + 1;
    int px = CellOf(a.x), py = CellOf(a.y);
    for (int i = 1; i <= steps; ++i) {
        float t = (float)i / steps;
        int cx = CellOf(a.x + (b.x - a.x) * t), cy = CellOf(a.y + (b.y - a.y) * t);
        if (cx == px && cy == py) continue;
        int d = DirOf(cx - px, cy - py);
        if (d >= 0) {
            GCell& from = g_ground[CellKey(px, py)];
            from.links |= (uint8_t)(1 << d);
            from.blocked &= (uint8_t)~(1 << d);
            GCell& to = g_ground[CellKey(cx, cy)];
            if (to.land == 0) { to.land = 1; to.z = a.z + (b.z - a.z) * t; }  // crossed on foot: land
        }
        px = cx;
        py = cy;
    }
}

// Every character in sight, a few times a second (the window thread).
static void GroundSample() {
    auto* mc = MumbleCtx();
    if (!mc || !mc->mapId) return;
    std::lock_guard<std::recursive_mutex> lk(g_groundLock);
    if (mc->mapId != g_groundMap) LoadGround(mc->mapId);
    uintptr_t cc = CharClient(), arr = 0;
    uint32_t n = 0;
    if (!cc || !Read(cc + ctxoff::charArray, arr) || !Read(cc + ctxoff::charCount, n) || !arr) return;
    DWORD now = GetTickCount();
    for (uint32_t i = 0; i < n && i < 20000; ++i) {
        uintptr_t ch = 0, agent = 0;
        Vec3 p;
        if (!Read(arr + i * 8ull, ch) || !ch || !Read(ch + ctxoff::charAgent, agent) || !agent || !AgentPos(agent, p)) continue;
        if (fabsf(p.x) < 1 && fabsf(p.y) < 1) continue;
        int w = CharInWater(ch);
        if (w < 0) continue;
        auto it = g_groundLast.find(agent);
        bool seen = it != g_groundLast.end();
        bool moved = seen && DistMeters(it->second.p, p) > 0.2f;
        GCell& c = g_ground[CellKey(CellOf(p.x), CellOf(p.y))];
        if (w) {
            if (c.water < 60000 && (moved || c.water == 0)) { ++c.water; g_groundDirty = true; }
        } else if (c.land < 60000 && (moved || c.land == 0)) {
            ++c.land;
            c.z = c.land == 1 ? p.z : c.z + (p.z - c.z) / (float)(c.land < 16 ? c.land : 16);
            g_groundDirty = true;
        }
        if (seen) {
            GLast& last = it->second;
            float d = DistMeters(last.p, p);
            // walked, not teleported or knocked far: a step from one cell to the next
            if (now - last.t < 1500 && d > 0.3f && d < 15.0f && fabsf(p.z - last.p.z) * 0.0254f < 8) {
                if (!(last.water && w)) GroundLink(last.p, p);
                if (last.water == 1 && w == 0) c.flags |= GF_EXIT;
                g_groundDirty = true;
            }
            last = {p, now, w};
        } else {
            g_groundLast[agent] = {p, now, w};
        }
    }
    static DWORD lastPrune, lastSave;
    if (now - lastPrune > 30000) {
        lastPrune = now;
        for (auto i = g_groundLast.begin(); i != g_groundLast.end();)
            i = now - i->second.t > 10000 ? g_groundLast.erase(i) : std::next(i);
    }
    if (now - lastSave > 60000) { lastSave = now; SaveGround(); }
}

// The player's walk was stopped going this way from here: that way, the two either side of it,
// and the same way from the cells to the left and right (walls and cliffs run wide).
// The height (up, inches) each blocked mark was made at: a mark under a bridge is not one on it.
static std::unordered_map<int64_t, float> g_markUp;

static void MarkBlocked(const Vec3& me, float facing) {
    std::lock_guard<std::recursive_mutex> lk(g_groundLock);
    int cx = CellOf(me.x), cy = CellOf(me.y), d = DirOfHeading(facing);
    auto block = [&](int x, int y, int dir) {
        g_markUp[CellKey(x, y)] = -me.z;
        GCell& c = g_ground[CellKey(x, y)];
        c.blocked |= (uint8_t)(1 << dir);
        c.links &= (uint8_t)~(1 << dir);  // the way it went before is shut now (a gate, a cliff)
    };
    block(cx, cy, d);
    block(cx, cy, (d + 1) & 7);
    block(cx, cy, (d + 7) & 7);
    int l = (d + 6) & 7, r = (d + 2) & 7;
    block(cx + kDX[l], cy + kDY[l], d);
    block(cx + kDX[r], cy + kDY[r], d);
    g_groundDirty = true;
}

// Something solid just ahead (the walk ran into it facing this way): the 2 m cells in front, out to
// `reach` cells to each side, are shut to every step into them from around, so the next route goes
// round the object instead of back into it. Each time the walk is stopped at the same spot again
// the shut area grows (a wide building).
static void MarkObstacle(const Vec3& me, float facing, int reach) {
    std::lock_guard<std::recursive_mutex> lk(g_groundLock);
    float rad = facing * 0.0174533f, fx = sinf(rad), fy = cosf(rad), sx = fy, sy = -fx;  // ahead, and to the right
    std::vector<std::pair<int, int>> cells;
    for (int side = -reach; side <= reach; ++side)
        for (int depth = 1; depth <= 2; ++depth) {
            float x = me.x + (fx * depth + sx * side) * kCell * 0.9f, y = me.y + (fy * depth + sy * side) * kCell * 0.9f;
            int cx = CellOf(x), cy = CellOf(y);
            if (cx == CellOf(me.x) && cy == CellOf(me.y)) continue;  // never the cell the player stands in
            cells.push_back({cx, cy});
        }
    for (auto& c : cells)
        for (int d = 0; d < 8; ++d) {
            int nx = c.first - kDX[d], ny = c.second - kDY[d];  // the neighbor that steps into c going d
            g_markUp[CellKey(nx, ny)] = -me.z;
            GCell& n = g_ground[CellKey(nx, ny)];
            n.blocked |= (uint8_t)(1 << d);
            n.links &= (uint8_t)~(1 << d);
        }
    g_groundDirty = true;
}

// The cost of one step from cell a to its neighbor b (direction d), in cells walked: what is known
// to be walkable the cheapest, then unknown ground, then swimming (slow, and the bank on the far
// side may be a wall); a way the walk was stopped is shut, a steep climb nobody made nearly so.
static float StepCost(const GCell* a, const GCell* b, int d) {
    float base = (d & 1) ? 1.4142f : 1.0f;
    bool linked = a && (a->links >> d & 1);
    if (a && (a->blocked >> d & 1) && !linked) return -1;
    if (linked) return base * 0.9f;
    if (!b || (b->land == 0 && b->water == 0)) {
        return base * (IsWater(a) ? 2.5f : 1.25f);  // unknown; out of the water anywhere: risky
    }
    // swimming: 5 times walking, and going in from dry land as much as 150 m of walking, so a
    // bridge walked before wins over the water (as on the walking maps)
    if (IsWater(b)) return base * 5.0f + (a && IsLand(a) ? 75.0f : 0.0f);
    float mult = 1.0f;
    if (IsLand(a)) {
        float rise = (a->z - b->z) * 0.0254f, run = (d & 1) ? 2.87f : 2.03f;  // meters
        if (rise > 0.8f * run) mult = 12.0f;        // a climb this steep: a cliff, unless walked
        else if (rise < -1.5f * run) mult = 4.0f;   // a long drop
    }
    if (IsWater(a) && !(b->flags & GF_EXIT)) mult = mult > 2.5f ? mult : 2.5f;  // a bank nobody climbed
    return base * mult;
}

// A route from one place to another over the ground memory (A*): the corners to head for, the
// last one the place itself. A place over 1 kilometer off is planned to a point 1 km along the
// way (partial) and planned again from there. Nothing known yet: straight there.
static const int kPlanMax = 500;  // cells: about 1 km
static std::vector<Vec3> PlanRoute(const Vec3& from, const Vec3& to, bool& partial, float& cost, int* waterCells = nullptr) {
    std::lock_guard<std::recursive_mutex> lk(g_groundLock);
    partial = false;
    cost = 0;
    if (waterCells) *waterCells = 0;
    int sx = CellOf(from.x), sy = CellOf(from.y);
    Vec3 goal = to;
    float dc = DistMeters(from, to) / (kCell * 0.0254f);
    if (dc > kPlanMax) {
        float k = kPlanMax / dc;
        goal = {from.x + (to.x - from.x) * k, from.y + (to.y - from.y) * k, to.z};
        partial = true;
    }
    int gx = CellOf(goal.x), gy = CellOf(goal.y);
    int span = std::max(abs(gx - sx), abs(gy - sy));
    int margin = std::max(40, span / 2);
    int x0 = std::min(sx, gx) - margin, y0 = std::min(sy, gy) - margin;
    int W = std::max(sx, gx) + margin - x0 + 1, H = std::max(sy, gy) + margin - y0 + 1;
    if (g_ground.empty() || (long long)W * H > 2000000) return {goal};
    std::vector<const GCell*> cells((size_t)W * H, nullptr);
    for (auto& e : g_ground) {
        int x = (int)(e.first >> 32) - x0, y = (int)(int32_t)(uint32_t)e.first - y0;
        if (x >= 0 && y >= 0 && x < W && y < H) cells[(size_t)y * W + x] = &e.second;
    }
    std::vector<float> g((size_t)W * H, 1e30f);
    std::vector<int32_t> parent((size_t)W * H, -1);
    std::vector<uint8_t> closed((size_t)W * H, 0);
    auto idx = [&](int x, int y) { return (size_t)(y - y0) * W + (x - x0); };
    // weighted toward the goal (unknown ground's cost): a short search across open country, at
    // the price of a route at most a little longer than the very best
    auto h = [&](int x, int y) { return 1.2f * sqrtf((float)((x - gx) * (x - gx) + (y - gy) * (y - gy))); };
    typedef std::pair<float, int32_t> QE;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> open;
    size_t s = idx(sx, sy), t = idx(gx, gy);
    g[s] = 0;
    open.push({h(sx, sy), (int32_t)s});
    int expanded = 0;
    bool found = false;
    while (!open.empty() && expanded < 250000) {
        int32_t i = open.top().second;
        open.pop();
        if (closed[i]) continue;
        closed[i] = 1;
        ++expanded;
        if ((size_t)i == t) { found = true; break; }
        int x = i % W + x0, y = i / W + y0;
        const GCell* a = cells[i];
        for (int d = 0; d < 8; ++d) {
            int nx = x + kDX[d], ny = y + kDY[d];
            if (nx < x0 || ny < y0 || nx >= x0 + W || ny >= y0 + H) continue;
            size_t j = idx(nx, ny);
            if (closed[j]) continue;
            float c = StepCost(a, cells[j], d);
            if (c < 0) continue;
            if (g[i] + c < g[j]) {
                g[j] = g[i] + c;
                parent[j] = i;
                open.push({g[j] + h(nx, ny), (int32_t)j});
            }
        }
    }
    if (!found) {
        Log("ground: no route found (%d cells looked at)", expanded);
        return {goal};
    }
    cost = g[t];
    std::vector<size_t> path;
    for (int32_t i = (int32_t)t; i >= 0; i = parent[i]) path.push_back((size_t)i);
    std::reverse(path.begin(), path.end());
    if (waterCells)
        for (size_t i : path) *waterCells += IsWater(cells[i]) ? 1 : 0;

    // Straightened: a run of cells becomes one straight leg wherever going straight costs no more.
    auto cx_ = [&](size_t i) { return (int)(i % W) + x0; };
    auto cy_ = [&](size_t i) { return (int)(i / W) + y0; };
    auto lineCost = [&](size_t a, size_t b) -> float {
        int ax = cx_(a), ay = cy_(a), bx = cx_(b), by = cy_(b);
        int steps = (int)(sqrtf((float)((bx - ax) * (bx - ax) + (by - ay) * (by - ay))) * 4) + 1;
        float sum = 0;
        int px = ax, py = ay;
        for (int k = 1; k <= steps; ++k) {
            float tt = (float)k / steps;
            int qx = (int)floorf(ax + 0.5f + (bx - ax) * tt), qy = (int)floorf(ay + 0.5f + (by - ay) * tt);
            if (qx == px && qy == py) continue;
            int d = DirOf(qx - px, qy - py);
            if (d < 0) return -1;
            float c = StepCost(cells[idx(px, py)], cells[idx(qx, qy)], d);
            if (c < 0) return -1;
            sum += c;
            px = qx;
            py = qy;
        }
        return sum;
    };
    std::vector<Vec3> out;
    size_t at = 0;
    while (at + 1 < path.size()) {
        size_t best = at + 1;
        for (size_t j = at + 2; j < path.size(); ++j) {
            float lc = lineCost(path[at], path[j]);
            if (lc < 0 || lc > (g[path[j]] - g[path[at]]) * 1.02f + 0.05f) break;
            best = j;
        }
        at = best;
        const GCell* c = cells[path[at]];
        out.push_back({(cx_(path[at]) + 0.5f) * kCell, (cy_(path[at]) + 0.5f) * kCell, IsLand(c) ? c->z : to.z});
    }
    if (out.empty()) out.push_back(goal);
    else out.back() = goal;  // the place itself, not its cell's middle
    return out;
}

// Ctrl+End's way out of the water: the nearest shore cell where characters were seen climbing out.
static bool NearestExit(const Vec3& me, Vec3& out) {
    std::lock_guard<std::recursive_mutex> lk(g_groundLock);
    float best = 150.0f;  // meters
    bool found = false;
    for (auto& e : g_ground) {
        if (!(e.second.flags & GF_EXIT)) continue;
        Vec3 p{((int)(e.first >> 32) + 0.5f) * kCell, ((int)(int32_t)(uint32_t)e.first + 0.5f) * kCell, e.second.z};
        float d = DistMeters(me, p);
        if (d < best) { best = d; out = p; found = true; }
    }
    return found;
}

// ---------------------------------------------------------------- walking maps (navbuild)
// tools\navbuild makes a walking map of every map file in Gw2.dat (terrain, the physics
// collision of every building, rock, bridge and wall, invisible walls, water) into
// %LOCALAPPDATA%\GW2 Access\navmaps. Which one is the map the player is on is found by where
// characters stand: the one whose floors are under their feet (kept in ids.txt). Finding it and
// every route run on a worker thread; the walk keeps going meanwhile.
// The walking maps: in the game's folder (GW2 Access\navmaps next to the mod's version.dll) if they
// are there, otherwise in %LOCALAPPDATA%\GW2 Access\navmaps (where buildmaps.ps1 puts them).
static std::wstring NavDir() {
    static std::wstring found;
    if (!found.empty()) return found;
    wchar_t p[MAX_PATH] = {};
    GetModuleFileNameW(g_self, p, MAX_PATH);
    std::wstring d(p);
    size_t slash = d.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        d = d.substr(0, slash) + L"\\GW2 Access\\navmaps";
        DWORD a = GetFileAttributesW(d.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return found = d;
    }
    return DataDir() + L"\\navmaps";
}

struct NavJob {
    int kind;  // 0 find the map, 1 a route, 2 the nearest land
    uint32_t mapId, seq;
    std::vector<NavPoint> samples;
    NavPoint from, to;
    std::unordered_map<int64_t, uint8_t> blocked;  // the ground memory's blocked ways (2 m cells)
    std::unordered_map<int64_t, float> blockedUp;  // the height (up, inches) each was marked at
    std::vector<NavPoint> openers;                 // gates and doors the game shows: passable for the route
    std::vector<NavPoint> enemies;                 // enemies in sight: kept away from where there is room
};
struct NavOut {
    int kind;
    uint32_t seq;
    bool ok, partial;
    std::vector<NavPoint> pts;
    std::vector<NavPoint> path;  // the route's every node with its height (a route)
    std::string why;
    float length;
    int swim, drops;
    size_t expanded;
    DWORD ms;
};
static std::mutex g_navMx;
static std::condition_variable g_navCv;
static std::deque<NavJob> g_navJobs;
static std::deque<NavOut> g_navOuts;
static NavMap* g_nav;                     // the worker's
static std::atomic<uint32_t> g_navMap{0};  // the map id g_nav is for
static std::atomic<int> g_navState{0};     // 0 not looked for, 1 looking, 2 ready, 3 none found
static DWORD g_navFailTick;
static uint32_t g_navSeq;

static bool NavReady() {
    auto* mc = MumbleCtx();
    return mc && g_navState == 2 && g_navMap == mc->mapId;
}

static std::map<uint32_t, uint32_t> LoadNavIds() {
    std::map<uint32_t, uint32_t> ids;
    FILE* f = _wfopen((NavDir() + L"\\ids.txt").c_str(), L"r");
    if (!f) return ids;
    unsigned a, b;
    while (fscanf(f, "%u %u", &a, &b) == 2) ids[a] = b;
    fclose(f);
    return ids;
}

static void SaveNavId(uint32_t mapId, uint32_t base) {
    auto ids = LoadNavIds();
    ids[mapId] = base;
    FILE* f = _wfopen((NavDir() + L"\\ids.txt").c_str(), L"w");
    if (!f) return;
    for (auto& e : ids) fprintf(f, "%u %u\n", e.first, e.second);
    fclose(f);
}

// How many of the samples stand on a floor of this map (within 2 m).
static int NavScore(const NavMap& nm, const std::vector<NavPoint>& samples) {
    int on = 0;
    for (auto& s : samples) on += nm.NearestNode(s.x, s.y, s.up, 2, 80) >= 0;
    return on;
}

// The samples are the player's own positions on this map (other characters' positions are read
// another way and do not always match the map files). Found from a few positions only, the choice
// is used but not kept in ids.txt, and is checked again once the player has walked a while.
static bool g_navProvisional;
static const size_t kNavSure = 8;  // positions needed before a choice is kept

static void SetNav(NavMap* nm, uint32_t mapId) {
    if (g_nav != nm) delete g_nav;
    g_nav = nm;
    g_navMap = mapId;
    g_navState = nm ? 2 : 3;
}

static void NavFind(const NavJob& j) {
    DWORD t0 = GetTickCount();
    std::wstring dir = NavDir();
    bool sure = j.samples.size() >= kNavSure;
    Log("nav: looking for map %u's walking map from %zu of your positions (first %.1f, %.1f, height %.1f m)", j.mapId, j.samples.size(),
        j.samples.empty() ? 0.0f : j.samples[0].x * 0.0254f, j.samples.empty() ? 0.0f : j.samples[0].y * 0.0254f,
        j.samples.empty() ? 0.0f : j.samples[0].up * 0.0254f);
    auto ids = LoadNavIds();
    auto it = ids.find(j.mapId);
    if (it != ids.end()) {
        if (g_nav && g_navMap == j.mapId && g_nav->hd.baseId == it->second) { g_navState = 2; return; }
        NavMap* nm = new NavMap;
        bool loaded = nm->Load((dir + L"\\" + std::to_wstring(it->second) + L".nav").c_str());
        int sc = loaded ? NavScore(*nm, j.samples) : 0;
        if (loaded && sc * 2 >= (int)j.samples.size()) {
            g_navProvisional = false;
            SetNav(nm, j.mapId);
            Log("nav: map %u is walking map %u (known), %u floor spots, loaded in %lu ms", j.mapId, it->second, nm->hd.nodes, GetTickCount() - t0);
            return;
        }
        if (!loaded) Log("nav: walking map %u (known for map %u) did not load: %s, error %lu", it->second, j.mapId, NavMap::lastFail, NavMap::lastError);
        else Log("nav: walking map %u (known for map %u): only %d of %zu positions on its floors; looking again", it->second, j.mapId, sc, j.samples.size());
        delete nm;
    }
    // every walking map whose rectangle holds the samples, scored by how many stand on its floors
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.nav").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) Log("nav: cannot list %s: error %lu", Narrow(dir).c_str(), GetLastError());
    NavMap* best = nullptr;
    int bestScore = 0, tried = 0, files = 0, bad = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring path = dir + L"\\" + fd.cFileName;
            NavHeader hd;
            if (!NavMap::ReadHeader(path.c_str(), hd)) {
                if (!bad++) Log("nav: cannot read %s: %s, error %lu", Narrow(path).c_str(), NavMap::lastFail, NavMap::lastError);
                continue;
            }
            ++files;
            int inside = 0;
            for (auto& s : j.samples) inside += s.x >= hd.rect[0] && s.x <= hd.rect[2] && s.y >= hd.rect[1] && s.y <= hd.rect[3];
            if (inside * 10 < (int)j.samples.size() * 9) continue;
            NavMap* nm = new NavMap;
            ++tried;
            if (!nm->Load(path.c_str())) {
                Log("nav: cannot load %s: %s, error %lu", Narrow(path).c_str(), NavMap::lastFail, NavMap::lastError);
                delete nm;
                continue;
            }
            // Several map files can fit: other zones the same size, and a zone's story instances and
            // old versions (the same ground, other buildings). Heights rule out other zones; within
            // 5% of the best score it is the lowest file id, the zone's own map (instances and later
            // copies come after it), not whichever file the folder lists first.
            int sc = NavScore(*nm, j.samples);
            int margin = (int)j.samples.size() / 20;
            if (!best || sc > bestScore + margin || (sc >= bestScore - margin && nm->hd.baseId < best->hd.baseId)) {
                delete best;
                best = nm;
                bestScore = sc;
            } else {
                delete nm;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (best && bestScore * 10 >= (int)j.samples.size() * 7) {
        uint32_t base = best->hd.baseId;
        bool same = g_nav && g_navMap == j.mapId && g_nav->hd.baseId == base;
        g_navProvisional = !sure;
        if (same) { delete best; g_navState = 2; } else SetNav(best, j.mapId);
        if (sure) SaveNavId(j.mapId, base);
        Log("nav: map %u is walking map %u (%d of %zu positions on its floors, %d of %d maps fit its size, %lu ms)%s", j.mapId, base, bestScore,
            j.samples.size(), tried, files, GetTickCount() - t0, sure ? "" : "; checked again after more walking");
        return;
    }
    delete best;
    if (!(g_nav && g_navMap == j.mapId)) SetNav(nullptr, j.mapId);  // a recheck that finds nothing keeps the one in use
    Log("nav: no walking map fits map %u (best %d of %zu positions, %d of %d maps fit its size, %d unreadable, folder %s)", j.mapId, bestScore,
        j.samples.size(), tried, files, bad, Narrow(dir).c_str());
}

static DWORD WINAPI NavWorker(void*) {
    for (;;) {
        NavJob j;
        {
            std::unique_lock<std::mutex> lk(g_navMx);
            g_navCv.wait(lk, [] { return !g_navJobs.empty(); });
            j = std::move(g_navJobs.front());
            g_navJobs.pop_front();
        }
        if (j.kind == 0) { NavFind(j); continue; }
        NavOut o{j.kind, j.seq, false, false, {}, {}, "", 0, 0, 0, 0, 0};
        DWORD t0 = GetTickCount();
        if (!g_nav || g_navMap != j.mapId) {
            o.why = "no walking map";
        } else if (j.kind == 1) {
            // the ground memory's blocked ways cost 60 times as much (the walking map may be right
            // and the block passing, a crowd, a creature); the straightened route keeps off them too
            std::function<float(uint32_t, int)> extra;
            if (!j.blocked.empty() || !j.enemies.empty())
                extra = [&](uint32_t node, int d) -> float {
                    NavPoint p;
                    g_nav->Center(node, p);
                    // near an enemy (8 m, about its height): three times the cost, so the route goes
                    // round a camp when there is a way round (an enemy's ground stays open)
                    float k = 1.0f;
                    for (auto& e : j.enemies) {
                        float dx = p.x - e.x, dy = p.y - e.y;
                        if (dx * dx + dy * dy < 315.0f * 315.0f && fabsf(p.up - e.up) < 200.0f) { k = 3.0f; break; }
                    }
                    int64_t key = CellKey(CellOf(p.x), CellOf(p.y));
                    auto b = j.blocked.find(key);
                    if (b == j.blocked.end() || !(b->second >> d & 1)) return k;
                    // a mark on another level (under a bridge, on a balcony above) is not this one's
                    auto u = j.blockedUp.find(key);
                    if (u != j.blockedUp.end() && fabsf(u->second - p.up) > 120.0f) return 1.0f;
                    return 60.0f;
                };
            std::vector<NavMap::CutLink> opened;
            g_nav->OpenNear(j.openers, 4.0f / 0.0254f, opened);  // a gate's piece of fence: open for this route
            o.ok = g_nav->Route(j.from, j.to, o.pts, o.partial, o.why, &extra);
            g_nav->CloseAgain(opened);
            o.path = g_nav->lastPath;
            o.length = g_nav->lastLength;
            o.swim = g_nav->lastSwim;
            o.drops = g_nav->lastDrops;
            o.expanded = g_nav->lastExpanded;
        } else {
            NavPoint p;
            o.ok = g_nav->NearestLand(j.from, p);
            if (o.ok) o.pts.push_back(p);
            else o.why = "no land reachable";
        }
        o.ms = GetTickCount() - t0;
        std::lock_guard<std::mutex> lk(g_navMx);
        g_navOuts.push_back(std::move(o));
    }
}

static void NavPost(NavJob&& j) {
    static bool started;
    if (!started) {
        started = true;
        CloseHandle(CreateThread(nullptr, 0, NavWorker, nullptr, 0, nullptr));
    }
    std::lock_guard<std::mutex> lk(g_navMx);
    if (j.kind == 1)  // a newer route replaces one still waiting
        for (auto i = g_navJobs.begin(); i != g_navJobs.end();) i = i->kind == 1 ? g_navJobs.erase(i) : std::next(i);
    g_navJobs.push_back(std::move(j));
    g_navCv.notify_one();
}

static bool NavTake(int kind, uint32_t seq, NavOut& out) {
    std::lock_guard<std::mutex> lk(g_navMx);
    for (auto i = g_navOuts.begin(); i != g_navOuts.end(); ++i)
        if (i->kind == kind && i->seq == seq) {
            out = std::move(*i);
            g_navOuts.erase(i);
            return true;
        }
    while (g_navOuts.size() > 8) g_navOuts.pop_front();
    return false;
}

static NavPoint ToNav(const Vec3& v) { return {v.x, v.y, -v.z, 0}; }
static Vec3 FromNav(const NavPoint& p) { return {p.x, p.y, -p.up}; }

// Once a second (WorldWatch): a new map is looked up by the characters standing on it.
static void NavWatch() {
    auto* mc = MumbleCtx();
    if (!mc || !mc->mapId) return;
    static uint32_t lastMap;
    static std::vector<NavPoint> hist;  // where the player has stood on this map, dry, 3 m apart
    static bool rechecked;
    if (mc->mapId != lastMap) { lastMap = mc->mapId; g_navState = 0; hist.clear(); rechecked = false; }
    Vec3 me;
    if (MyPos(me) && !(fabsf(me.x) < 1 && fabsf(me.y) < 1) && CharInWater(MyCharacter()) != 1) {
        NavPoint p = ToNav(me);
        float dx = hist.empty() ? 1e9f : p.x - hist.back().x, dy = hist.empty() ? 0 : p.y - hist.back().y;
        if (dx * dx + dy * dy > 118.0f * 118.0f) {
            hist.push_back(p);
            if (hist.size() > 40) hist.erase(hist.begin());
        }
    }
    int st = g_navState;
    if (st == 1 || hist.empty()) return;
    if (st == 2 && g_navMap == mc->mapId) {
        // found from a few positions: once more after some walking, and kept then
        if (!g_navProvisional || rechecked || hist.size() < 12) return;
        rechecked = true;
    } else {
        if (st == 3 && g_navMap == mc->mapId && GetTickCount() - g_navFailTick < 30000) return;
        g_navState = 1;
    }
    g_navFailTick = GetTickCount();
    NavJob j{0, mc->mapId, 0, hist, {}, {}, {}};
    NavPost(std::move(j));
}

// ---------------------------------------------------------------- turning and walking
// The camera turns with the mouse while the right button is held (the game's own mouse look); the
// character faces the camera while moving that way. Every step is checked against the camera
// direction MumbleLink reports, so it works whatever the mouse speed setting is.

static void SendMouse(DWORD flags, LONG dx = 0, LONG dy = 0) {
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = flags;
    in.mi.dx = dx;
    in.mi.dy = dy;
    SendInput(1, &in, sizeof in);
}

static void SendKeyScan(WORD vk, bool down) {
    INPUT in = {};
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (down ? 0 : KEYEVENTF_KEYUP);
    SendInput(1, &in, sizeof in);
}

static bool g_turning, g_rightHeld, g_forwardHeld;
static DWORD g_turnStart, g_walkCheckTick;
static float g_pxPerDeg = 4.0f, g_lastHeading, g_lastMove;
static Vec3 g_walkTarget, g_walkCheckPos;
static uintptr_t g_walkAgent;
static std::wstring g_walkName;

static void HoldRight(bool on) {
    if (on == g_rightHeld) return;
    if (on) {
        // somewhere over the world, not over the interface: above the screen's middle
        RECT c;
        GetClientRect(g_hwnd, &c);
        POINT p{c.right / 2, c.bottom / 3};
        ClientToScreen(g_hwnd, &p);
        SetCursorPos(p.x, p.y);
        Sleep(20);
        SendMouse(MOUSEEVENTF_RIGHTDOWN);
    } else {
        SendMouse(MOUSEEVENTF_RIGHTUP);
    }
    g_rightHeld = on;
}

static void HoldForward(bool on) {
    if (on == g_forwardHeld) return;
    SendKeyScan('W', on);
    g_forwardHeld = on;
}

// One steering step toward a heading: returns the remaining error in degrees.
static float SteerToward(float target) {
    float cam;
    if (!CameraHeading(cam)) return 999;
    float err = AngleDiff(cam, target);
    // learn how far the camera turned for the last move
    if (fabsf(g_lastMove) > 2) {
        float turned = AngleDiff(g_lastHeading, cam);
        if (fabsf(turned) > 0.5f && (turned > 0) == (g_lastMove > 0)) {
            float k = fabsf(g_lastMove / turned);
            if (k > 0.2f && k < 100) g_pxPerDeg = g_pxPerDeg * 0.5f + k * 0.5f;
        }
    }
    float move = err * g_pxPerDeg;
    if (move > 400) move = 400;
    if (move < -400) move = -400;
    g_lastHeading = cam;
    g_lastMove = fabsf(err) > 1.5f ? move : 0;
    if (g_lastMove != 0) SendMouse(MOUSEEVENTF_MOVE, (LONG)move);
    return err;
}

// Tilting the camera up or down (the camera's pitch from MumbleLink, 0 level): while swimming the
// character goes where the camera points, so the walk keeps it tilted a little up to stay at the
// surface and swim up onto the bank. Which way the mouse tilts it is learned from the first moves.
static float g_pitchSign = 1, g_lastPitch = 999, g_lastPitchErr;
static bool g_pitchMoved;
static void SteerPitch(float wantDeg) {
    if (!g_mumble) return;
    float fy = g_mumble->cameraFront[1];
    fy = fy > 1 ? 1 : fy < -1 ? -1 : fy;
    float pitch = asinf(fy) * 57.29578f, err = wantDeg - pitch;
    if (g_pitchMoved && g_lastPitch < 900) {
        float moved = pitch - g_lastPitch;
        if (fabsf(moved) > 0.5f && (moved > 0) != (g_lastPitchErr > 0)) g_pitchSign = -g_pitchSign;  // it went the other way
    }
    g_lastPitch = pitch;
    g_lastPitchErr = err;
    g_pitchMoved = false;
    if (fabsf(err) < 4) return;
    float move = -err * g_pxPerDeg * g_pitchSign * 0.5f;
    move = move > 150 ? 150 : move < -150 ? -150 : move;
    SendMouse(MOUSEEVENTF_MOVE, 0, (LONG)move);
    g_pitchMoved = true;
}

// Turning and walking run on their own 50 ms timer on the window thread (precise steering, no
// overshoot at the end).
static const UINT_PTR kWalkTimer = 0x4744;
static void StartMoveTimer() { SetTimer(g_hwnd, kWalkTimer, 50, nullptr); }
static void StopMoveTimer() { KillTimer(g_hwnd, kWalkTimer); }

static bool g_backHeld;
static void HoldBack(bool on) {
    if (on == g_backHeld) return;
    SendKeyScan('S', on);
    g_backHeld = on;
}

static void TapJump() {
    SendKeyScan(VK_SPACE, true);
    Sleep(40);
    SendKeyScan(VK_SPACE, false);
}

static void TurnTo(const ScanResult& r) {
    g_walkTarget = r.pos;
    g_walkAgent = r.agent;
    g_walkName = r.name;
    g_turning = true;
    g_moving = true;
    g_turnStart = GetTickCount();
    g_lastMove = 0;
    HoldRight(true);
    StartMoveTimer();
}

static void StartTurn() {
    if (g_walking) { Say(L"Walking to " + g_walkName + L". Control Home stops"); return; }
    ScanResult r;
    if (!CurrentResult(r)) { Say(L"Nothing picked. Page Down picks the nearest"); return; }
    Vec3 me;
    if (!MyPos(me)) return;
    TurnTo(r);
    Say(L"Turning to " + r.name);
}

// How far along an objective's task is, from what is said with it: the tracker's count ("3 of 5")
// or the quest's percent ("86 percent"); "" when neither.
static std::wstring ProgressOf(const std::wstring& detail) {
    std::wstring c = CountIn(detail);
    if (!c.empty()) return c;
    size_t p = detail.find(L" percent");
    if (p == std::wstring::npos) return L"";
    size_t s = p;
    while (s > 0 && iswdigit(detail[s - 1])) --s;
    return s < p ? detail.substr(s, p - s) + L" percent" : L"";
}

// Shift+Home: turn to the nearest objective you can act on (a character, enemy or object, not a
// place) and say it with how far along its task is, and whether that changed since you last asked
// ("Defeat centaurs, now 3 of 5, was 2 of 5"). It becomes the scanner's pick: Control Home walks there.
static void TurnToObjective() {
    if (g_walking) { Say(L"Walking to " + g_walkName + L". Control Home stops"); return; }
    Vec3 me;
    if (!MyPos(me)) return;
    auto r = ScanResults(CAT_OBJECTIVES);  // nearest first
    const ScanResult* pick = nullptr;
    for (auto& x : r)
        if (x.agent) { pick = &x; break; }
    if (!pick && !r.empty()) pick = &r[0];
    if (!pick) { Say(L"No objectives here"); return; }
    g_scanCat = CAT_OBJECTIVES;
    g_scanKey = pick->key;
    g_scanHasPick = true;
    TurnTo(*pick);
    static std::unordered_map<std::wstring, std::wstring> said;  // task (without numbers): progress said
    std::wstring s = L"Turning to " + pick->name + L", " + Where(me, pick->pos);
    std::wstring prog = ProgressOf(pick->detail), key;
    for (wchar_t ch : pick->detail)
        if (!iswdigit(ch)) key += ch;
    if (!pick->detail.empty()) s += L". " + pick->detail;
    if (!prog.empty()) {
        auto it = said.find(key);
        if (it == said.end()) s += L". Progress " + prog;
        else if (it->second != prog) s += L". Updated: now " + prog + L", was " + it->second;
        else s += L". No change, still " + prog;
        said[key] = prog;
    }
    Log("turn to objective: %s", Narrow(s).c_str());
    Say(s);
}

// Getting around something in the way. Each time the walk stops making progress the next way is
// tried; real progress toward the target starts the list again, and the side that worked last
// is tried first next time. Strafing (A / D, the game's own keys) slides along the obstacle while
// the camera keeps facing the target, so the walk goes on straight toward it once past.
struct Recovery { bool jump; int strafe; float detour; DWORD backMs, ms; };
static const Recovery kRecoveries[] = {
    {true, 0, 0, 0, 600},        // jump over it
    {false, -1, 0, 0, 1200},     // slide along it to one side
    {false, 1, 0, 0, 2400},      // and the other side (back past the start)
    {true, -1, 0, 0, 1500},      // jumping while sliding (ledges, roots)
    {true, 1, 0, 0, 1500},
    {false, -1, 60, 600, 2000},  // back off, then go round wider
    {false, 1, -60, 600, 2000},
    {false, 0, 100, 1000, 2500}, // back off further, then well round
    {false, 0, -100, 1000, 2500},
};
static const int kRecoveryCount = (int)(sizeof kRecoveries / sizeof kRecoveries[0]);
static int g_attempt, g_strafe, g_preferSide = -1;
static int g_followSide, g_sidesTried;  // following an obstacle: -1 left, 1 right, 0 not
static DWORD g_followStart;
static bool g_jumpedHere;
static float g_detour, g_lastDetour, g_bestDist, g_arriveAt, g_arriveUp = 1.2f;
static DWORD g_detourUntil, g_backUntil, g_walkStart, g_lastReport, g_bestTick;
static bool g_strafeHeld[2];

static void HoldStrafe(int dir) {  // -1 left (A), 1 right (D), 0 none
    for (int i = 0; i < 2; ++i) {
        bool want = (dir == (i == 0 ? -1 : 1));
        if (want != g_strafeHeld[i]) { SendKeyScan(i == 0 ? 'A' : 'D', want); g_strafeHeld[i] = want; }
    }
}

static bool g_toLand;        // walking out of the water: done as soon as the character is out
static Vec3 g_lastLand;      // where the player last stood out of the water
static bool g_lastLandValid;
static uint32_t g_lastLandMap;
static DWORD g_spaceTick;

static void StartWalkTo(const ScanResult& r);
static uint32_t g_landSeq;

// The walking map's nearest way out of the water has come: walk there.
static void NavLandPoll() {
    if (!g_landSeq) return;
    NavOut o;
    if (!NavTake(2, g_landSeq, o)) return;
    g_landSeq = 0;
    if (!o.ok || o.pts.empty()) { Say(L"No way out of the water found here"); return; }
    ScanResult target{0, L"the nearest bank you can climb", FromNav(o.pts[0]), 0, L""};
    StartWalkTo(target);
    g_toLand = true;
    g_spaceTick = 0;
}

// Ctrl+End: out of the water. Back to where you last stood on land, else to the nearest character
// standing out of the water, swimming up now and then (Space) on the way; stops once on land.
static void StartToLand() {
    if (g_walking) { StopWalk(L"Stopped"); return; }
    uintptr_t me = MyCharacter();
    if (CharInWater(me) != 1) { Say(L"You are not in the water"); return; }
    Vec3 pos;
    if (!MyPos(pos)) return;
    auto* mc = MumbleCtx();
    if (NavReady()) {
        // the walking map knows the banks: the nearest dry ground that can be reached
        NavJob j{2, g_navMap, ++g_navSeq, {}, ToNav(pos), {}, {}};
        g_landSeq = j.seq;
        NavPost(std::move(j));
        Say(L"Finding the nearest way out");
        return;
    }
    ScanResult target{0, L"land", {}, 0, L""};
    bool found = false;
    Vec3 exitAt;
    if (NearestExit(pos, exitAt)) {
        // where characters have been seen climbing out: a bank that can be climbed
        target.pos = exitAt;
        target.name = L"the nearest place others climbed out";
        found = true;
    } else if (g_lastLandValid && mc && mc->mapId == g_lastLandMap && DistMeters(pos, g_lastLand) < 400) {
        target.pos = g_lastLand;
        target.name = L"where you left the land";
        found = true;
    } else {
        // the nearest character that is not in the water stands on land
        uintptr_t cc = CharClient(), arr = 0, mine = MyAgent();
        uint32_t n = 0;
        float best = 1e9f;
        if (cc && Read(cc + ctxoff::charArray, arr) && Read(cc + ctxoff::charCount, n))
            for (uint32_t i = 0; i < n && i < 200000; ++i) {
                uintptr_t ch = 0, agent = 0;
                Vec3 p;
                if (!Read(arr + i * 8, ch) || !ch || !Read(ch + ctxoff::charAgent, agent) || agent == mine || !AgentPos(agent, p)) continue;
                if (CharInWater(ch) != 0) continue;
                float d = DistMeters(pos, p);
                if (d < best) { best = d; target.pos = p; target.name = L"land, near " + AgentName(agent); found = true; }
            }
    }
    if (!found) { Say(L"No land found nearby"); return; }
    StartWalkTo(target);
    g_toLand = true;
    g_spaceTick = 0;
}

static void StartWalk() {
    if (g_walking) { StopWalk(L"Stopped"); return; }  // Ctrl+Home again stops
    ScanResult r;
    if (!CurrentResult(r)) { Say(L"Nothing picked. Page Down picks the nearest"); return; }
    StartWalkTo(r);
}

// The planned route being walked (see PlanRoute): corners, the next one at g_routeAt.
static std::vector<Vec3> g_route;
static size_t g_routeAt;
static bool g_routePartial;
static Vec3 g_planGoal, g_routeStart;
static DWORD g_planTick, g_progTick, g_waterReplanAt;
static float g_progLeft;
static int g_blocks, g_lastWaterWalk = -1, g_bankTries;
static int g_blocksHere;  // times stopped at g_blockPos (within 4 m)
static Vec3 g_blockPos;
// every spot this walk was stopped at, and how often: coming back to one counts on from where it was
struct StuckSpot { Vec3 pos; int count; };
static std::vector<StuckSpot> g_stuck;

static float RouteLeft(const Vec3& me) {
    if (g_route.empty()) return DistMeters(me, g_walkTarget);
    float d = DistMeters(me, g_route[g_routeAt]);
    for (size_t k = g_routeAt + 1; k < g_route.size(); ++k) d += DistMeters(g_route[k - 1], g_route[k]);
    return d;
}

static uint32_t g_routeSeq;     // the route asked of the walking map, waited for
// The walking map route's every node with its floor's height (about a meter apart): where the
// walk should be, and how high, all along it. Empty for a route from the ground memory.
static std::vector<Vec3> g_routePath;
// Which route corners are landings of a jump (the walk presses Space at the corner before), and
// a count of routes taken, so each jump is made once.
static std::vector<bool> g_routeJump;
static uint32_t g_routeVersion;
static bool g_routeWaiting, g_routeFromNav, g_routeTold;
static float g_navLength;
static int g_navSwim, g_navDrops;

static int Replan(const Vec3& me, const char* why) {  // the water cells on the new route
    if (NavReady()) {
        // the walking map's route, worked out on the worker thread; until it comes the walk goes
        // on as it was (or straight at it)
        NavJob j{1, g_navMap, ++g_navSeq, {}, ToNav(me), ToNav(g_walkTarget), {}};
        {
            std::lock_guard<std::recursive_mutex> lk(g_groundLock);
            for (auto& e : g_ground)
                if (e.second.blocked) j.blocked[e.first] = e.second.blocked;
            j.blockedUp = g_markUp;
        }
        {  // gates and doors in sight: the route may go through them (the walk opens them with F)
            for (auto& ob : WorldObjects())
                if (IsOpener(ob.name) && DistMeters(me, ob.pos) < 150.0f) j.openers.push_back(ToNav(ob.pos));
        }
        {  // enemies in sight: the route keeps 8 m off them where it can (not the one walked to)
            auto players = PlayerCharacters();
            uintptr_t cc = CharClient(), arr = 0, mine = MyAgent();
            uint32_t n = 0;
            if (cc && Read(cc + ctxoff::charArray, arr) && Read(cc + ctxoff::charCount, n))
                for (uint32_t i = 0; i < n && i < 200000; ++i) {
                    uintptr_t ch = 0, agent = 0;
                    Vec3 p;
                    if (!Read(arr + i * 8, ch) || !ch || players.count(ch) || !Read(ch + ctxoff::charAgent, agent) || !agent || agent == mine ||
                        agent == g_walkAgent || !AgentPos(agent, p) || DistMeters(me, p) > 250.0f)
                        continue;
                    if (AttitudeToward(agent) == 1 && DistMeters(p, g_walkTarget) > 10.0f) j.enemies.push_back(ToNav(p));
                }
        }
        g_routeSeq = j.seq;
        g_routeWaiting = true;
        NavPost(std::move(j));
        if (g_route.empty()) { g_route = {g_walkTarget}; g_routeAt = 0; g_routeStart = me; g_routePartial = false; }
        g_planGoal = g_walkTarget;
        g_planTick = GetTickCount();
        Log("walk: asked the walking map for a route (%s)", why);
        return 0;
    }
    g_routeFromNav = false;
    float cost = 0;
    bool partial = false;
    int water = 0;
    DWORD t0 = GetTickCount();
    g_route = PlanRoute(me, g_walkTarget, partial, cost, &water);
    g_routePath.clear();
    g_routeJump.clear();
    g_routePartial = partial;
    g_routeAt = 0;
    g_planGoal = g_walkTarget;
    g_routeStart = me;
    g_planTick = g_progTick = GetTickCount();
    g_progLeft = RouteLeft(me);
    g_bestDist = g_progLeft;  // progress from here on the new route (the give-up clock runs on)
    Log("walk: planning took %lu ms", g_planTick - t0);
    std::string legs;
    for (size_t i = 0; i < g_route.size() && i < 12; ++i) {
        char b[48];
        snprintf(b, sizeof b, " %.0f,%.0f", g_route[i].x * 0.0254f, g_route[i].y * 0.0254f);
        legs += b;
    }
    Log("walk: route (%s): %zu legs, %.0f m, cost %.0f, %d water cells%s, corners%s", why, g_route.size(), g_progLeft, cost, water,
        partial ? ", part way" : "", legs.c_str());
    return water;
}

// A route from the walking map has come: walk it from here. The first one of a walk says what
// kind of way it is.
static void NavApply(const Vec3& me) {
    if (!g_routeWaiting) return;
    NavOut o;
    if (!NavTake(1, g_routeSeq, o)) return;
    g_routeWaiting = false;
    if (!o.ok) {
        Log("walk: the walking map has no route (%s); using the ground memory", o.why.c_str());
        float cost;
        bool partial;
        g_route = PlanRoute(me, g_walkTarget, partial, cost);
        g_routePartial = partial;
        g_routeFromNav = false;
        g_routePath.clear();
        g_routeJump.clear();
    } else {
        g_route.clear();
        for (auto& p : o.pts) g_route.push_back(FromNav(p));
        g_routePath.clear();
        for (auto& p : o.path) g_routePath.push_back(FromNav(p));
        g_routeJump.clear();
        for (auto& p : o.pts) g_routeJump.push_back((p.flags & NF_JUMP) != 0);
        ++g_routeVersion;
        g_routePartial = o.partial;
        g_routeFromNav = true;
        g_navLength = o.length * 0.0254f;
        g_navSwim = o.swim;
        g_navDrops = o.drops;
    }
    g_routeAt = 0;
    g_routeStart = me;
    g_progTick = GetTickCount();
    g_progLeft = RouteLeft(me);
    g_bestDist = g_progLeft;
    g_detour = 0;  // a fresh route: no more heading off to the side
    // The only way the map knows still goes through a spot the walk has been stopped at four times
    // or more (a gate that would not open, something the map does not have): no use going back.
    for (auto& s : g_stuck) {
        if (s.count < 4) continue;
        Vec3 a = me;
        for (auto& b : g_route) {
            float vx = b.x - a.x, vy = b.y - a.y, l2 = vx * vx + vy * vy;
            float tt = l2 > 1 ? ((s.pos.x - a.x) * vx + (s.pos.y - a.y) * vy) / l2 : 0;
            tt = tt < 0 ? 0 : tt > 1 ? 1 : tt;
            Vec3 q{a.x + vx * tt, a.y + vy * tt, 0};
            if (DistMeters(q, s.pos) < 2.5f && DistMeters(me, s.pos) > 1.0f) {
                Log("walk: the new route goes back through %.1f,%.1f, stopped there %d times", s.pos.x * 0.0254f, s.pos.y * 0.0254f, s.count);
                std::wstring where = Where(me, s.pos);
                StopWalk((L"The only way known goes through a spot where the walk keeps being stopped, " + where +
                          L". Something there is shut, perhaps a gate; F opens it if you are next to it. Stopped")
                             .c_str());
                return;
            }
            a = b;
        }
    }
    std::string legs;
    for (size_t i = 0; i < g_route.size() && i < 16; ++i) {
        char b[64];
        snprintf(b, sizeof b, " %.0f,%.0f,%.0f", g_route[i].x * 0.0254f, g_route[i].y * 0.0254f, -g_route[i].z * 0.0254f);
        legs += b;
    }
    Log("walk: walking map route: %zu corners, %.0f m, %d swum, %d drops%s, %zu spots looked at in %lu ms; corners%s", g_route.size(),
        g_navLength, o.swim, o.drops, o.partial ? (", PARTIAL: " + o.why).c_str() : "", o.expanded, o.ms, legs.c_str());
    if (!g_routeTold && o.ok) {
        g_routeTold = true;
        float straight = DistMeters(me, g_walkTarget);
        std::wstring s;
        if (o.partial) {
            float shortBy = DistMeters(g_route.back(), g_walkTarget);
            s = L"No way all the way there is known; going as near as it gets, " + std::to_wstring((int)(shortBy + 0.5f)) + L" meters short";
        } else if (g_navLength > straight * 1.15f + 5) {
            s = L"The long way round, " + std::to_wstring((int)(g_navLength + 0.5f)) + L" meters";
        }
        if (o.swim > 4) s += std::wstring(s.empty() ? L"" : L", ") + L"swimming part of the way";
        if (!s.empty()) Say(s, false);
    }
}

static float OffRoute(const Vec3& me);
// Whether the walk is beside its route on the map but at another height: fell off a bridge, went
// under it, or took a lower path beside a raised one. Checked twice a second against the route's
// own heights; at most every 4 seconds it says so and plans again.
static bool OnAnotherLevel(const Vec3& me, DWORD now) {
    static DWORD lastCheck, lastSaid;
    if (g_routePath.empty() || g_routeWaiting || now - lastCheck < 500) return false;
    lastCheck = now;
    // beside it: a node of it within 1.5 m on the map; at its height: within 1.5 m of that node's
    // floor, and as much again as the slope can rise over the distance to it
    bool beside = false;
    for (auto& q : g_routePath) {
        float d = DistMeters(me, q);
        if (d >= 1.5f) continue;
        beside = true;
        if (fabsf((me.z - q.z) * 0.0254f) < 1.5f + 0.9f * d) return false;  // on the route, at its height
    }
    if (!beside || now - lastSaid < 4000) return false;
    lastSaid = now;
    float best = 1e9f, dz = 0;
    for (auto& q : g_routePath) {
        float d = DistMeters(me, q);
        if (d < best) { best = d; dz = (me.z - q.z) * 0.0254f; }
    }
    Log("walk: beside the route but %.1f m %s it; planning again", fabsf(dz), dz > 0 ? "below" : "above");
    Say(dz > 0 ? L"Below the way. Finding the way up" : L"Above the way. Finding the way down", false);
    return true;
}
static bool g_tightLeg;  // the leg being walked is short (a tight place): turn before going on

// Where to head now. A walking map route's legs are known clear of walls and fences, so the walk
// keeps to them: it heads for a point 4 m on along the leg it is on (back onto the line when it
// has drifted off it) and turns at a corner only once it is there (2 m) or past it, never cutting
// across to the next corner early (that is how a building's corner catches it). A route from the
// ground memory (2 m cells, rougher) heads straight for its corners and may cut past one that is
// close when the next is nearer.
static float RouteAim(const Vec3& me) {
    g_tightLeg = false;
    if (g_route.empty()) return HeadingTo(me, g_walkTarget);
    if (!g_routePartial) g_route.back() = g_walkTarget;  // a character keeps walking
    auto legStart = [&]() { return g_routeAt ? g_route[g_routeAt - 1] : g_routeStart; };
    if (!g_routeFromNav) {
        while (g_routeAt + 1 < g_route.size() && DistMeters(me, g_route[g_routeAt]) < 2.5f) ++g_routeAt;
        if (g_routeAt + 1 < g_route.size() && DistMeters(me, g_route[g_routeAt]) < 6.0f &&
            DistMeters(me, g_route[g_routeAt + 1]) < DistMeters(g_route[g_routeAt], g_route[g_routeAt + 1]))
            ++g_routeAt;
        return HeadingTo(me, g_route[g_routeAt]);
    }
    // In tight places (short legs: doorways, gaps between fences, round a crate) the corner has to be
    // reached closely before turning, and the look-ahead is short, so the walk does not clip the
    // frame of the gap.
    auto tight = [&](const Vec3& a, const Vec3& b, const Vec3* next) {
        float leg = DistMeters(a, b);
        if (next) leg = std::min(leg, DistMeters(b, *next));
        return leg < 6.0f;
    };
    while (g_routeAt + 1 < g_route.size()) {
        Vec3 a = legStart(), b = g_route[g_routeAt];
        float vx = b.x - a.x, vy = b.y - a.y;
        bool past = (me.x - b.x) * vx + (me.y - b.y) * vy > 0;  // over the line square to the leg at its corner
        float d = DistMeters(me, b);
        bool t = tight(a, b, &g_route[g_routeAt + 1]);
        if (d < (t ? 0.9f : 2.0f) || (past && d < (t ? 2.0f : 6.0f))) ++g_routeAt;
        else break;
    }
    Vec3 a = legStart(), b = g_route[g_routeAt];
    float vx = b.x - a.x, vy = b.y - a.y, len2 = vx * vx + vy * vy;
    if (len2 < 1 || OffRoute(me) > 8.0f) return HeadingTo(me, b);  // well off it: straight for the corner
    float len = sqrtf(len2);
    g_tightLeg = tight(a, b, g_routeAt + 1 < g_route.size() ? &g_route[g_routeAt + 1] : nullptr);
    float ahead = g_tightLeg ? 1.5f : 4.0f;
    float along = ((me.x - a.x) * vx + (me.y - a.y) * vy) / len + ahead / 0.0254f;  // meters on, in inches
    if (along >= len) return HeadingTo(me, b);
    if (along < 0) along = 0;
    Vec3 p{a.x + vx * along / len, a.y + vy * along / len, a.z + (b.z - a.z) * along / len};
    return HeadingTo(me, p);
}

// How far the walk is off the leg it is on (meters).
static float OffRoute(const Vec3& me) {
    if (g_route.empty()) return 0;
    Vec3 a = g_routeAt ? g_route[g_routeAt - 1] : g_routeStart, b = g_route[g_routeAt];
    float vx = b.x - a.x, vy = b.y - a.y, len2 = vx * vx + vy * vy;
    float t = len2 > 1 ? ((me.x - a.x) * vx + (me.y - a.y) * vy) / len2 : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    Vec3 p{a.x + vx * t, a.y + vy * t, 0};
    return DistMeters(me, p);
}

// Something that opens just ahead (within reach meters, within 70 degrees of the way it faces), by
// the game's own name for it: a door, gate, portcullis or hatch, or the lever or switch that works
// one. The nearest; its agent in *agent.
static bool DoorAhead(const Vec3& me, float facing, std::wstring& name, uintptr_t* agent = nullptr, float reach = 6.0f, float maxAngle = 70) {
    float best = reach;
    bool found = false;
    for (auto& o : WorldObjects()) {
        if (!IsOpener(o.name)) continue;
        float d = DistMeters(me, o.pos);
        if (d < best && fabsf((me.z - o.pos.z) * 0.0254f) < 4 && fabsf(AngleDiff(facing, HeadingTo(me, o.pos))) < maxAngle) {
            best = d;
            name = o.name;
            if (agent) *agent = o.agent;
            found = true;
        }
    }
    return found;
}

static bool IsWalking() { return g_walking; }

// Who or what the game's interact prompt is for (the prompt names only the action): the nearest
// thing within 5 m at about your height that fits the action, things in front first. "Talk": a
// person (not an enemy, not a player); an action that opens the way: something that opens; any
// other ("Entertain", "Inspect", "Pick Up"): an object or a creature.
static std::wstring InteractTarget(const std::wstring& verb) {
    Vec3 me;
    if (!MyPos(me)) return L"";
    float facing = 0;
    bool haveFacing = CameraHeading(facing);
    bool talk = verb == L"Talk", opens = OpensTheWay(verb);
    std::wstring best;
    float bestScore = 1e30f;
    auto consider = [&](const std::wstring& name, const Vec3& p) {
        float d = DistMeters(me, p);
        if (name.empty() || d > 5.0f || fabsf((me.z - p.z) * 0.0254f) > 3) return;
        float score = d + ((haveFacing && fabsf(AngleDiff(facing, HeadingTo(me, p))) > 90) ? 3.0f : 0.0f);
        if (score < bestScore) { bestScore = score; best = name; }
    };
    if (!opens) {
        auto players = PlayerCharacters();
        uintptr_t cc = CharClient(), arr = 0, mine = MyAgent();
        uint32_t n = 0;
        if (cc && Read(cc + ctxoff::charArray, arr) && Read(cc + ctxoff::charCount, n))
            for (uint32_t i = 0; i < n && i < 200000; ++i) {
                uintptr_t ch = 0, agent = 0;
                Vec3 p;
                if (!Read(arr + i * 8, ch) || !ch || players.count(ch) || !Read(ch + ctxoff::charAgent, agent) || !agent || agent == mine ||
                    !AgentPos(agent, p) || DistMeters(me, p) > 5.0f)
                    continue;
                if (AttitudeToward(agent) == 1) continue;  // an enemy is fought, not talked to
                consider(AgentName(agent), p);
            }
    }
    if (!talk)
        for (auto& o : WorldObjects())
            if (!opens || IsOpener(o.name)) consider(o.name, o.pos);
    return best;
}

// Whether F would open this door and not talk to someone: the game's prompt says so ("Open [F]"),
// or, with no prompt to read, the door is within 3.5 m and nobody (not an enemy, not a player) is
// nearer than it.
static bool SafeToOpen(const Vec3& me, uintptr_t doorAgent, std::wstring* why, float reach = 3.5f) {
    std::wstring verb;
    std::wstring prompt = CurrentPrompt(&verb);
    if (!prompt.empty()) {
        if (why) *why = prompt;
        return OpensTheWay(verb);
    }
    Vec3 dp;
    if (!AgentPos(doorAgent, dp)) return false;
    float dd = DistMeters(me, dp);
    if (dd > reach) { if (why) *why = L"not in reach yet"; return false; }  // a wide gate's middle (or its post) can be meters off
    auto players = PlayerCharacters();
    uintptr_t cc = CharClient(), arr = 0, mine = MyAgent();
    uint32_t n = 0;
    if (cc && Read(cc + ctxoff::charArray, arr) && Read(cc + ctxoff::charCount, n))
        for (uint32_t i = 0; i < n && i < 200000; ++i) {
            uintptr_t ch = 0, agent = 0;
            Vec3 p;
            if (!Read(arr + i * 8, ch) || !ch || players.count(ch) || !Read(ch + ctxoff::charAgent, agent) || !agent || agent == mine ||
                !AgentPos(agent, p))
                continue;
            if (DistMeters(me, p) <= dd + 0.3f && AttitudeToward(agent) != 1) {
                if (why) *why = AgentName(agent) + L" is nearer";
                return false;
            }
        }
    if (why) *why = L"no prompt; nobody nearer";
    return true;
}

// Opening it on the way: F (the game's interact key, as its scan code), a moment for it to swing
// open with W up, then the route is planned again from here and the walk goes on. Twice at most
// for one thing in a walk; one that stays shut (locked) is gone round instead.
static std::unordered_map<uintptr_t, int> g_doorTries, g_doorDodges;
static DWORD g_doorWaitUntil, g_lastDoorCheck;
static void OpenOnTheWay(const std::wstring& name, uintptr_t agent, DWORD now) {
    ++g_doorTries[agent];
    HoldForward(false);
    SendKeyScan('F', true);
    Sleep(40);
    SendKeyScan('F', false);
    g_doorWaitUntil = now + 1600;
    Log("walk: opening %s (try %d)", Narrow(name).c_str(), g_doorTries[agent]);
    Say(name + L", opening", false);
}

static void StartWalkTo(const ScanResult& r) {
    g_toLand = false;
    Vec3 me;
    if (!MyPos(me)) return;
    g_walkTarget = r.pos;
    g_walkAgent = r.agent;
    g_walkName = r.name;
    g_walking = true;
    g_moving = true;
    g_turning = false;
    g_lastMove = 0;
    g_attempt = 0;
    g_detour = g_lastDetour = 0;
    g_strafe = 0;
    g_followSide = 0;
    g_sidesTried = 0;
    g_jumpedHere = false;
    g_detourUntil = g_backUntil = 0;
    g_walkStart = g_lastReport = g_walkCheckTick = g_bestTick = GetTickCount();
    g_walkCheckPos = me;
    g_bestDist = DistMeters(me, r.pos);
    // how close counts as there: next to a character, at an object, on a place
    uint32_t type = 0;
    // On the spot: a place within half a meter; a character or object (you cannot stand in it)
    // within a meter. At its height: a character's feet within 1.2 m (floors one over another are
    // 1.9 m or more apart), a place's or object's mark (drawn a little off the ground) within 1.8 m.
    bool isChar = r.agent && Read(r.agent + kAgentType, type) && type == 0;
    g_arriveAt = !r.agent ? 0.5f : 1.0f;
    g_arriveUp = isChar ? 1.2f : 1.8f;
    g_blocks = 0;
    g_blocksHere = 0;
    g_stuck.clear();
    g_doorTries.clear();
    g_doorDodges.clear();
    g_doorWaitUntil = 0;
    g_lastWaterWalk = -1;
    g_waterReplanAt = 0;
    g_route.clear();
    g_routeTold = false;
    g_routeWaiting = false;
    Replan(me, "start");
    HoldRight(true);
    StartMoveTimer();
    std::wstring way;
    float straight = DistMeters(me, r.pos), left = RouteLeft(me);
    if (!g_routeWaiting && g_route.size() > 1 && left > straight * 1.15f + 5) way = L", the long way round, " + std::to_wstring((int)(left + 0.5f)) + L" meters";
    Say(L"Walking to " + r.name + L", " + Where(me, r.pos) + way);
}

static void StopWalk(const wchar_t* why) {
    bool was = g_walking || g_turning;
    g_toLand = false;
    HoldForward(false);
    HoldBack(false);
    HoldStrafe(0);
    HoldRight(false);
    StopMoveTimer();
    g_walking = false;
    g_turning = false;
    g_moving = false;
    if (why && was) Say(why);
}

// Runs on the window thread every 50 ms while turning or walking.
static void WorldTick() {
    if (!g_turning && !g_walking) return;
    if (GetForegroundWindow() != g_hwnd) { StopWalk(L"Stopped, the game is not in front"); return; }
    Vec3 me;
    if (!MyPos(me)) { StopWalk(L"Stopped"); return; }
    if (g_walkAgent && !AgentPos(g_walkAgent, g_walkTarget)) { StopWalk((g_walkName + L" is gone. Stopped").c_str()); return; }
    float heading = HeadingTo(me, g_walkTarget);
    DWORD now = GetTickCount();
    if (g_turning) {
        float err = SteerToward(heading);
        if (fabsf(err) <= 3 || now - g_turnStart > 3000) {
            HoldRight(false);
            StopMoveTimer();
            g_turning = false;
            g_moving = false;
            Say(fabsf(err) <= 3 ? L"Facing " + g_walkName : L"Could not turn all the way");
        }
        return;
    }

    // downed or defeated: no walking on (the game says so on screen)
    {
        static DWORD lastDownCheck;
        if (g_walking && now - lastDownCheck >= 300) {
            lastDownCheck = now;
            std::wstring down = DownedText();
            if (!down.empty()) {
                Log("walk: stopped, the game says '%s'", Narrow(down).c_str());
                StopWalk(down.rfind(L"You are downed", 0) == 0 ? L"You are down. Walk stopped" : L"You are defeated. Walk stopped");
                return;
            }
        }
    }
    // out of the water: done the moment the character stands on land; meanwhile Space now and then
    // brings it up to the surface (and over the bank's edge)
    int water = CharInWater(MyCharacter());
    if (g_toLand) {
        if (water == 0) { StopWalk(L"Out of the water"); return; }
        if (now - g_spaceTick > 1500) { g_spaceTick = now; TapJump(); }
    }

    // walking: right up to it (see g_arriveAt)
    // Arrived: there on the map and at its height. Right under or over it (a bridge, a balcony, a
    // cave under a hill) the walk goes on when its route leads up or down to the target's level
    // (stairs, a ramp, round to a bridge's end); without such a route it says which way it is.
    float dist = DistMeters(me, g_walkTarget);
    float up = (me.z - g_walkTarget.z) * 0.0254f;  // positive: the target is that far up
    bool routeToLevel = g_routeFromNav && !g_routePartial && g_routePath.size() > 1 &&
                        fabsf((g_routePath.back().z - g_walkTarget.z) * 0.0254f) <= g_arriveUp && RouteLeft(me) > 1.0f;
    if (dist < g_arriveAt && fabsf(up) <= g_arriveUp) {
        Log("walk: arrived %.2f m from %s on the map, %.2f m off its height", dist, Narrow(g_walkName).c_str(), up);
        StopWalk((L"Arrived at " + g_walkName).c_str());
        return;
    }
    // (only once the walking map's route is in: it may well lead down the bank or up the stairs)
    bool routeKnown = !g_routeWaiting && (g_routeFromNav || !NavReady());
    if (dist < 1.5f && fabsf(up) > g_arriveUp && !routeToLevel && routeKnown) {
        StopWalk((L"Arrived below or above " + g_walkName + L", " + std::to_wstring((int)(fabsf(up) + 0.5f)) + (up > 0 ? L" meters up" : L" meters down") +
                  L"; no way to its level is known")
                     .c_str());
        return;
    }
    DWORD limit = 180000 + (DWORD)(dist * 300);  // 3 minutes, more for a long way
    if (now - g_walkStart > limit) { StopWalk(L"Still not there after a long time. Stopped"); return; }

    // Planning again: the place moved off, the walk is well off its route, the route was planned
    // part way and that part is done, the walk went into water it did not expect (the ground
    // memory has it as water by then, so the new route goes round by land if a way is known), and
    // every 20 seconds anyway (the memory keeps learning).
    if (water == 1 && g_lastWaterWalk == 0 && !g_toLand) {
        // into the water: the walking map's route swims here on purpose; otherwise plan again
        if (g_routeFromNav && g_navSwim > 0) Say(L"Swimming", false);
        else g_waterReplanAt = now + 700;
        g_bankTries = 0;
        g_lastPitch = 999;
    }
    if (water == 0 && g_lastWaterWalk == 1 && !g_toLand) Say(L"Out of the water", false);
    if (water >= 0) g_lastWaterWalk = water;
    const char* why = nullptr;
    if (DistMeters(g_planGoal, g_walkTarget) > 8) why = "the place moved";
    else if (OffRoute(me) > 12) why = "off the route";
    else if (g_routePartial && !g_routeFromNav && g_routeAt + 1 >= g_route.size() && DistMeters(me, g_route.back()) < 8) why = "next part";
    else if (g_waterReplanAt && now >= g_waterReplanAt) why = "in the water";
    else if (water != 1 && OnAnotherLevel(me, now)) why = "on another level";
    else if (now - g_planTick > (g_routeFromNav ? 60000u : 20000u) && !g_routeWaiting) why = "update";
    if (why) {
        bool wet = g_waterReplanAt && now >= g_waterReplanAt && !NavReady();
        g_waterReplanAt = 0;
        float before = RouteAim(me);
        int waterCells = Replan(me, why);
        if (wet) {
            float after = RouteAim(me);
            if (waterCells <= 3) Say(L"Water. Going round it by land", false);
            else if (fabsf(AngleDiff(before, after)) < 30) Say(L"Water. Swimming across, no way round known", false);
        }
    }
    NavApply(me);
    heading = RouteAim(me);
    // A jump on the route: at its take-off (the corner before the landing), facing the landing,
    // Space with W down.
    {
        static int jumpedAt = -1;
        static uint32_t jumpedVersion;
        if (g_routeFromNav && g_routeAt < g_routeJump.size() && g_routeJump[g_routeAt] &&
            !(jumpedAt == (int)g_routeAt && jumpedVersion == g_routeVersion)) {
            Vec3 takeoff = g_routeAt ? g_route[g_routeAt - 1] : g_routeStart;
            float cam = heading;
            CameraHeading(cam);
            if (DistMeters(me, takeoff) < 1.3f && fabsf(AngleDiff(cam, HeadingTo(me, g_route[g_routeAt]))) < 25) {
                jumpedAt = (int)g_routeAt;
                jumpedVersion = g_routeVersion;
                HoldForward(true);
                TapJump();
                Log("walk: jumping up at %.1f,%.1f (the route's jump)", me.x * 0.0254f, me.y * 0.0254f);
                Say(L"Jump", false);
            }
        }
    }
    bool lastLeg = g_route.empty() || g_routeAt + 1 >= g_route.size();
    // the end of a route that could not reach it: as near as the walking map's ways go
    if (lastLeg && g_routeFromNav && g_routePartial && !g_route.empty() && DistMeters(me, g_route.back()) < 2.0f) {
        float upBy = (me.z - g_walkTarget.z) * 0.0254f;
        std::wstring s = L"As near as the ways go, " + std::to_wstring((int)(dist + 0.5f)) + L" meters from " + g_walkName;
        if (fabsf(upBy) > 3) s += L", " + std::to_wstring((int)fabsf(upBy)) + (upBy > 0 ? L" meters up" : L" meters down");
        StopWalk(s.c_str());
        return;
    }
    {  // the walk, second by second, in the log
        static DWORD lastWalkLog;
        if (now - lastWalkLog >= 1000) {
            lastWalkLog = now;
            float camNow = 0;
            CameraHeading(camNow);
            Log("walk tick: %.1f m to go (%.1f by the route, leg %zu of %zu), facing %.0f, heading %.0f, W %s, detour %.0f, water %d, at %.1f,%.1f,%.1f",
                dist, RouteLeft(me), g_routeAt + 1, g_route.size(), camNow, heading, g_forwardHeld ? "held" : "up", g_detour, water,
                me.x * 0.0254f, me.y * 0.0254f, -me.z * 0.0254f);
        }
    }

    // W only once Ctrl, Shift and Alt are up: still holding Ctrl from Ctrl+Home makes it Ctrl+W,
    // which does not move
    bool mods = GetAsyncKeyState(VK_CONTROL) < 0 || GetAsyncKeyState(VK_SHIFT) < 0 || GetAsyncKeyState(VK_MENU) < 0;
    if (mods && !g_forwardHeld && !g_backHeld) {
        g_walkCheckTick = g_progTick = now;
        g_walkCheckPos = me;
        g_progLeft = RouteLeft(me);
        SteerToward(heading);
        return;
    }

    // Something being opened: W up while it swings open, then a fresh route through it.
    if (g_doorWaitUntil) {
        if (now < g_doorWaitUntil) {
            HoldForward(false);
            SteerToward(heading);
            g_walkCheckTick = g_progTick = now;
            g_walkCheckPos = me;
            g_progLeft = RouteLeft(me);
            return;
        }
        g_doorWaitUntil = 0;
        Replan(me, "opened the way");
        heading = RouteAim(me);
    }
    // A door or gate right ahead (3 m) not opened yet this walk: open it before walking into it.
    if (water != 1 && now - g_lastDoorCheck >= 400) {
        g_lastDoorCheck = now;
        float facingNow = heading;
        CameraHeading(facingNow);
        std::wstring dn;
        uintptr_t da = 0;
        // only when F would open it: with someone nearer it would talk to them
        if (DoorAhead(me, facingNow, dn, &da, 3.0f, 35) && g_doorTries[da] == 0 && SafeToOpen(me, da, nullptr)) {
            OpenOnTheWay(dn, da, now);
            return;
        }
    }

    // Steering is the camera (mouse look) and W only: no A / D / S / Space, which NVDA can take as
    // its own browse mode keys ("not supported in this document") and which never reach the game.
    // The route gives the way; when something unknown blocks it, that way is marked shut in the
    // ground memory and the route planned again round it. When the new route still points the
    // same way (nothing known round it), the walk heads off at an angle to one side for a while
    // (g_detour), then plans again.
    bool detouring = g_detour != 0 && now < g_detourUntil;
    if (g_detour != 0 && now >= g_detourUntil) {
        g_lastDetour = g_detour;
        g_detour = 0;
        Replan(me, "after going round");
        heading = RouteAim(me);
    }
    float want = heading + (detouring ? g_detour : 0);
    float err = SteerToward(want);
    if (water == 1) SteerPitch(15);  // at the surface, and up onto the bank
    // Full speed: W stays down through turns (mouse look turns at once); off only when facing well
    // away. The last 3 meters at a careful pace (W pulsed), so the walk stops on the spot.
    bool forward = fabsf(err) < (g_routeFromNav && g_tightLeg ? 30 : 70);  // in a tight place, turn first
    // The last 3 meters: W only while facing the spot (within 15 degrees), in steps that get shorter
    // as it gets near (every other 50 ms tick, then one in three under 1.5 m), so the walk stops on
    // the spot instead of running past it.
    bool pulsing = lastLeg && dist < 3.0f && !detouring;
    if (pulsing) {
        DWORD tick = now / 50;
        if (fabsf(err) > 15) forward = false;
        else if (dist < 1.5f) forward = tick % 3 == 0;
        else forward = tick % 2 == 0;
    }
    HoldForward(forward);

    // a word on the way now and then on long walks
    float left = RouteLeft(me);
    if (now - g_lastReport > 12000 && left > 15) {
        g_lastReport = now;
        Say(std::to_wstring((int)left) + L" meters", false);
    }

    // Real progress along the route. After being stopped somewhere it counts only once the walk is
    // 5 m away from that spot: a new route's length changes the distance left without a step being
    // taken, and taking that for progress started the same try over and over ("Going around"
    // again and again at one wall).
    if (left < g_bestDist - 1.5f) {
        g_bestDist = left;
        if (g_blocksHere == 0 || DistMeters(me, g_blockPos) > 5.0f) {
            if (g_blocksHere) {
                Log("walk: past the obstacle, %.1f m to go", left);
                if (g_lastDetour != 0 || detouring) g_preferSide = (detouring ? g_detour : g_lastDetour) < 0 ? -1 : 1;  // this side worked
            }
            g_lastDetour = 0;
            g_sidesTried = 0;
            g_blocks = 0;
            g_blocksHere = 0;
            g_bestTick = now;
        }
    }
    // no progress for a long time: give up
    if (now - g_bestTick > 45000 || g_blocks >= 24) {
        StopWalk((L"Can't find a way past what is in the way, " + std::to_wstring((int)(dist + 0.5f)) + L" meters from " + g_walkName + L". Stopped").c_str());
        return;
    }

    // Blocked: hardly moving with W down (0.7 seconds), or creeping (a slope too steep, sliding
    // along a wall: under 1.5 meters along the route in 3 seconds).
    bool blocked = false;
    if (now - g_walkCheckTick >= 700) {
        float moved = DistMeters(g_walkCheckPos, me);
        g_walkCheckTick = now;
        g_walkCheckPos = me;
        // (in the last meter and a half the short steps move little: not taken for being stopped)
        blocked = (g_forwardHeld || pulsing) && moved < (pulsing ? 0.15f : 0.45f) && !(pulsing && dist < 1.5f);
    }
    if (!g_forwardHeld || detouring || pulsing) {
        g_progTick = now;
        g_progLeft = left;
    } else if (now - g_progTick >= 3000) {
        if (g_progLeft - left < 1.5f && water != 1) blocked = true;
        g_progTick = now;
        g_progLeft = left;
    }
    if (!blocked) return;
    g_progTick = now;
    g_progLeft = left;
    ++g_blocks;

    float facing = heading;
    CameraHeading(facing);
    if (water == 1 && g_bankTries < 3) {
        // stopped at the edge of the water: up over the bank's lip (Space swims up and climbs out)
        ++g_bankTries;
        --g_blocks;
        TapJump();
        Log("walk: stopped in the water, swimming up onto the bank (%d)", g_bankTries);
        return;
    }
    std::wstring door;
    uintptr_t doorAgent = 0;
    // What is round the spot, the first time the walk is stopped there (to tell a gate from a wall).
    bool firstHere = true;
    for (auto& s : g_stuck)
        if (DistMeters(me, s.pos) <= 4.0f) firstHere = false;
    if (firstHere) {
        // every object, named or not (a gate can have no name; it can stand right where you are)
        std::string around;
        for (auto& a : AllAgents()) {
            if (a.type == 0) continue;
            Vec3 op;
            if (!AgentPos(a.agent, op) || (fabsf(op.x) < 1 && fabsf(op.y) < 1)) continue;
            float d = DistMeters(me, op);
            if (d > 10 || d < 0.3f) continue;  // (at your feet: the character's own)
            std::wstring nm = AgentName(a.agent);
            char b[200];
            snprintf(b, sizeof b, " [%s (type %u) %.1f m, %+.0f deg, %+.1f m up]", nm.empty() ? "no name" : Narrow(nm).c_str(), a.type, d,
                     AngleDiff(facing, HeadingTo(me, op)), (me.z - op.z) * 0.0254f);
            around += b;
        }
        Log("walk: stopped at %.1f,%.1f facing %.0f; objects within 10 m:%s", me.x * 0.0254f, me.y * 0.0254f, facing, around.empty() ? " none" : around.c_str());
    }
    // Stopped in front of something that opens: wider than before reaching it (a gate's middle or its
    // post can be several meters off where the walk touches it).
    if (DoorAhead(me, facing, door, &doorAgent, 8.0f, 90)) {
        int& tries = g_doorTries[doorAgent];
        std::wstring prompt;
        bool safe = SafeToOpen(me, doorAgent, &prompt, 8.0f);
        Log("walk: %s ahead (try %d): %s", Narrow(door).c_str(), tries, safe ? "opening" : Narrow(prompt).c_str());
        if (tries < 2 && !safe && prompt != L"not in reach yet") {
            // the game would talk to someone (or pick something up) with F here, not open it: no F;
            // the walk goes on round as when blocked, and tries again once the prompt is for the door
            Log("walk: %s ahead but the prompt is '%s' (someone or something nearer): not pressing F", Narrow(door).c_str(), Narrow(prompt).c_str());
            // a step to the side, away from whoever is in the way, then at the door again (three
            // times); the doorway is not marked shut
            int& dodges = g_doorDodges[doorAgent];
            if (dodges < 3) {
                ++dodges;
                --g_blocks;
                g_progTick = now;
                g_detour = (dodges % 2 ? 1 : -1) * g_preferSide * 50.0f;
                g_detourUntil = now + 900;
                g_lastDetour = 0;
                if (dodges == 1) Say(L"Someone is by the " + Lower(door) + L". Stepping round them", false);
                return;
            }
        } else if (tries < 2 && safe) {
            --g_blocks;  // not stuck: opening it
            g_progTick = now;
            OpenOnTheWay(door, doorAgent, now);
            return;
        }
        if (tries == 2) {
            ++tries;
            Log("walk: %s stays shut after opening twice; going round", Narrow(door).c_str());
            Say(door + L" does not open. Going around", false);
        }
    }
    // Stops at one spot (within 4 m) are counted together for the whole walk, whatever the route
    // does in between and even after walking away and coming back: each one shuts a wider area in
    // front as solid, so the next route goes round the object; after 10 the walk stops instead of
    // going round in circles.
    StuckSpot* spot = nullptr;
    for (auto& s : g_stuck)
        if (DistMeters(me, s.pos) <= 4.0f) { spot = &s; break; }
    if (!spot) {
        g_stuck.push_back({me, 0});
        spot = &g_stuck.back();
        g_lastDetour = 0;
        g_sidesTried = 0;
    }
    bool newHere = g_blocksHere == 0 || DistMeters(me, g_blockPos) > 4.0f;
    g_blocksHere = ++spot->count;
    g_blockPos = spot->pos;
    if (g_blocksHere > 10) {
        Log("walk: stopped %d times at %.1f, %.1f; giving up", g_blocksHere - 1, me.x * 0.0254f, me.y * 0.0254f);
        StopWalk((L"Stuck: something here is in the way and no way round it worked, " + std::to_wstring((int)(dist + 0.5f)) + L" meters from " +
                  g_walkName + L". Stopped")
                     .c_str());
        return;
    }
    // A nameless object right in front (a gate the game gives no name): F once, if nobody is nearer
    // (F on something that does not open does nothing).
    if (g_blocksHere == 1) {
        uintptr_t gate = 0;
        float gd = 3.0f;
        for (auto& a : AllAgents()) {
            if (a.type != 10) continue;
            Vec3 op;
            if (!AgentPos(a.agent, op) || fabsf((me.z - op.z) * 0.0254f) > 3) continue;
            float d = DistMeters(me, op);
            if (d < 0.3f) continue;  // at your feet: something of the character's own, always there
            if (d < gd && fabsf(AngleDiff(facing, HeadingTo(me, op))) < 80 && AgentName(a.agent).empty()) { gd = d; gate = a.agent; }
        }
        std::wstring why;
        if (gate && g_doorTries[gate] == 0 && SafeToOpen(me, gate, &why, 3.0f)) {
            --spot->count;  // not counted: the next stop here tries the jump
            OpenOnTheWay(L"Something in the way", gate, now);
            return;
        }
    }
    // The first stop at a spot: a jump first, in case it is low (a log, a root, a rock, a step the
    // map does not have), before it is marked shut.
    if (g_blocksHere == 1 && water != 1) {
        HoldForward(true);
        TapJump();
        g_progTick = now;
        Log("walk: stopped; jumping in case it is low");
        return;
    }
    MarkBlocked(me, facing);
    int reach = 1 + (g_blocksHere - 1) / 2;  // 1, 1, 2, 2, 3 ... cells to each side
    MarkObstacle(me, facing, reach);
    Log("walk: blocked %.1f m from target (%d here, %d in all), facing %.0f; %d m wide shut ahead, planning again", dist, g_blocksHere, g_blocks,
        facing, (2 * reach + 1) * 2);
    Replan(me, "blocked");
    if (g_blocksHere == 2) Say(L"Going around", false);  // (the first stop at a spot is a jump)
    float next = RouteAim(me);
    if (g_blocksHere <= 4 && (NavReady() || fabsf(AngleDiff(facing, next)) >= 35)) {
        // the new route goes another way (from the walking map it comes in a moment): follow it
        g_detour = 0;
        return;
    }

    // The routes keep running into it: off to one side, 50 degrees, then 90, 130, 170; past that
    // the other side from 50 again; each try runs longer.
    float prev = detouring ? g_detour : g_lastDetour;
    float a = fabsf(prev);
    int side = prev != 0 ? (prev < 0 ? -1 : 1) : g_preferSide;
    if (prev == 0) a = 50;
    else if (a < 170) a += 40;
    else { side = -side; a = 50; ++g_sidesTried; Say(L"Trying the other side", false); }
    g_detour = side * a;
    g_detourUntil = now + 900 + (DWORD)(a * 12);
    g_lastDetour = g_detour;
    Log("walk: heading %.0f degrees to the %s for a while", a, side < 0 ? "left" : "right");
}

// ---------------------------------------------------------------- the session log's game side
// A state line whenever something changes (checked every second; while moving at most every 3
// seconds) and every 15 seconds anyway: map, position, facing, water, walking, screen, window,
// typing, scanner. (g_scene, g_title, g_items are the navigator's.)
static void LogState(bool force) {
    static DWORD lastCheck, lastLog;
    static std::string lastKey;
    static Vec3 lastPos;
    DWORD now = GetTickCount();
    if (!force && now - lastCheck < 1000) return;
    lastCheck = now;
    auto* mc = MumbleCtx();
    Vec3 me{};
    bool havePos = MyPos(me);
    float cam = 0;
    bool haveCam = CameraHeading(cam);
    int water = CharInWater(MyCharacter());
    bool front = GetForegroundWindow() == g_hwnd;
    char key[512];
    snprintf(key, sizeof key, "map %u type %u | %s | water %d | %s%s | screen '%s' | window '%s' | scanner %s%s",
             mc ? mc->mapId : 0, mc ? mc->mapType : 0, front ? "game in front" : "game NOT in front", water,
             g_walking ? "walking to " : g_turning ? "turning to " : "standing", (g_walking || g_turning) ? Narrow(g_walkName).c_str() : "",
             Narrow(g_scene).c_str(), Narrow(g_title).c_str(), Narrow(kCategoryNames[g_scanCat]).c_str(), g_scanHasPick ? " (picked)" : "");
    // every second, always
    lastKey = key;
    lastPos = me;
    lastLog = now;
    char pos[160] = "no position";
    if (havePos)
        snprintf(pos, sizeof pos, "at %.1f, %.1f, height %.1f m%s", me.x * 0.0254f, me.y * 0.0254f, -me.z * 0.0254f,
                 haveCam ? "" : "");
    std::string facing = haveCam ? " facing " + std::to_string((int)(fmodf(cam + 360.0f, 360.0f))) + " degrees" : "";
    std::string walk;
    if (g_walking && havePos) walk = " | " + std::to_string((int)DistMeters(me, g_walkTarget)) + " m to go";
    Log("STATE %s | %s%s%s", key, pos, facing.c_str(), walk.c_str());
}

static std::wstring TrackerSummary();

// Ctrl+Shift+F12: "something went wrong here", with everything the mod knows at this moment.
static void MarkProblem() {
    Log("=================== PLAYER MARKED A PROBLEM HERE ===================");
    LogState(true);
    Log("tracker: %s", Narrow(TrackerSummary()).c_str());
    Log("the list the mod is on (%zu items):", g_items.size());
    for (size_t i = 0; i < g_items.size() && i < 200; ++i) Log("  %zu: %s", i + 1, Narrow(g_items[i].label).c_str());
    Log("====================================================================");
    Say(L"Marked in the log");
}

// Alt+Home: how far is left.
static void WalkStatus() {
    Vec3 me;
    if (!MyPos(me)) return;
    if (g_walking) {
        Say(std::to_wstring((int)(DistMeters(me, g_walkTarget) + 0.5f)) + L" meters left to " + g_walkName + L", " + Where(me, g_walkTarget));
        return;
    }
    ScanResult r;
    if (CurrentResult(r)) Say(L"Not walking. " + r.name + L", " + Where(me, r.pos));
    else Say(L"Not walking");
}

// ---------------------------------------------------------------- what to do next
// F9: the objective tracker at the top right of the screen (the story or event step and its tasks).

static const uintptr_t kTracker = 0x734dc0;

// The tracker's lines in order. A task is a row (0x73a5e0) whose data at +0x40 is 1 once the task
// is done (the game keeps finished tasks of the step on the list).
static const uintptr_t kTrackerTask = 0x73a5e0;
static std::vector<TrackerLine> TrackerItems() {
    Snapshot s;
    s.Take();
    std::vector<TrackerLine> out;
    std::function<void(uint32_t, bool)> collect = [&](uint32_t id, bool inTracker) {
        if (!Snapshot::Visible(id)) return;
        uintptr_t p = FrameProc(id);
        if (!inTracker) {
            if (p == kTracker) { for (uint32_t c : s.Kids(id)) collect(c, true); return; }
            for (uint32_t c : s.Kids(id)) collect(c, false);
            return;
        }
        if (p == kTrackerTask) {
            std::vector<std::wstring> t;
            s.Texts(id, t);
            uintptr_t inst = Inst(id);
            uint32_t done = 0;
            if (inst) Read(inst + 0x40, done);
            if (!t.empty()) out.push_back({Join(t), true, done != 0});
            return;
        }
        std::wstring own = TextOf(id);
        FRect r;
        if (!own.empty() && FrameRect(id, r)) out.push_back({own, false, false});
        for (uint32_t c : s.Kids(id)) collect(c, true);
    };
    for (uint32_t r : s.roots) collect(r, false);
    return out;
}

static std::vector<std::wstring> TrackerLines() {
    std::vector<std::wstring> t;
    for (auto& l : TrackerItems()) {
        if (!l.done) { t.push_back(l.text); continue; }
        std::wstring x = l.text;
        while (!x.empty() && (x.back() == L'.' || x.back() == L' ')) x.pop_back();
        t.push_back(x + L", done.");
    }
    return t;
}

static std::wstring TrackerText() {
    std::vector<std::wstring> t = TrackerLines();
    // "(Level 1), Fighting the Nightmare" reads better as "Fighting the Nightmare, level 1"
    if (t.size() >= 2 && t[0].size() > 2 && t[0].front() == L'(' && t[0].back() == L')') {
        std::wstring lvl = t[0].substr(1, t[0].size() - 2);
        if (!lvl.empty()) lvl[0] = towlower(lvl[0]);
        t[1] += L", " + lvl;
        t.erase(t.begin());
    }
    return Join(t);
}

static std::vector<std::wstring> OpenTasks() {
    std::vector<std::wstring> out;
    for (auto& l : TrackerItems())
        if (l.task && !l.done) out.push_back(l.text);
    return out;
}

// The tracker by quest: each of its groups (0x73b330) is one story step, renown heart or event: a
// header (0x739030: "(Level 2)" and the title "Help Delilah keep the farmer's fields safe."),
// its description and tasks, and for a heart its progress bar (0x149a150: value +0x40 of +0x44).
static const uintptr_t kTrackerGroup = 0x73b330, kTrackerHeader = 0x739030, kProgressBar = 0x149a150;
struct TrackerGroup {
    std::wstring title, level;
    int percent = -1;
    std::vector<TrackerLine> lines;  // tasks and description sentences, in order
};

// "3/4" reads as "3 of 4".
static std::wstring CountsInWords(std::wstring s) {
    for (size_t i = 1; i + 1 < s.size(); ++i)
        if (s[i] == L'/' && iswdigit(s[i - 1]) && iswdigit(s[i + 1])) s.replace(i, 1, L" of ");
    return s;
}

static std::vector<TrackerGroup> TrackerGroups() {
    Snapshot s;
    s.Take();
    std::vector<TrackerGroup> out;
    uint32_t tracker = 0;
    std::function<void(uint32_t)> find = [&](uint32_t id) {
        if (tracker || !Snapshot::Visible(id)) return;
        if (FrameProc(id) == kTracker) { tracker = id; return; }
        for (uint32_t c : s.Kids(id)) find(c);
    };
    for (uint32_t r : s.roots) find(r);
    if (!tracker) return out;
    for (uint32_t g : s.Kids(tracker)) {
        if (!Snapshot::Visible(g)) continue;
        TrackerGroup grp;
        std::function<void(uint32_t)> walk = [&](uint32_t id) {
            if (!Snapshot::Visible(id)) return;
            uintptr_t p = FrameProc(id);
            if (p == kTrackerHeader) {
                for (uint32_t c : s.Kids(id)) {
                    std::wstring t = TextOf(c);
                    if (t.empty() || !Snapshot::Visible(c)) continue;
                    if (t.front() == L'(' && t.back() == L')') grp.level = t.substr(1, t.size() - 2);
                    else if (grp.title.empty()) grp.title = t;
                }
                return;
            }
            if (p == kTrackerTask) {
                std::vector<std::wstring> t;
                s.Texts(id, t);
                uintptr_t inst = Inst(id);
                uint32_t done = 0;
                if (inst) Read(inst + 0x40, done);
                std::wstring text = CountsInWords(Join(t));
                // a count the row shows as a bar ("Defeat centaurs" with 3 of 5 filled), when the
                // text has none
                int cv = -1, cm = -1;
                std::function<void(uint32_t)> bar = [&](uint32_t k) {
                    if (cm > 0) return;
                    if (FrameProc(k) == kProgressBar) {
                        uintptr_t bi = Inst(k);
                        int32_t v = 0, mx = 0;
                        if (bi && Read(bi + 0x40, v) && Read(bi + 0x44, mx) && mx > 1 && mx <= 1000 && v >= 0 && v <= mx) { cv = v; cm = mx; }
                        return;
                    }
                    for (uint32_t c : s.Kids(k)) bar(c);
                };
                for (uint32_t c : s.Kids(id)) bar(c);
                if (cm > 0 && CountIn(text).empty()) text += L", " + std::to_wstring(cv) + L" of " + std::to_wstring(cm);
                {
                    static std::unordered_map<std::wstring, bool> seenRows;  // what a task row holds, once each
                    if (inst && !text.empty() && !seenRows[text]) {
                        seenRows[text] = true;
                        uint32_t w[12] = {};
                        for (int i = 0; i < 12; ++i) Read(inst + 0x30 + i * 4, w[i]);
                        Log("tracker task row '%s': +30.. %u %u %u %u %u %u %u %u %u %u %u %u, kids %zu, bar %d of %d", Narrow(text).c_str(), w[0], w[1],
                            w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11], s.Kids(id).size(), cv, cm);
                    }
                }
                if (!t.empty()) grp.lines.push_back({text, true, done != 0});
                return;
            }
            if (p == kProgressBar) {
                uintptr_t inst = Inst(id);
                int32_t v = 0, max = 0;
                if (inst && Read(inst + 0x40, v) && Read(inst + 0x44, max) && max > 0 && v >= 0 && v <= max) grp.percent = (int)((int64_t)v * 100 / max);
                return;
            }
            std::wstring own = TextOf(id);
            FRect r;
            if (!own.empty() && FrameRect(id, r)) grp.lines.push_back({CountsInWords(own), false, false});
            for (uint32_t c : s.Kids(id)) walk(c);
        };
        walk(g);
        if (!grp.title.empty() || !grp.lines.empty()) out.push_back(grp);
    }
    return out;
}

// Whether a tracker group is a renown heart: by the quest database where it knows the map's hearts
// (an event's progress bar does not make it a heart), else any group with a progress bar.
static bool IsHeartGroup(const TrackerGroup& g) {
    // only maps the database has hearts for have hearts (instances and story maps have none; there
    // a bar is a story step's or event's, an enemy's health or a defense)
    return !g.title.empty() && DbHasMap() && DbFind(g.title, 1) != nullptr;
}

static std::wstring CurrentHeartTitle() {
    for (auto& g : TrackerGroups())
        if (IsHeartGroup(g) && g.percent >= 0 && g.percent < 100) return g.title;
    return L"";
}

// A renown heart's title on this map: from the quest database, else as the mod learned it (hearts.txt).
static bool IsKnownHeartTitle(const std::wstring& title) {
    if (DbHasMap()) return DbFind(title, 1) != nullptr;
    LoadHearts();
    auto* mc = MumbleCtx();
    std::wstring t = TrimEnd(title);
    for (auto& h : g_hearts)
        if ((!mc || h.map == mc->mapId) && TrimEnd(h.title) == t) return true;
    return false;
}

static bool IsQuestSentence(const std::wstring& t) {
    return t.size() >= 8 && t[0] != L'(' && t.back() != L'%' && t.back() != L'!' && t != L"More";
}

// What the tracker asks for, quest by quest: the open tasks and description sentences of each story
// step, heart and event, and the guidance lines of no quest ("Speak to this scout to reveal new
// renown hearts."). The Adventure Guide (achievements) is not a quest.
static std::vector<QuestLine> QuestLines() {
    std::vector<QuestLine> out;
    auto groups = TrackerGroups();
    std::wstring heartNow;
    for (auto& g : groups)
        if (IsHeartGroup(g) && g.percent >= 0 && g.percent < 100) { heartNow = g.title; break; }
    bool db = DbHasMap();
    for (auto& g : groups) {
        if (g.title.rfind(L"Adventure Guide", 0) == 0) continue;
        // the tracker's own notices, not quests
        if (g.title == L"More" || g.title.rfind(L"Event Succeeded", 0) == 0 || g.title.rfind(L"Event Failed", 0) == 0) continue;
        bool isHeart = IsHeartGroup(g);
        const DbArea* ev = isHeart ? nullptr : DbFind(g.title, 0);
        // a heart at 100 percent is done; any other bar at 100 is often an enemy's health (finished
        // steps and events say "Complete!", below)
        if (g.percent >= 100 && isHeart) continue;
        bool complete = false;
        for (auto& l : g.lines) complete = complete || l.text == L"Complete!" || l.text == L"Completed!";
        if (complete) continue;  // nothing left to do for it
        bool heart = !heartNow.empty() && g.title == heartNow;
        // A renown heart you are not in (no progress bar) is the tracker suggesting it: not started.
        // Without the database: a learned heart title with no task rows that is not an event.
        bool taskRows = false;
        for (auto& l : g.lines) taskRows = taskRows || l.task;
        bool suggested = db ? (isHeart && g.percent < 0)
                            : (g.percent < 0 && !taskRows && !g.title.empty() && g.title[0] != L'[' && IsKnownHeartTitle(g.title));
        if (suggested) {
            out.push_back({g.title, Lower(g.title), L"", -1, true});
            continue;
        }
        // a hint of no quest sits in a header of its own ("Speak to this scout to reveal new renown hearts.")
        if (g.lines.empty() && g.level.empty() && IsQuestSentence(g.title) && g.title.back() == L'.') {
            out.push_back({g.title, Lower(g.title), L"", -1, true});
            continue;
        }
        for (auto& l : g.lines) {
            if (l.done) continue;
            if (!l.task && (!IsQuestSentence(l.text) || l.text.back() != L'.')) continue;
            QuestLine q{l.text, Lower(l.text), g.title, g.percent};
            q.heart = heart;
            q.area = isHeart ? DbFind(g.title, 1) : ev;
            q.event = ev != nullptr;
            out.push_back(q);
        }
    }
    return out;
}

static std::vector<QuestLine> ActiveQuestLines() {
    auto q = QuestLines();
    q.erase(std::remove_if(q.begin(), q.end(), [](const QuestLine& x) { return x.hint; }), q.end());
    return q;
}

// The story's or event's name: the line after "(Level 1)" in the tracker ("Fighting the Nightmare").
static std::wstring TrackerTitle() {
    auto items = TrackerItems();
    for (size_t i = 0; i + 1 < items.size(); ++i) {
        const std::wstring& t = items[i].text;
        if (t.size() > 2 && t.front() == L'(' && t.back() == L')' && !items[i + 1].task) return items[i + 1].text;
    }
    return L"";
}

// F9: quest by quest. "Help Delilah keep the farmer's fields safe, level 2, 18 percent done. Kill
// termites, uproot termite larvae, and feed prickly fruit to hungry moas." Finished tasks say "done".
static std::wstring TrackerSummary() {
    std::vector<std::wstring> parts;
    for (auto& g : TrackerGroups()) {
        std::wstring s = TrimEnd(g.title);
        if (!g.level.empty()) {
            std::wstring lvl = g.level;
            lvl[0] = towlower(lvl[0]);
            s += L", " + lvl;
        }
        if (g.percent >= 0) s += L", " + std::to_wstring(g.percent) + L" percent done";
        std::vector<std::wstring> lines;
        for (auto& l : g.lines)
            if (l.text != L"More") lines.push_back(l.done ? TrimEnd(l.text) + L", done" : l.text);
        std::wstring body = Join(lines);
        if (s.empty()) s = body;
        else if (!body.empty()) s += L". " + body;
        if (!s.empty()) parts.push_back(s);
    }
    std::wstring all;
    for (auto& p : parts) {
        if (!all.empty()) all += (all.back() == L'.' || all.back() == L'!' || all.back() == L'?') ? L" " : L". ";
        all += p;
    }
    return all;
}

// ---------------------------------------------------------------- watching the world
// Every 0.4 s in the world the tracker is compared with what it was, and what changed is said at
// once: a new quest or step, a task done, the next task, a quest complete, a heart's progress.
// Every 2 s the name of every agent around is asked for, so the game has decoded it before the
// scanner needs it (a name is decoded once, then answers at once).

struct WatchedQuest {
    std::wstring title;
    int percent;
    bool complete;
    std::vector<std::wstring> open, done, text;
};

static std::wstring QuestKey(const TrackerGroup& g) { return g.title.empty() ? (g.lines.empty() ? L"" : g.lines[0].text) : g.title; }

static std::vector<WatchedQuest> WatchState() {
    std::vector<WatchedQuest> out;
    for (auto& g : TrackerGroups()) {
        if (g.title.rfind(L"Adventure Guide", 0) == 0) continue;
        if (g.percent >= 0 && !g.title.empty()) RememberHeart(g.title);  // in a heart: learn its name and place
        WatchedQuest q{QuestKey(g), g.percent, false, {}, {}, {}};
        for (auto& l : g.lines) {
            if (l.text == L"Complete!" || l.text == L"Completed!") q.complete = true;
            else if (l.task) (l.done ? q.done : q.open).push_back(l.text);
            else if (IsQuestSentence(l.text)) q.text.push_back(l.text);
        }
        if (!q.title.empty()) out.push_back(q);
    }
    return out;
}

static bool Contains(const std::vector<std::wstring>& v, const std::wstring& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

static std::vector<ScanResult> ScanResults(int cat);

static void WatchTracker(bool reset) {
    static std::vector<WatchedQuest> prev;
    static bool valid;
    static DWORD lastPercentSay;
    if (reset) { valid = false; return; }
    auto now = WatchState();
    if (!valid) { prev = now; valid = true; return; }  // first look after loading: nothing is news
    std::vector<std::wstring> said;
    bool stageChanged = false;
    for (auto& q : now) {
        const WatchedQuest* p = nullptr;
        for (auto& x : prev) if (x.title == q.title) p = &x;
        std::wstring t = TrimEnd(q.title);
        if (!p) {  // a new quest or event in the tracker
            std::wstring s = q.complete ? t + L" complete" : L"New: " + t;
            if (!q.complete) {
                if (q.percent >= 0) s += L", " + std::to_wstring(q.percent) + L" percent";
                if (!q.open.empty()) s += L". " + TrimEnd(q.open[0]);
                else if (!q.text.empty() && TrimEnd(q.text[0]) != t) s += L". " + TrimEnd(q.text[0]);
            }
            said.push_back(s);
            stageChanged = true;
            continue;
        }
        if (q.complete && !p->complete) { said.push_back(t + L" complete"); stageChanged = true; continue; }
        for (auto& d : q.done)
            if (!Contains(p->done, d)) { said.push_back(TrimEnd(d) + L", done"); stageChanged = true; }
        for (auto& o : q.open) {
            if (Contains(p->open, o)) continue;
            // the same task with a new count ("Defeat centaurs, 2 of 5" now "3 of 5"): progress
            bool counted = false;
            for (auto& po : p->open)
                if (!CountIn(o).empty() && WithoutCount(po) == WithoutCount(o)) counted = true;
            if (counted) { said.push_back(TrimEnd(o)); continue; }
            said.push_back(L"Next: " + TrimEnd(o));
            stageChanged = true;
        }
        for (auto& x : q.text)
            if (!Contains(p->text, x) && TrimEnd(x) != t) { said.push_back(TrimEnd(x)); stageChanged = true; }
        if (q.percent != p->percent && q.percent >= 0) {
            if (q.percent >= 100) { said.push_back(t + L" complete"); stageChanged = true; }
            else if (q.percent > p->percent && GetTickCount() - lastPercentSay > 4000) {
                lastPercentSay = GetTickCount();
                said.push_back(std::to_wstring(q.percent) + L" percent");
            }
        }
    }
    for (auto& p : prev) {
        bool still = false;
        for (auto& q : now) if (q.title == p.title) still = true;
        if (still || p.complete) continue;
        // gone from the tracker: a heart or event left behind, or a step finished
        if (p.percent >= 0 && p.percent < 100) said.push_back(L"Left " + TrimEnd(p.title) + L", " + std::to_wstring(p.percent) + L" percent done");
        else said.push_back(TrimEnd(p.title) + L" finished");
        stageChanged = true;
    }
    prev = now;
    if (said.empty()) return;
    std::wstring s;
    for (auto& x : said) s += (s.empty() ? L"" : L". ") + x;
    // the scanner follows at once: a picked objective that is no longer one is dropped
    if (stageChanged && g_scanCat == CAT_OBJECTIVES) {
        auto r = ScanResults(CAT_OBJECTIVES);
        bool kept = false;
        for (auto& x : r) if (g_scanHasPick && x.key == g_scanKey) kept = true;
        if (!kept) g_scanHasPick = false;
        s += L". Objectives: " + (r.empty() ? std::wstring(L"none") : std::to_wstring(r.size()));
    }
    Log("tracker changed: %s", Narrow(s).c_str());
    Say(s, false);
}

// In or out of the water, said as it happens; where the player last stood on land is kept for
// Ctrl+End (out of the water).
static void WatchWater() {
    static int last = -1;
    int w = CharInWater(MyCharacter());
    if (w < 0) return;
    Vec3 me;
    auto* mc = MumbleCtx();
    if (w == 0 && MyPos(me) && mc) {
        g_lastLand = me;
        g_lastLandValid = true;
        g_lastLandMap = mc->mapId;
    }
    // (a walk says its own word about water: going round it or swimming across)
    if (last >= 0 && w != last && !g_toLand && !g_walking) Say(w ? L"In the water. Control End gets you out" : L"Out of the water", false);
    last = w;
}

static void PrewarmNames() {
    for (auto& a : AllAgents()) AgentName(a.agent);
}

static void WorldWatch(bool inWorld) {
    static uint32_t mapId;
    static DWORD lastTracker, lastNames, lastGround, worldSince;
    auto* mc = MumbleCtx();
    DWORD now = GetTickCount();
    if (!inWorld || !mc || mc->mapId != mapId) {
        mapId = mc ? mc->mapId : 0;
        worldSince = now;
        WatchTracker(true);
        SaveGround();  // leaving the map (or the world): what was learned is kept
        return;
    }
    if (now - worldSince < 3000) return;  // the map is still coming in
    if (now - lastGround >= 300) { lastGround = now; GroundSample(); }
    static DWORD lastNav;
    if (now - lastNav >= 1000) { lastNav = now; NavWatch(); }
    NavLandPoll();
    if (now - lastNames >= 2000) { lastNames = now; PrewarmNames(); }
    if (now - lastTracker >= 400) { lastTracker = now; WatchTracker(false); LearnSuggestedHeart(); WatchWater(); }
}

static void ReadTracker() {
    std::wstring t = TrackerSummary();
    Say(t.empty() ? L"No objectives shown" : t);
}

// The Story Journal page of the Hero panel, said as a summary when it opens.
static std::wstring JournalSummary(const std::vector<Item>& items) {
    std::wstring current;
    for (auto& it : items) {
        if (it.kind != K_TEXT) continue;
        if (it.label.rfind(L"Currently:", 0) == 0) current = it.label.substr(10);
        else if (!current.empty() && current.find(L',') == std::wstring::npos && it.label.size() > 2 && iswdigit(it.label[0])) {
            current += L", " + it.label;  // "1. Following the Dream, 1325 AE"
            break;
        }
    }
    while (!current.empty() && current[0] == L' ') current.erase(0, 1);
    std::wstring s = L"Story Journal.";
    if (!current.empty()) s += L" Current story: " + current + L".";
    std::wstring step = TrackerSummary();
    if (!step.empty()) s += L" Current step: " + step;
    return s;
}

// ---------------------------------------------------------------- research commands

static size_t ScanRegion(uintptr_t* q, size_t n, uintptr_t vt, uintptr_t* out, int& found, int max) {
    __try {
        for (size_t i = 0; i < n && found < max; ++i)
            if (q[i] == vt) out[found++] = (uintptr_t)(q + i);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return found;
}

// Objects in the game's private memory whose first qword is vt (a class's vtable).
static int FindVtableObjects(uintptr_t vt, uintptr_t* out, int max) {
    MEMORY_BASIC_INFORMATION mbi;
    int found = 0;
    for (uintptr_t p = 0x10000; p < 0x7FFFFFFFFFFF && found < max; p = (uintptr_t)mbi.BaseAddress + mbi.RegionSize) {
        if (!VirtualQuery((void*)p, &mbi, sizeof mbi)) break;
        if (mbi.State != MEM_COMMIT || mbi.Type != MEM_PRIVATE || !(mbi.Protect & PAGE_READWRITE) || (mbi.Protect & PAGE_GUARD)) continue;
        ScanRegion((uintptr_t*)mbi.BaseAddress, mbi.RegionSize / 8, vt, out, found, max);
    }
    return found;
}

static std::string FindFloats(uintptr_t base, size_t len, const float target[3], float tol, int depth, const std::string& path) {
    std::ostringstream o;
    for (size_t off = 0; off + 12 <= len; off += 4) {
        struct { float x[3]; } vv;
        if (!Read(base + off, vv)) continue;
        const float* v = vv.x;
        // any order of the three axes, any sign of the vertical
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 3; ++b)
                if (a != b && fabsf(v[0] - target[a]) < tol && fabsf(v[1] - target[b]) < tol)
                    o << path << "+" << Hex(off) << ": " << v[0] << ", " << v[1] << ", " << v[2] << "\n";
    }
    if (depth > 0)
        for (size_t off = 0; off + 8 <= len; off += 8) {
            uintptr_t p = 0;
            if (Read(base + off, p) && p > 0x10000 && p < 0x7FFFFFFFFFFF && (p & 7) == 0)
                o << FindFloats(p, 0x200, target, tol, depth - 1, path + "+" + Hex(off) + "->");
        }
    return o.str();
}

// The encoded codes at the start of a text control's buffer (before its 0): what it was set from.
static std::vector<wchar_t> LabelCodes(uint32_t label) {
    std::vector<wchar_t> codes;
    uintptr_t b = InstBase(label), buf = 0;
    uint32_t len = 0;
    if (!b || !Read(b + 0x50, buf) || !buf || !Read(b + 0x58, len)) return codes;
    for (uint32_t i = 0; i < len && i < 16; ++i) {
        wchar_t c = 0;
        if (!Read(buf + i * 2, c) || !c) break;
        codes.push_back(c);
    }
    return codes;
}

// Where a word sequence (followed by 0) is found under addr, following pointers.
static void FindWords(uintptr_t addr, size_t len, const std::vector<wchar_t>& w, int depth, const std::string& path,
                      std::ostringstream& o, int& hits, std::unordered_map<uintptr_t, bool>& seen) {
    if (hits > 20 || seen[addr]) return;
    seen[addr] = true;
    for (size_t off = 0; off + (w.size() + 1) * 2 <= len; off += 2) {
        bool match = true;
        for (size_t k = 0; k <= w.size() && match; ++k) {
            wchar_t c = 0;
            if (!Read(addr + off + k * 2, c) || c != (k < w.size() ? w[k] : 0)) match = false;
        }
        if (match) { o << "  inline " << path << "+" << Hex(off) << "\n"; ++hits; }
    }
    for (size_t off = 0; off + 8 <= len; off += 8) {
        uintptr_t p = 0;
        if (!Read(addr + off, p) || p < 0x10000 || p > 0x7FFFFFFFFFFF || (p & 1)) continue;
        bool match = true;
        for (size_t k = 0; k <= w.size() && match; ++k) {
            wchar_t c = 0;
            if (!Read(p + k * 2, c) || c != (k < w.size() ? w[k] : 0)) match = false;
        }
        if (match) { o << "  pointer " << path << "+" << Hex(off) << "\n"; ++hits; }
        else if (depth > 0 && (p & 7) == 0) FindWords(p, 0x200, w, depth - 1, path + "+" + Hex(off) + "->", o, hits, seen);
    }
}

// A character's own name: its encoded name at +0x140, decoded by the game (asynchronously: empty
// on the very first ask, there from then on).
// Any agent's name, as its nameplate shows it: the agent's view (AvBase, from the AgentView call)
// gives its encoded name through its vtable +0xa0 (Ui\Widgets\AgentStatus\AsName does the same).
// Characters near or far, creatures and usable objects alike. Main thread only.
typedef uintptr_t(__fastcall* AgentView_t)(uintptr_t agent);
typedef const wchar_t*(__fastcall* CodedName_t)(uintptr_t view);

static const wchar_t* CodedAgentName(uintptr_t agent) {
    __try {
        uintptr_t view = ((AgentView_t)(g_base + rva::AgentView))(agent);
        if (!view) return nullptr;
        uintptr_t vt = *(uintptr_t*)view;
        return ((CodedName_t)(*(uintptr_t*)(vt + 0xa0)))(view);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

// ---------------------------------------------------------------- the game's own route finding
// The map layout context (collection +0x1b0, vtable rva 0x22e4960) answers, at vtable +0xa8, the
// navigation node nearest a position, and at +0xb0 runs MlCliNavigationPath's A* search between
// two positions: it fills an Arena array {+8 data, +0x10 capacity, +0x14 count, +0x18 growth} with
// the links of the route from the destination back to the start, and gives the start node. A
// node's position comes from its vtable +0x30 (a float[3]); a link's two nodes from +0x18 / +0x20.
namespace navoff {
const uintptr_t context = 0x1b0;
const uintptr_t ctxVtable = 0x22e4960, findPathFn = 0x13f9830;
const uintptr_t vtNearestNode = 0xa8, vtFindPath = 0xb0;
const uintptr_t nodePos = 0x30, linkA = 0x18, linkB = 0x20;
}  // namespace navoff

struct ArenaArray { uint16_t heap, flags; uint32_t pad; void** data; uint32_t capacity, count, growth, pad2; };

typedef uintptr_t(__fastcall* NearestNode_t)(uintptr_t ctx, const float* pos);
typedef void(__fastcall* FindPath_t)(uintptr_t ctx, const float* start, const float* dest, ArenaArray* out, uintptr_t* outStart);
typedef const float*(__fastcall* NodePos_t)(uintptr_t node);
typedef uintptr_t(__fastcall* LinkNode_t)(uintptr_t link);

static uintptr_t NavContext() {
    uintptr_t c = ContextCollection(), ml = 0, vt = 0, fn = 0;
    if (!c || !Read(c + navoff::context, ml) || !ml || !Read(ml, vt) || vt != g_base + navoff::ctxVtable) return 0;
    if (!Read(vt + navoff::vtFindPath, fn) || fn != g_base + navoff::findPathFn) return 0;
    return ml;
}

static bool NodePos(uintptr_t node, Vec3& p) {
    __try {
        uintptr_t vt = *(uintptr_t*)node;
        const float* f = ((NodePos_t)(*(uintptr_t*)(vt + navoff::nodePos)))(node);
        if (!f) return false;
        p = {f[0], f[1], f[2]};
        return std::isfinite(p.x);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static uintptr_t LinkNode(uintptr_t link, uintptr_t slot) {
    __try {
        uintptr_t vt = *(uintptr_t*)link;
        return ((LinkNode_t)(*(uintptr_t*)(vt + slot)))(link);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static uintptr_t NearestNavNode(uintptr_t ctx, const Vec3& p) {
    __try {
        uintptr_t vt = *(uintptr_t*)ctx;
        return ((NearestNode_t)(*(uintptr_t*)(vt + navoff::vtNearestNode)))(ctx, &p.x);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static bool CallFindPath(uintptr_t ctx, const Vec3& a, const Vec3& b, ArenaArray* arr, uintptr_t* start) {
    __try {
        uintptr_t vt = *(uintptr_t*)ctx;
        ((FindPath_t)(*(uintptr_t*)(vt + navoff::vtFindPath)))(ctx, &a.x, &b.x, arr, start);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// The route from a to b as node positions (start first), through the game's navigation graph;
// empty when there is none. The array gets room enough up front, so the game never reallocates it.
static std::vector<Vec3> FindRoute(const Vec3& a, const Vec3& b) {
    std::vector<Vec3> out;
    uintptr_t ctx = NavContext();
    if (!ctx) return out;
    static void* buf[4096];
    ArenaArray arr{};
    arr.data = buf;
    arr.capacity = 4096;
    arr.growth = 16;
    uintptr_t start = 0;
    if (!CallFindPath(ctx, a, b, &arr, &start) || arr.data != buf || arr.count > arr.capacity) return out;
    // links from the destination back to the start: walk them from the start node forward
    uintptr_t node = start;
    Vec3 p;
    if (node && NodePos(node, p)) out.push_back(p);
    for (int i = (int)arr.count - 1; i >= 0; --i) {
        uintptr_t link = (uintptr_t)buf[i];
        uintptr_t na = LinkNode(link, navoff::linkA), nb = LinkNode(link, navoff::linkB);
        uintptr_t next = na == node ? nb : na;
        if (!next || !NodePos(next, p)) break;
        out.push_back(p);
        node = next;
    }
    return out;
}

// The map layout's record of a point of interest (MlConst: lookup by id; PoiInt calls it so).
typedef uintptr_t(__fastcall* MapLayoutPoi_t)(uint32_t id, uintptr_t zero);
static const uintptr_t kMapLayoutPoiFn = 0x13fa720;
static uintptr_t MapLayoutPoi(uint32_t id) {
    if (!id || !g_addrOk) return 0;
    __try { return ((MapLayoutPoi_t)(g_base + kMapLayoutPoiFn))(id, 0); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// The game's text by id (what AsName does with `mov ecx, id; call TextGet`): its coded string.
typedef const wchar_t*(__fastcall* TextGet_t)(uint32_t id);
static const uintptr_t kTextGetFn = 0x10dcf50;
static const wchar_t* CodedTextById(uint32_t id) {
    __try { return ((TextGet_t)(g_base + kTextGetFn))(id); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

static std::wstring TextById(uint32_t id) {
    if (!id || !g_addrOk) return L"";
    const wchar_t* coded = CodedTextById(id);
    return coded ? CleanText(DecodeGameString((uintptr_t)coded)) : L"";
}

// The map layout's content tree: the context (collection +0x1b0) has groups (vtable +0x18 count,
// +0x20 get), each group a list of regions (+0x30 array, +0x38 count), each region its maps
// (same), each map its points of interest (+0x70 array, +0x78 count). A record's +0x30 is its
// definition, whose +0x28 is its id (the map id for a map, the POI id for a point); a point's +0x28
// is its name record (content type 0x116, text id at +0x30) and +0x4c its continent position.
typedef uint32_t(__fastcall* MlCount_t)(uintptr_t ctx);
typedef uintptr_t(__fastcall* MlGet_t)(uintptr_t ctx, uint32_t i);
static uint32_t MlGroupCount(uintptr_t ctx) {
    __try { uintptr_t vt = *(uintptr_t*)ctx; return ((MlCount_t)(*(uintptr_t*)(vt + 0x18)))(ctx); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
static uintptr_t MlGroup(uintptr_t ctx, uint32_t i) {
    __try { uintptr_t vt = *(uintptr_t*)ctx; return ((MlGet_t)(*(uintptr_t*)(vt + 0x20)))(ctx, i); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static std::vector<uintptr_t> MlChildren(uintptr_t rec, uintptr_t arrOff, uintptr_t countOff) {
    std::vector<uintptr_t> out;
    uintptr_t arr = 0;
    uint32_t n = 0;
    if (!rec || !Read(rec + arrOff, arr) || !arr || !Read(rec + countOff, n) || n > 5000) return out;
    for (uint32_t i = 0; i < n; ++i) {
        uintptr_t c = 0;
        if (Read(arr + i * 8ull, c) && c) out.push_back(c);
    }
    return out;
}

static uint32_t MlId(uintptr_t rec) {
    uintptr_t d = 0;
    uint32_t id = 0;
    return (rec && Read(rec + 0x30, d) && d && Read(d + 0x28, id)) ? id : 0;
}

static std::wstring MlName(uintptr_t rec) {
    uintptr_t nameObj = 0;
    uint32_t type = 0, textId = 0;
    if (!rec || !Read(rec + 0x28, nameObj) || !nameObj || !Read(nameObj + 0x10, type) || type != 0x116 || !Read(nameObj + 0x30, textId)) return L"";
    return TextById(textId);
}

// The map layout record of the map the player is on: the smallest map whose continent rectangle
// (+0xb0: x1, y1, x2, y2) holds the player's continent position (MumbleLink).
struct MlRect { float x1, y1, x2, y2; };
static uintptr_t MlCurrentMap(MlRect* rectOut = nullptr) {
    auto* mc = MumbleCtx();
    uintptr_t c = ContextCollection(), ctx = 0, best = 0;
    if (!mc || !c || !Read(c + navoff::context, ctx) || !ctx) return 0;
    float px = mc->playerX, py = mc->playerY, bestArea = 1e30f;
    MlRect bestRect{};
    uint32_t groups = MlGroupCount(ctx);
    for (uint32_t g = 0; g < groups && g < 64; ++g)
        for (uintptr_t floor : MlChildren(MlGroup(ctx, g), 0x30, 0x38))
            for (uintptr_t region : MlChildren(floor, 0x30, 0x38))
                for (uintptr_t map : MlChildren(region, 0x30, 0x38)) {
                    MlRect r;
                    if (!Read(map + 0xb0, r) || !(px >= r.x1 && px <= r.x2 && py >= r.y1 && py <= r.y2)) continue;
                    float area = (r.x2 - r.x1) * (r.y2 - r.y1);
                    if (area > 0 && area < bestArea) { bestArea = area; best = map; bestRect = r; }
                }
    if (rectOut) *rectOut = bestRect;
    return best;
}

// A point of interest's name: its entry (+0x30) gives an id for the map layout's record (content
// type 0x120), whose +0x28 is its name (content type 0x116) holding the text id at +0x30.
static std::wstring PoiName(uintptr_t entry) {
    uintptr_t d = 0, rec = 0, nameObj = 0;
    uint32_t id = 0, recType = 0, nameType = 0, textId = 0;
    if (!Read(entry + 0x30, d) || !d || !Read(d + 0x14, id)) return L"";
    rec = MapLayoutPoi(id);
    if (!rec || !Read(rec + 0x10, recType) || recType != 0x120 || !Read(rec + 0x28, nameObj) || !nameObj) return L"";
    if (!Read(nameObj + 0x10, nameType) || nameType != 0x116 || !Read(nameObj + 0x30, textId)) return L"";
    return TextById(textId);
}

static int ScanFloatPair(const float* f, size_t n, float x, float y, uintptr_t* out, int max) {
    int k = 0;
    __try {
        for (size_t i = 0; i + 1 < n && k < max; ++i)
            if (fabsf(f[i] - x) < 0.6f && fabsf(f[i + 1] - y) < 0.6f) out[k++] = (uintptr_t)(f + i);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return k;
}

// Research (run on the pipe thread, it takes seconds): every place in the game's private read-write
// memory holding the float pair x, y.
static std::string MemFloat2(const std::string& line) {
    std::istringstream in(line);
    std::string cmd;
    float x = 0, y = 0;
    in >> cmd >> x >> y;
    std::ostringstream o;
    int found = 0;
    MEMORY_BASIC_INFORMATION mbi;
    for (uintptr_t a = 0x10000; a < 0x7fffffff0000 && found < 40; a = (uintptr_t)mbi.BaseAddress + mbi.RegionSize) {
        if (!VirtualQuery((void*)a, &mbi, sizeof mbi)) break;
        if (mbi.State != MEM_COMMIT || mbi.Type != MEM_PRIVATE || mbi.Protect != PAGE_READWRITE) continue;
        uintptr_t hits[40];
        int k = ScanFloatPair((const float*)mbi.BaseAddress, mbi.RegionSize / 4, x, y, hits, 40 - found);
        for (int i = 0; i < k; ++i) o << Hex(hits[i]) << "\n";
        found += k;
    }
    o << found << " found";
    return o.str();
}

static uintptr_t SafeAgentView(uintptr_t agent) {
    __try { return ((AgentView_t)(g_base + rva::AgentView))(agent); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static std::wstring AgentName(uintptr_t agent) {
    if (!agent || !g_addrOk) return L"";
    const wchar_t* coded = CodedAgentName(agent);
    if (!coded) return L"";
    return CleanText(DecodeGameString((uintptr_t)coded));
}

// Creatures without their own name use their kind's: character +0x78 > +0xc8.
static const uintptr_t kCharName = 0x140;
static std::wstring CharacterName(uintptr_t ch) {
    uintptr_t p = 0, def = 0;
    if (!ch) return L"";
    if (Read(ch + kCharName, p) && p) {
        std::wstring n = CleanText(DecodeGameString(p));
        if (!n.empty()) return n;
    }
    if (Read(ch + 0x78, def) && def && Read(def + 0xc8, p) && p) return CleanText(DecodeGameString(p));
    return L"";
}

// A usable object's name: inline in the gadget (agent +0x10 is the gadget's interface, 0x30 in).
static std::wstring GadgetName(uintptr_t agent) {
    uintptr_t gi = 0;
    uint32_t type = 0;
    if (!agent || !Read(agent + 0x8, type) || type != 10 || !Read(agent + 0x10, gi) || !gi) return L"";
    return CleanText(DecodeGameString(gi - 0x30 + 0x25c));
}

static std::string WorldCommand(const std::string& cmd, std::istringstream& in) {
    std::ostringstream o;
    if (cmd == "names") {
        // every character's own name (decoded) next to its nameplate's
        Snapshot s;
        s.Take();
        auto plates = ReadNameplates(s);
        uintptr_t cc = CharClient(), arr = 0;
        uint32_t n = 0;
        Read(cc + ctxoff::charArray, arr);
        Read(cc + ctxoff::charCount, n);
        int shown = 0, same = 0, diff = 0, missing = 0;
        for (uint32_t i = 0; i < n && i < 200000; ++i) {
            uintptr_t ch = 0, agent = 0;
            if (!Read(arr + i * 8, ch) || !ch || !Read(ch + ctxoff::charAgent, agent)) continue;
            std::wstring own = CharacterName(ch);
            auto pl = plates.find(agent);
            std::wstring plate = pl != plates.end() ? pl->second.name : L"";
            if (own.empty()) ++missing; else if (plate.empty() || plate == own) ++same; else ++diff;
            if (shown++ < 40) o << i << ": " << Narrow(own) << " | plate " << Narrow(plate) << "\n";
        }
        o << "same or no plate " << same << ", different " << diff << ", not decoded yet " << missing;
        return o.str();
    }
    if (cmd == "namesrc") {
        // for a few nameplates: the label's codes and where the same codes sit in its character
        int max = 3, depth = 2;
        std::string only;
        in >> max >> depth;
        std::getline(in, only);
        while (!only.empty() && only[0] == ' ') only.erase(0, 1);
        Snapshot s;
        s.Take();
        uintptr_t cc = CharClient(), arr = 0;
        Read(cc + ctxoff::charArray, arr);
        int done = 0;
        for (auto& kv : ReadNameplates(s)) {
            if (done >= max || !kv.second.label) continue;
            if (!only.empty() && Narrow(kv.second.name) != only) continue;
            uintptr_t chk = 0;
            uint32_t aid = 0;
            Read(kv.first + 0xc, aid);
            if (only.empty() && Read(arr + aid * 8, chk) && chk && !CharacterName(chk).empty()) continue;  // already named
            auto codes = LabelCodes(kv.second.label);
            uint32_t type = 0, agentId = 0;
            Read(kv.first + kAgentType, type);
            Read(kv.first + 0xc, agentId);
            o << Narrow(kv.second.name) << " agent " << Hex(kv.first) << " type " << type << " id " << agentId << " codes";
            for (wchar_t c : codes) o << " " << Hex((uint16_t)c);
            o << "\n";
            // the name is the template's argument: the codes after the first 2, up to the next 1 or 2
            auto two = std::find(codes.begin(), codes.end(), (wchar_t)2);
            if (two != codes.end()) {
                std::vector<wchar_t> arg;
                for (auto it = two + 1; it != codes.end() && *it != 1 && *it != 2; ++it) arg.push_back(*it);
                if (!arg.empty()) codes = arg;
            }
            // a template of its own ("... 10d <name>"): the innermost part
            auto sep = std::find(codes.rbegin(), codes.rend(), (wchar_t)0x10d);
            if (sep != codes.rend()) codes = std::vector<wchar_t>(sep.base(), codes.end());
            o << "  searching";
            for (wchar_t c : codes) o << " " << Hex((uint16_t)c);
            o << "\n";
            if (codes.empty()) continue;
            int hits = 0;
            std::unordered_map<uintptr_t, bool> seen;
            FindWords(kv.first, 0x200, codes, depth, "agent", o, hits, seen);
            uintptr_t ch = 0;
            if (type == 0 && Read(arr + agentId * 8, ch) && ch) FindWords(ch, 0xb08, codes, depth, "char", o, hits, seen);
            uintptr_t gi = 0;
            if (type == 10 && Read(kv.first + 0x10, gi) && gi) FindWords(gi - 0x30, 0x600, codes, depth, "gadget", o, hits, seen);
            // a two-word code is a string id: ((w0 & 0x7fff) - 0x100) * 0x7f00 + (w1 - 0x100)
            if (codes.size() >= 2 && codes[0] >= 0x8100) {
                uint32_t sid = ((codes[0] & 0x7fff) - 0x100) * 0x7f00 + (codes[1] - 0x100);
                o << "  string id " << Hex(sid) << "\n";
                std::function<void(uintptr_t, size_t, int, std::string)> findDword = [&](uintptr_t a, size_t len, int depth, std::string path) {
                    for (size_t off = 0; off + 4 <= len; off += 4) {
                        uint32_t v = 0;
                        if (Read(a + off, v) && v == sid) o << "  dword " << path << "+" << Hex(off) << "\n";
                    }
                    if (depth <= 0) return;
                    for (size_t off = 0; off + 8 <= len; off += 8) {
                        uintptr_t p = 0;
                        if (Read(a + off, p) && p > 0x10000 && p < 0x7FFFFFFFFFFF && (p & 7) == 0)
                            findDword(p, 0x180, depth - 1, path + "+" + Hex(off) + "->");
                    }
                };
                findDword(kv.first, 0x200, 2, "agent");
                if (ch) findDword(ch, 0xb08, 2, "char");
            }
            ++done;
        }
        return o.str();
    }
    if (cmd == "ctx") {
        uintptr_t c = ContextCollection(), cc = CharClient(), me = 0, arr = 0;
        uint32_t n = 0;
        Read(cc + ctxoff::controlled, me);
        Read(cc + ctxoff::charArray, arr);
        Read(cc + ctxoff::charCount, n);
        uintptr_t agent = 0;
        Read(me + ctxoff::charAgent, agent);
        o << "collection " << Hex(c) << " charclient " << Hex(cc) << " me " << Hex(me) << " my agent " << Hex(agent)
          << " characters " << Hex(arr) << " x" << n;
    } else if (cmd == "chars") {
        uintptr_t cc = CharClient(), arr = 0;
        uint32_t n = 0;
        Read(cc + ctxoff::charArray, arr);
        Read(cc + ctxoff::charCount, n);
        for (uint32_t i = 0; i < n && i < 100000; ++i) {
            uintptr_t ch = 0, agent = 0;
            if (!Read(arr + i * 8, ch) || !ch) continue;
            Read(ch + ctxoff::charAgent, agent);
            o << "agent " << i << " char " << Hex(ch) << " agent@ " << Hex(agent) << " attitude " << AttitudeToward(agent) << "\n";
        }
    } else if (cmd == "walkto") {
        // walkto x y height (meters): an auto walk to that spot, as if picked in the scanner
        float x = 0, y = 0, up = 0;
        in >> x >> y >> up;
        ScanResult r{0xFEEDu, L"Test spot", {x / 0.0254f, y / 0.0254f, -up / 0.0254f}, 0, L""};
        StartWalkTo(r);
        o << "walking to " << x << ", " << y << ", height " << up;
    } else if (cmd == "walkstate") {
        Vec3 me{};
        MyPos(me);
        o << (g_walking ? "walking to " + Narrow(g_walkName) : std::string("not walking")) << " | at " << me.x * 0.0254f << ", " << me.y * 0.0254f
          << ", height " << -me.z * 0.0254f; } else if (cmd == "scan") {
        int cat = CAT_ENEMIES;
        in >> cat;
        Vec3 me{};
        MyPos(me);
        auto r = ScanResults(cat);
        o << Narrow(kCategoryNames[cat % CAT_COUNT]) << ": " << r.size() << "\n";
        for (auto& x : r)
            o << x.key << " " << Narrow(x.name) << " | " << Narrow(Where(me, x.pos)) << " | " << Narrow(x.detail) << "\n";
    } else if (cmd == "tracker") {
        for (auto& l : TrackerItems()) o << (l.task ? "task " : "line ") << (l.done ? "done " : "") << Narrow(l.text) << "\n";
        o << "title: " << Narrow(TrackerTitle()) << "\nsummary: " << Narrow(TrackerSummary()) << "\nquest lines:\n";
        for (auto& q : QuestLines()) o << "  " << Narrow(QuestDetail(q)) << "\n";
    } else if (cmd == "objplaces") {
        // each objective place marker with the characters within 20 m of it
        uintptr_t cc = CharClient(), arr = 0;
        uint32_t n = 0;
        Read(cc + ctxoff::charArray, arr);
        Read(cc + ctxoff::charCount, n);
        for (auto& op : ScanObjectivePlaces(ActiveQuestLines())) {
            auto& pl = op.r;
            uint32_t cat = 0, def = 0, pid = 0;
            uintptr_t d = 0;
            Read(pl.key + 0x64, cat);
            Read(pl.key + 0x14, pid);
            if (Read(pl.key + 0x30, d) && d) Read(d + 0x14, def);
            o << Hex(pl.key) << " cat " << cat << " id " << pid << " def " << def << " " << Narrow(pl.name) << " at " << pl.pos.x << "," << pl.pos.y << "," << pl.pos.z << "\n";
            for (uint32_t i = 0; i < n && i < 200000; ++i) {
                uintptr_t ch = 0, agent = 0;
                Vec3 p;
                if (!Read(arr + i * 8, ch) || !ch || !Read(ch + ctxoff::charAgent, agent) || !AgentPos(agent, p)) continue;
                float d = DistMeters(pl.pos, p);
                if (d < 80) o << "   " << Narrow(AgentName(agent)) << " " << d << " m, dz " << (pl.pos.z - p.z) * 0.0254f << "\n";
            }
        }
    } else if (cmd == "avvt") {
        // the agent view of character n: its vtable and slots (rvas)
        uint32_t idx = 0;
        in >> idx;
        uintptr_t cc = CharClient(), arr = 0, ch = 0, agent = 0;
        Read(cc + ctxoff::charArray, arr);
        if (!Read(arr + idx * 8ull, ch) || !ch || !Read(ch + ctxoff::charAgent, agent)) return "no character";
        uintptr_t view = SafeAgentView(agent);
        uintptr_t vt = 0;
        if (!view || !Read(view, vt)) return "no view";
        o << "view " << Hex(view) << " vt " << Hex(vt - g_base) << "\n";
        for (int s = 0; s < 64; ++s) {
            uintptr_t f = 0;
            Read(vt + s * 8, f);
            o << Hex(s * 8) << " " << Hex(f - g_base) << "\n";
        }
    } else if (cmd == "nav") {
        // the game's route from here to scanner category N's first result
        int cat = CAT_OBJECTIVES;
        in >> cat;
        Vec3 me{};
        MyPos(me);
        uintptr_t ctx = NavContext();
        {
            uintptr_t c = ContextCollection(), ml = 0, vt = 0;
            Read(c + navoff::context, ml);
            Read(ml, vt);
            o << "collection+1b0 " << Hex(ml) << " vtable rva " << Hex(vt - g_base) << "\n";
        }
        o << "nav context " << Hex(ctx) << " me " << me.x << "," << me.y << "," << me.z << "\n";
        if (!ctx) return o.str();
        {
            auto* mc = MumbleCtx();
            Vec3 tries[] = {me,
                            {me.x * 0.0254f, me.y * 0.0254f, me.z * 0.0254f},
                            {mc ? mc->playerX : 0, mc ? mc->playerY : 0, 0},
                            {me.x, -me.y, me.z},
                            {me.x, me.z, me.y},
                            {g_mumble ? g_mumble->avatarPosition[0] : 0, g_mumble ? g_mumble->avatarPosition[1] : 0, g_mumble ? g_mumble->avatarPosition[2] : 0}};
            for (auto& t : tries) {
                uintptr_t tn = NearestNavNode(ctx, t);
                Vec3 tp{};
                o << "try " << t.x << "," << t.y << "," << t.z << " -> " << Hex(tn);
                if (tn && NodePos(tn, tp)) o << " at " << tp.x << "," << tp.y << "," << tp.z;
                o << "\n";
            }
        }
        uintptr_t n = NearestNavNode(ctx, me);
        Vec3 np{};
        o << "nearest node " << Hex(n);
        if (n && NodePos(n, np)) o << " at " << np.x << "," << np.y << "," << np.z << " (" << DistMeters(me, np) << " m)";
        o << "\n";
        auto r = ScanResults(cat);
        if (r.empty()) return o.str() + "no target";
        o << "to " << Narrow(r[0].name) << " " << DistMeters(me, r[0].pos) << " m\n";
        auto route = FindRoute(me, r[0].pos);
        o << route.size() << " points\n";
        for (auto& p : route) o << "  " << p.x << "," << p.y << "," << p.z << " (" << DistMeters(me, p) << " m from me)\n";
    } else if (cmd == "ground") {
        // the ground memory: how much is known, and the route to the scanner's pick
        Vec3 me{};
        MyPos(me);
        {
            std::lock_guard<std::recursive_mutex> lk(g_groundLock);
            size_t land = 0, water = 0, linked = 0, blocked = 0, exits = 0;
            for (auto& e : g_ground) {
                land += e.second.land > 0;
                water += IsWater(&e.second);
                linked += e.second.links != 0;
                blocked += e.second.blocked != 0;
                exits += (e.second.flags & GF_EXIT) != 0;
            }
            o << "map " << g_groundMap << ": " << g_ground.size() << " cells, " << land << " land, " << water << " water, " << linked
              << " walked across, " << blocked << " blocked, " << exits << " exits, " << g_groundLast.size() << " characters followed\n";
            const GCell* c = FindCell(CellOf(me.x), CellOf(me.y));
            if (c) o << "here: land " << c->land << " water " << c->water << " height " << -c->z * 0.0254f << " links " << (int)c->links << " blocked " << (int)c->blocked << "\n";
        }
        ScanResult r;
        if (CurrentResult(r)) {
            bool partial;
            float cost;
            int wc = 0;
            DWORD t0 = GetTickCount();
            auto route = PlanRoute(me, r.pos, partial, cost, &wc);
            o << "route to " << Narrow(r.name) << " (" << DistMeters(me, r.pos) << " m straight): " << route.size() << " legs, cost " << cost << ", " << wc
              << " water cells, " << (GetTickCount() - t0) << " ms" << (partial ? ", part way" : "") << "\n";
            for (auto& p : route) o << "  " << p.x * 0.0254f << "," << p.y * 0.0254f << " height " << -p.z * 0.0254f << " (" << DistMeters(me, p) << " m from me)\n";
        }
    } else if (cmd == "water") {
        Vec3 me{};
        MyPos(me);
        o << "in water " << CharInWater(MyCharacter()) << " at " << me.x << "," << me.y << "," << me.z;
    } else if (cmd == "instprobe") {
        // a frame's object: every pointer in it read as coded text
        uint32_t id = 0;
        in >> id;
        uintptr_t f = FramePtr(id), inst = 0;
        if (!f || !Read(f + 0x228, inst) || !inst) return "no object";
        for (int pass = 0; pass < 2; ++pass) {
            std::ostringstream t;
            for (uintptr_t off = 0; off < 0x200; off += 8) {
                uintptr_t p = 0;
                if (!Read(inst + off, p) || p < 0x10000 || (p >> 47)) continue;
                std::wstring s = DecodeAt(p);
                if (!s.empty()) t << "+" << Hex(off) << " \"" << Narrow(s) << "\"\n";
            }
            if (pass == 1) o << t.str();
            else Sleep(150);
        }
    } else if (cmd == "myview") {
        uintptr_t t = AgentViewTable(), arr = 0, me = MyAgent(), view = 0, cc = CharClient(), ch = 0;
        uint32_t id = 0, n = 0;
        Read(t + 8, arr);
        Read(t + 0x14, n);
        Read(me + 0xc, id);
        Read(arr + id * 8ull, view);
        Read(cc + ctxoff::controlled, ch);
        o << "table " << Hex(t ? t - g_base : 0) << " arr " << Hex(arr) << " n " << n << " my id " << id << " agent " << Hex(me)
          << " char " << Hex(ch) << " view " << Hex(view) << " AgentView() " << Hex(SafeAgentView(me)) << "\n";
        for (uint32_t off = 0; off < 0x1000; off += 4) {
            uintptr_t q = 0;
            uint32_t d = 0;
            if (Read(view + off, q) && (q == me || q == ch)) o << "+" << Hex(off) << " -> " << (q == me ? "agent" : "char") << "\n";
            if (Read(view + off, d) && d == id) o << "+" << Hex(off) << " = id\n";
            uintptr_t sub = 0;
            if (off % 8 == 0 && Read(view + off, sub) && sub > 0x10000 && !(sub >> 47))
                for (uint32_t k = 0; k < 0x100; k += 8)
                    if (Read(sub + k, q) && q == me) o << "+" << Hex(off) << " -> +" << Hex(k) << " -> agent\n";
        }
    } else if (cmd == "agents") {
        // every agent that is not a character, nearest first: type, name, distance
        int wantType = -1;
        in >> wantType;
        Vec3 me{};
        MyPos(me);
        auto all = AllAgents();
        std::map<uint32_t, int> hist;
        struct Row { float d; std::string s; };
        std::vector<Row> rows;
        for (auto& a : all) {
            hist[a.type]++;
            if (a.type == 0 || (wantType >= 0 && (int)a.type != wantType)) continue;
            Vec3 p;
            if (!AgentPos(a.agent, p)) continue;
            float d = DistMeters(me, p);
            std::ostringstream s;
            s << a.id << " " << Hex(a.agent) << " type " << a.type << " " << Narrow(AgentName(a.agent)) << " " << (int)d << " m";
            rows.push_back({d, s.str()});
        }
        std::sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) { return x.d < y.d; });
        {
            uintptr_t t = AgentViewTable(), arr = 0;
            uint32_t n = 0, views = 0, bad = 0;
            Read(t + 8, arr);
            Read(t + 0x14, n);
            for (uint32_t i = 0; i < n; ++i) {
                uintptr_t v = 0, vt = 0;
                if (!Read(arr + i * 8ull, v) || !v) continue;
                ++views;
                uintptr_t a = ViewAgent(v);
                uint32_t id = 0;
                if (!a || !Read(a + 0xc, id) || id != i) {
                    if (bad++ < 5) { Read(v, vt); o << "view " << i << " vt " << Hex(vt - g_base) << " agent " << Hex(a) << " id " << id << "\n"; }
                }
            }
            o << views << " views, " << bad << " without their agent\n";
        }
        o << all.size() << " agents; types:";
        for (auto& kv : hist) o << " " << kv.first << "x" << kv.second;
        o << "\n";
        for (size_t i = 0; i < rows.size() && i < 80; ++i) o << rows[i].s << "\n";
    } else if (cmd == "mltree") {
        // the map layout tree: groups, regions, maps (id, name, POI count); POIs of map N
        uint32_t want = 0;
        in >> want;
        uintptr_t c = ContextCollection(), ctx = 0;
        Read(c + navoff::context, ctx);
        uint32_t groups = MlGroupCount(ctx);
        o << groups << " groups\n";
        for (int pass = 0; pass < 2; ++pass) {
            std::ostringstream t;
            for (uint32_t g = 0; g < groups && g < 64; ++g) {
                uintptr_t grp = MlGroup(ctx, g);
                for (uintptr_t floor : MlChildren(grp, 0x30, 0x38))
                for (uintptr_t region : MlChildren(floor, 0x30, 0x38)) {
                    if (!want) t << "group " << g << " region " << MlId(region) << " " << Narrow(MlName(region)) << "\n";
                    for (uintptr_t map : MlChildren(region, 0x30, 0x38)) {
                        auto pois = MlChildren(map, 0x70, 0x78);
                        if (!want || MlId(map) == want) t << "  map " << MlId(map) << " " << Narrow(MlName(map)) << " pois " << pois.size() << " rec " << Hex(map) << "\n";
                        if (MlId(map) == want)
                            for (uintptr_t p : pois) {
                                struct { float x, y; } pos{};
                                Read(p + 0x4c, pos);
                                t << "    poi " << MlId(p) << " " << Narrow(MlName(p)) << " at " << pos.x << "," << pos.y << " rec " << Hex(p) << "\n";
                            }
                    }
                }
            }
            if (pass == 1) o << t.str();
            else Sleep(150);  // names decode
        }
    } else if (cmd == "mlmap") {
        // the current map's record and its lists
        for (int pass = 0; pass < 2; ++pass) {
            std::ostringstream t;
            MlRect rc{};
            uintptr_t map = MlCurrentMap(&rc);
            auto* mc = MumbleCtx();
            t << "map " << Hex(map) << " rect " << rc.x1 << "," << rc.y1 << " - " << rc.x2 << "," << rc.y2 << " player " << (mc ? mc->playerX : 0) << "," << (mc ? mc->playerY : 0) << "\n";
            for (uintptr_t off = 0x50; off <= 0x90; off += 0x10) {
                auto list = MlChildren(map, off, off + 8);
                t << "list +" << Hex(off) << " x" << list.size() << "\n";
                for (size_t i = 0; i < list.size() && i < 60; ++i) {
                    uintptr_t p = list[i];
                    uint32_t type = 0;
                    struct { float x, y; } pos{};
                    Read(p + 0x10, type);
                    Read(p + 0x4c, pos);
                    t << "   type " << Hex(type) << " id " << MlId(p) << " \"" << Narrow(MlName(p)) << "\" at " << pos.x << "," << pos.y << " rec " << Hex(p) << "\n";
                }
            }
            if (pass == 1) o << t.str();
            else Sleep(200);
        }
    } else if (cmd == "textid") {
        std::string a;
        in >> a;
        uint32_t id = (uint32_t)strtoul(a.c_str(), nullptr, 16);
        TextById(id);
        Sleep(50);
        o << "text " << Hex(id) << ": \"" << Narrow(TextById(id)) << "\"";
    } else if (cmd == "mlpoi") {
        // the map layout's record of POI entry i (0x13fa720(id, 0)): its address, to peek
        uint32_t idx = 0;
        in >> idx;
        uintptr_t coll = ContextCollection(), poi = 0, arr = 0, e = 0, d = 0;
        uint32_t id = 0;
        Read(coll + poioff::context, poi);
        Read(poi + poioff::array, arr);
        Read(arr + idx * 8ull, e);
        if (Read(e + 0x30, d) && d) Read(d + 0x14, id);
        uintptr_t ml = MapLayoutPoi(id);
        o << "poi id " << id << " map layout poi " << Hex(ml);
    } else if (cmd == "poiprobe") {
        // try every pointer in POI entry i, its definition and what that points to, as coded text
        uint32_t idx = 0;
        in >> idx;
        uintptr_t coll = ContextCollection(), poi = 0, arr = 0, e = 0;
        Read(coll + poioff::context, poi);
        Read(poi + poioff::array, arr);
        Read(arr + idx * 8ull, e);
        std::function<void(uintptr_t, int, const std::string&)> probe = [&](uintptr_t base, int depth, const std::string& path) {
            for (uintptr_t off = 0; off < 0x90; off += 8) {
                uintptr_t p = 0;
                if (!Read(base + off, p) || p < 0x10000 || (p >> 47)) continue;
                std::wstring t = DecodeGameString(p);
                if (!t.empty()) o << path << "+" << Hex(off) << " -> \"" << Narrow(t) << "\"\n";
                if (depth > 0) probe(p, depth - 1, path + "+" + Hex(off) + "->");
            }
        };
        o << "entry " << Hex(e) << "\n";
        probe(e, 2, "");
    } else if (cmd == "pois") {
        uintptr_t coll = ContextCollection(), poi = 0, arr = 0;
        uint32_t n = 0;
        Read(coll + poioff::context, poi);
        Read(poi + poioff::array, arr);
        Read(poi + poioff::count, n);
        o << "poi context " << Hex(poi) << " x" << n << "\n";
        for (uint32_t i = 0; i < n && i < 400; ++i) {
            uintptr_t e = 0, d = 0;
            struct { float x, y; } c{};
            uint32_t type = 0, id = 0;
            Read(arr + i * 8, e);
            Read(e + poioff::pos, c);
            Read(e + poioff::type, type);
            if (Read(e + 0x30, d) && d) Read(d + 0x14, id);
            PoiName(e);
        }
        Sleep(100);
        for (uint32_t i = 0; i < n && i < 400; ++i) {
            uintptr_t e = 0, d = 0;
            struct { float x, y; } c{};
            uint32_t type = 0, id = 0;
            Read(arr + i * 8, e);
            Read(e + poioff::pos, c);
            Read(e + poioff::type, type);
            if (Read(e + 0x30, d) && d) Read(d + 0x14, id);
            o << i << " type " << type << " id " << id << " at " << c.x << "," << c.y << " " << Narrow(PoiName(e)) << "\n";
        }
    } else if (cmd == "mkctx") {
        // the marker context: every {pointer, ?, count} array whose entries hold marker objects
        uintptr_t coll = ContextCollection(), mk = 0;
        Read(coll + mkoff::context, mk);
        o << "marker context " << Hex(mk) << "\n";
        Vec3 me{};
        MyPos(me);
        auto* mc = MumbleCtx();
        for (uintptr_t off = 0; off < 0x400; off += 8) {
            uintptr_t arr = 0;
            uint32_t cnt = 0;
            if (!Read(mk + off, arr) || !Read(mk + off + 0xc, cnt) || !arr || cnt == 0 || cnt > 5000) continue;
            if (arr < 0x10000 || (arr >> 47)) continue;
            // entry size: try 8 (pointers) and 16 ({id, marker*})
            for (int es : {8, 16, 0x28}) {
                int good = 0;
                std::ostringstream lines;
                for (uint32_t i = 0; i < cnt && i < 400; ++i) {
                    uintptr_t m = 0;
                    if (!Read(arr + i * es + (es == 16 ? 8 : es == 0x28 ? 0x10 : 0), m) || !m) continue;
                    if (es == 0x28 && !Read(m, m)) continue;
                    uintptr_t d = 0;
                    uint32_t cat = 0, id14 = 0, id10 = 0, def = 0;
                    Vec3 p{};
                    if (!Read(m + 0x64, cat) || !Read(m + 0x14, id14) || !Read(m + 0x10, id10) || !Read(m + mkoff::markerPos, p)) continue;
                    if (Read(m + 0x30, d) && d) Read(d + 0x14, def);
                    if (!std::isfinite(p.x) || fabsf(p.x) > 1e7f || cat > 200) continue;
                    ++good;
                    lines << "   cat " << cat << " id10 " << id10 << " id14 " << id14 << " def " << def;
                    if (mc) lines << " at " << (int)(mc->playerX + (p.x - me.x) / 24) << "," << (int)(mc->playerY - (p.y - me.y) / 24);
                    lines << "\n";
                }
                if (good * 2 >= (int)std::min<uint32_t>(cnt, 400)) {
                    o << "+" << Hex(off) << " x" << cnt << " entry " << es << "\n" << lines.str();
                    break;
                }
            }
        }
    } else if (cmd == "amarkers") {
        // characters with markers: name, distance, marker types and marker objects
        uintptr_t cc = CharClient(), arr = 0, coll = ContextCollection(), mk = 0, ents = 0;
        uint32_t n = 0, ne = 0;
        Read(cc + ctxoff::charArray, arr);
        Read(cc + ctxoff::charCount, n);
        Read(coll + mkoff::context, mk);
        Read(mk + mkoff::entries, ents);
        Read(mk + mkoff::count, ne);
        Vec3 me{};
        MyPos(me);
        for (uint32_t k = 0; k < ne && k < 10000; ++k) {
            uintptr_t e = ents + k * mkoff::entrySize, list = 0, ch = 0, agent = 0;
            uint32_t id = 0, mc = 0;
            Read(e + mkoff::eAgent, id);
            Read(e + mkoff::eMarkers, list);
            Read(e + mkoff::eMarkerCount, mc);
            Vec3 p{};
            if (id < n && Read(arr + id * 8ull, ch) && ch) Read(ch + ctxoff::charAgent, agent);
            o << id << " " << (agent ? Narrow(AgentName(agent)) : std::string("?"));
            if (agent && AgentPos(agent, p)) o << " " << DistMeters(me, p) << " m";
            for (uint32_t j = 0; j < mc && j < 16; ++j) {
                uintptr_t m = 0;
                uint32_t t = 0;
                Read(list + j * 16, m);
                Read(list + j * 16 + 8, t);
                uint32_t cat = 0, cat2 = 0, def = 0, flags = 0;
                uintptr_t d = 0;
                Read(m + 0x64, cat);
                Read(m + 0x60, cat2);
                Read(m + 0x28, flags);
                if (Read(m + 0x30, d) && d) Read(d + 0x14, def);
                o << " [id " << t << " cat " << cat << "/" << cat2 << " f " << flags << " def " << def;
                Vec3 mp;
                auto* mc = MumbleCtx();
                if (j == 0 && mc && Read(m + mkoff::markerPos, mp))
                    o << " at " << (int)(mc->playerX + (mp.x - me.x) / 24) << "," << (int)(mc->playerY - (mp.y - me.y) / 24);
                o << "]";
            }
            o << "\n";
        }
    } else if (cmd == "findvt") {
        // objects whose first qword is base + rva (a class's vtable), in the game's private memory
        std::string a;
        in >> a;
        uintptr_t found[50];
        int n = FindVtableObjects(g_base + strtoull(a.c_str(), nullptr, 16), found, 50);
        for (int i = 0; i < n; ++i) o << Hex(found[i]) << "\n";
        o << n << " found";
    } else if (cmd == "mumble") {
        if (!g_mumble) return "no MumbleLink";
        auto* m = g_mumble;
        auto* c = MumbleCtx();
        char b[512];
        snprintf(b, sizeof b, "tick %u pos %.2f %.2f %.2f front %.2f %.2f %.2f camera %.2f %.2f %.2f camfront %.2f %.2f %.2f map %u ui %x",
                 m->uiTick, m->avatarPosition[0], m->avatarPosition[1], m->avatarPosition[2], m->avatarFront[0],
                 m->avatarFront[1], m->avatarFront[2], m->cameraPosition[0], m->cameraPosition[1], m->cameraPosition[2],
                 m->cameraFront[0], m->cameraFront[1], m->cameraFront[2], c->mapId, c->uiState);
        o << b << "\nidentity " << Narrow(std::wstring(m->identity, wcsnlen(m->identity, 256)));
    } else if (cmd == "findpos") {
        // where the player's position (from MumbleLink, in inches) sits in memory at addr
        std::string a;
        size_t len = 0x400;
        int depth = 1;
        float tol = 40.0f;
        in >> a >> std::hex >> len >> std::dec >> depth >> tol;
        if (!g_mumble) return "no MumbleLink";
        float t[3] = {g_mumble->avatarPosition[0] / 0.0254f, g_mumble->avatarPosition[2] / 0.0254f, g_mumble->avatarPosition[1] / 0.0254f};
        o << "looking for " << t[0] << ", " << t[1] << ", " << t[2] << " (inches)\n";
        o << FindFloats(ParseAddr(a), len, t, tol, depth, "");
    } else {
        return "";
    }
    return o.str();
}
