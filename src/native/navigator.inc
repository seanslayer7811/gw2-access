// Included by gw2access.cpp: the interface model (what is on screen, as items a screen reader user
// moves through) and the navigator (keys, speech, mouse actions).

// The scanner and walking (world.inc, included later).
static void ScanCategory(int dir);
static void ScanStep(int dir);
static void ScanRepeat();
static void StartTurn();
static void TurnToObjective();
static void StartWalk();
static void StopWalk(const wchar_t* why);
static void WorldTick();
static void ReadTracker();
static void WalkStatus();
static void StartToLand();
static void MarkProblem();
static void LogState(bool force);
static void WorldWatch(bool inWorld);
struct Item;
static std::wstring JournalSummary(const std::vector<Item>& items);
static std::atomic<bool> g_moving{false};  // turning or walking (for the keyboard thread)
static std::atomic<uint32_t> g_worldButton{0};  // a panel's button in the world (a reward's Accept): Enter presses it
static std::atomic<DWORD> g_interactTick{0};    // F pressed in the world (the keyboard hook): a conversation may open
static uint32_t g_talkRoot;                      // the conversation panel open now (see FindTalk)
static uintptr_t g_talkClass;

// ---------------------------------------------------------------- interface model
// Frame classes are told apart by their class handler (offsets in this game build).

namespace cls {
const uintptr_t button = 0x104ceb0;        // buttons and check boxes (check boxes have a style, see CheckState)
const uintptr_t text = 0x1048f70;
const uintptr_t label = 0x2908b0;
const uintptr_t image = 0x44a1c0;
const uintptr_t charSlot = 0x4350e0;       // CharSelectList.cpp
const uintptr_t windowButtons = 0x7a4410;  // minimize, maximize, close (top right of the front end)
const uintptr_t sceneCharSelect = 0x29fa20;
const uintptr_t charInfoRow = 0x432350;    // a line of the selected character's panel (icon + text)
const uintptr_t charInfoPanel = 0x4322b0;  // the panel itself; its first text is the name
const uintptr_t popup = 0x291580;          // windows, menus and tooltips float in one of these
const uintptr_t menuEntry = 0x4c0970;      // a line of a pop-up menu
const uintptr_t tab = 0x291e70;            // a tab of a window's tab strip (0x292530)
const uintptr_t dropdown = 0x104e630;      // CtlDropList: a value box (dropEntry) and a list (dropList)
const uintptr_t dropList = 0x28faf0;
const uintptr_t dropEntryA = 0x14940d0;
const uintptr_t dropEntryB = 0x14940b0;
const uintptr_t slider = 0x105e8b0;
const uintptr_t scrollView = 0x1051480;    // the clipped part of a scrolling area
const uintptr_t edit = 0x1053260;          // CtlEdit: a text box (search boxes, the Gamma value)
const uintptr_t coins = 0x456fb0;          // an amount of money: numbers, each followed by its coin
const uintptr_t coinIcon = 0x4608f0;       // gold, silver, copper, in that order
const uintptr_t sectionHeader = 0x149fac0; // the header of a collapsible section (clicking opens or closes it)
const uintptr_t bindRow = 0x77fc90;        // Control Options: an action and its two key slots
const uintptr_t bindSlot = 0x7844e0;       // a key slot; double-click it, then press the new key
const uintptr_t category = 0x5ba080;       // a category of a page (Hero, Equipment: Equipment, Fishing, Novelties...); state 0x10 = locked
const uintptr_t categoryBack = 0x5ba120;   // the header of an open category ("Hero: Equipment"): clicking goes back to the categories
const uintptr_t equipSlot = 0x588430;      // an equipment slot (armor, weapons, trinkets); an item icon (0x44e010) when something is in it
const uintptr_t itemIcon = 0x44e010;
const uintptr_t attrRow = 0x3e4540;        // an attribute line: its name (hidden label) and value ("Power", "51")
const uintptr_t templateTab = 0x1524e70;   // an equipment template ("1", "2"; the others locked)
// character creation
const uintptr_t createScene = 0x29b610;    // the character creation screen
const uintptr_t createNav = 0x419b90;      // Back, Next, Skip To End (and the last step's finish)
const uintptr_t createStep = 0x29b6b0;     // "1/10"
const uintptr_t createTitle = 0x41a680;    // the step's name ("Select Race")
const uintptr_t createModel = 0x426c90;    // a character model to pick (the races, in race order; the genders)
const uintptr_t createProfession = 0x4207c0;  // a profession; state 0x10 = locked
const uintptr_t bioOption = 0x41bd20;      // an answer of a biography question (an icon)
const uintptr_t complexity = 0x420680;     // a profession's complexity, as icons
const uintptr_t confirmDialog = 0x430dc0;  // a confirmation asking to type a name (Delete character): text, box, Delete, Cancel
const uintptr_t invSlot = 0x69a3e0;        // a slot of a bag in the inventory; an item icon (0x44e010) when something is in it
const uintptr_t stackCount = 0x458e90;     // the number on a stacked item
const uintptr_t invHeader = 0x6a15d0;      // the inventory's header: "3/20" and its icons
const uintptr_t bagSlot = 0x6a4600;        // a bag slot at the inventory's left (a bag, empty, or locked)
const uintptr_t appearanceButton = 0x40e2a0;  // a button of the appearance wheel (Head Options, a feature under it)
const uintptr_t dyeButton = 0x40ca60;      // the appearance wheel's Armor Dyes
const uintptr_t appearanceHeader = 0x40f970;  // the feature being edited ("Body Features:", "Height")
const uintptr_t appearancePanel = 0x40f8d0;   // its controls (sliders, choices)
const uintptr_t nameRule = 0x732f70;       // a rule for the new character's name, with a met / not met icon
const uintptr_t nameBox = 0x41e900;        // the name step's box ("Signed:" and the name)
const uintptr_t nameRuleIcon = 0x294640;   // the rule's icon: its image (+0x18 of its object) tells met from not met
const uintptr_t styleOption = 0x4140f0;    // a hair style, face, horn... of the appearance grid
const uintptr_t stylePager = 0x414230;     // the grid's arrow to more styles
const uintptr_t palette = 0x14a32d0;       // a color palette (Hair Color, Accessory Color)
const uintptr_t swatch = 0x14a4c20;        // one color of it
}  // namespace cls

enum Kind { K_TEXT, K_BUTTON, K_CHECK, K_TAB, K_DROPDOWN, K_SLIDER, K_MENU, K_SLOT, K_OPTION, K_EDIT, K_ENTRY,
            K_SECTION, K_BINDING, K_CATEGORY, K_EQUIP, K_CHOICE, K_PALETTE, K_ITEM };

// A palette's color last chosen with Left / Right (by palette frame), -1 none yet.
static std::unordered_map<uint32_t, int> g_paletteIndex;
static DWORD g_swatchTipTick;  // a color was just picked: its tooltip (its name) is said

// Labels shown on the screen (built with each list): a choice whose name is shown as a heading
// elsewhere is the chosen one (character creation: "Human" over the race's description).
static std::unordered_map<std::wstring, bool> g_shownLabels;

static bool CategoryLocked(uint32_t id) { return (FrameState(id) & 0x10) != 0; }

// An item's tooltip as a slot's name: the item first ("Leather Vest, Defense: 22, Medium. Chest
// Armor, Soulbound"), without "Currently Equipped" and the stack count.
static bool EndsWithW(const std::wstring& s, const wchar_t* tail) {
    size_t n = wcslen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

static std::wstring TidyItemTip(const std::wstring& tip) {
    std::vector<std::wstring> parts, tail;
    std::wstring name;
    size_t start = 0;
    while (start <= tip.size()) {
        size_t c = tip.find(L", ", start);
        std::wstring p = tip.substr(start, c == std::wstring::npos ? std::wstring::npos : c - start);
        bool digits = !p.empty() && std::all_of(p.begin(), p.end(), iswdigit);
        bool money = !digits && iswdigit(p[0]) &&
                     (EndsWithW(p, L" copper") || EndsWithW(p, L" silver") || EndsWithW(p, L" gold") || EndsWithW(p, L"(coin type not read yet)"));
        if (p == L"Currently Equipped" || digits || p.empty()) {}
        else if (money) tail.push_back(L"sells for " + p);
        else if (p == L"Soulbound" || p == L"Account Bound" || p.rfind(L"Soulbound", 0) == 0) tail.push_back(p);
        // the item's name: the first part that is not a stat ("Defense: 11") or a type ("Medium. Foot Armor")
        else if (name.empty() && p.find(L':') == std::wstring::npos && p.find(L". ") == std::wstring::npos) name = p;
        else parts.push_back(p);
        if (c == std::wstring::npos) break;
        start = c + 2;
    }
    if (!name.empty()) parts.insert(parts.begin(), name);
    parts.insert(parts.end(), tail.begin(), tail.end());
    std::wstring out;
    for (auto& p : parts) out += (out.empty() ? L"" : L", ") + p;
    return out.empty() ? tip : out;
}

static bool IsDropEntry(uintptr_t p) { return p == cls::dropEntryA || p == cls::dropEntryB; }

static bool IsInteractive(uintptr_t p) {
    return p == cls::button || p == cls::charSlot || p == cls::menuEntry || p == cls::tab ||
           p == cls::dropdown || p == cls::slider || p == cls::edit || p == cls::equipSlot ||
           p == cls::category || p == cls::categoryBack || p == cls::templateTab || p == cls::createNav ||
           p == cls::createModel || p == cls::createProfession || p == cls::bioOption || p == cls::appearanceButton ||
           p == cls::dyeButton || p == cls::styleOption || p == cls::stylePager || p == cls::swatch || p == cls::invSlot || p == cls::bagSlot;
}

// ---- text kept by a control itself
// Buttons, labels and texts share a base object (vtable CtlInstance, rva 0x192d570) holding their
// frame id at +8 and their text at +0x50 (wchar buffer) / +0x58 (length). The buffer is the
// encoded string's codes, a 0, then the decoded text: "\x8101\x6aa9\0Best Texture Filtering".
// It is there whether or not the control has been drawn, so rows scrolled out of view have names.
static const uintptr_t kCtlInstanceVtbl = 0x192d570;

static uintptr_t InstBase(uint32_t id) {
    uintptr_t f = FramePtr(id), p = 0;
    if (!f || !Read(f + 0x228, p) || !p) return 0;
    for (uintptr_t off : {(uintptr_t)0, (uintptr_t)0x10}) {
        uintptr_t vt = 0;
        uint32_t owner = 0;
        if (Read(p + off, vt) && vt == g_base + kCtlInstanceVtbl && Read(p + off + 8, owner) && owner == id) return p + off;
    }
    return 0;
}

static std::wstring InstanceText(uint32_t id) {
    uintptr_t b = InstBase(id), buf = 0;
    uint32_t len = 0;
    if (!b || !Read(b + 0x50, buf) || !buf || !Read(b + 0x58, len) || len < 2 || len > 4096) return L"";
    std::wstring all;
    for (uint32_t i = 0; i < len; ++i) {
        wchar_t c = 0;
        if (!Read(buf + i * 2, c)) return L"";
        all += c;
    }
    size_t start = 0;
    if (all[0] >= 0x100) {  // encoded codes first, then a 0, then the text
        size_t z = all.find(L'\0');
        if (z == std::wstring::npos) return L"";
        start = z + 1;
    }
    size_t end = all.find(L'\0', start);
    std::wstring s = all.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
    for (wchar_t c : s) if (c < 0x20 && c != L'\n' && c != L'\t') return L"";
    return s;
}

// The game's text markup removed: <c=#68C076>Ventari</c><quote=98>: ... -> Ventari: ...
// <br> becomes a space, line breaks become ". " pauses only where a sentence does not end already.
static std::wstring CleanText(const std::wstring& in) {
    std::wstring out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        wchar_t c = in[i];
        if (c == L'<') {
            size_t close = in.find(L'>', i);
            if (close != std::wstring::npos && close - i < 64) {
                std::wstring tag = in.substr(i + 1, close - i - 1);
                if (tag == L"br" || tag == L"br/") out += L' ';
                i = close;
                continue;
            }
        }
        if (c == L'\n' || c == L'\r') {
            while (!out.empty() && out.back() == L' ') out.pop_back();
            if (!out.empty() && out.back() != L'.' && out.back() != L':' && out.back() != L'!' && out.back() != L'?') out += L'.';
            if (!out.empty()) out += L' ';
            continue;
        }
        out += c;
    }
    while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) {
        if (out.back() == L'.' && out.size() > 1 && out[out.size() - 2] != L'.') break;
        out.pop_back();
    }
    return out;
}

static std::wstring RawTextOf(uint32_t id) {
    uintptr_t proc = FrameProc(id);
    if (proc == cls::label || proc == cls::text) {
        std::wstring own = InstanceText(id);
        if (!own.empty()) return own;
    }
    std::lock_guard<std::mutex> lk(g_textLock);
    auto it = g_texts.find(id);
    return (it == g_texts.end() || it->second.proc != proc) ? L"" : it->second.text;
}

static std::wstring TextOf(uint32_t id) { return CleanText(RawTextOf(id)); }

// ---- control state, read from each control's own data (the object at frame + 0x228)

static uintptr_t Inst(uint32_t id) {
    uintptr_t f = FramePtr(id), p = 0;
    uint32_t owner = 0;
    if (!f || !Read(f + 0x228, p) || !p || !Read(p + 8, owner) || owner != id) return 0;
    return p;
}

struct Snapshot;
static bool LooksLikeCheckBox(Snapshot& s, uint32_t id);
static Snapshot& CurrentSnapshot();

// -1: not a check box. Every CtlBtn can be checked: its flags at +0x40 hold bit 0 "checked" and
// bit 1 "checkedOff" (CtlBtn.cpp's handler answers both from there). What makes one a check box
// is how it is laid out (see LooksLikeCheckBox).
static int CheckState(uint32_t id) {
    if (!LooksLikeCheckBox(CurrentSnapshot(), id)) return -1;
    uintptr_t p = Inst(id);
    uint32_t flags = 0;
    if (!p || !Read(p + 0x40, flags)) return -1;
    return (flags & 1) ? 1 : 0;
}

// A tab's data: +0x40 its tooltip and +0x60 its name (encoded strings), +0x58 its state
// (0 normal, 1 selected, 2 locked).
static uint32_t TabState(uint32_t id) {
    uintptr_t p = Inst(id);
    uint32_t s = 0;
    return (p && Read(p + 0x58, s)) ? s : 0;
}
static bool TabSelected(uint32_t id) { return TabState(id) == 1; }

// Slider: +0x10 steps, +0x14 position 0..1, +0x1c thumb width.
struct SliderInfo { uint32_t steps; float pos; float thumb; };
static bool ReadSlider(uint32_t id, SliderInfo& si) {
    uintptr_t p = Inst(id);
    return p && Read(p + 0x10, si.steps) && Read(p + 0x14, si.pos) && Read(p + 0x1c, si.thumb) && si.steps > 0 &&
           si.pos >= 0 && si.pos <= 1.0001f;
}

// Value boxes shown beside sliders (Gamma "1.00"), found when the list is built.
static std::unordered_map<uint32_t, uint32_t> g_sliderValueBox;

static std::wstring SliderText(uint32_t id);  // after Snapshot

static std::wstring Join(const std::vector<std::wstring>& parts);

// A snapshot of the frame tree: children in the game's order, hidden subtrees left out.
struct Snapshot {
    std::unordered_map<uint32_t, std::vector<uint32_t>> kids;
    std::vector<uint32_t> roots;

    void Take() {
        kids.clear();
        roots.clear();
        uint32_t n = FrameCount();
        for (uint32_t id = 1; id < n; ++id) {
            if (!FrameValid(id)) continue;
            uint32_t p = ParentId(id);
            if (p) kids[p].push_back(id); else roots.push_back(id);
        }
    }
    static bool Visible(uint32_t id) { return !(FrameState(id) & (frame::STATE_HIDDEN | frame::STATE_UNDRAWN)); }
    const std::vector<uint32_t>& Kids(uint32_t id) {
        static const std::vector<uint32_t> none;
        auto it = kids.find(id);
        return it == kids.end() ? none : it->second;
    }
    // Children in reading order where they are a list of one kind (menu lines, slots): top to
    // bottom, then left to right. Mixed children keep the game's order.
    std::vector<uint32_t> Ordered(uint32_t id) {
        std::vector<uint32_t> v = Kids(id);
        if (v.size() < 2) return v;
        uintptr_t first = FrameProc(v[0]);
        for (uint32_t c : v) if (FrameProc(c) != first) return v;
        return VisualOrder(v);
    }
    // Rows from top to bottom (centers within 6 units are one row), each row left to right.
    static std::vector<uint32_t> VisualOrder(const std::vector<uint32_t>& v) {
        struct E { uint32_t id; float cy, l; };
        std::vector<E> placed;
        std::vector<uint32_t> unplaced;
        for (uint32_t c : v) {
            FRect r;
            if (FrameRect(c, r)) placed.push_back({c, (r.b + r.t) / 2, r.l});
            else unplaced.push_back(c);
        }
        std::stable_sort(placed.begin(), placed.end(), [](const E& a, const E& b) { return a.cy > b.cy; });
        std::vector<uint32_t> out;
        for (size_t i = 0; i < placed.size();) {
            size_t j = i + 1;
            while (j < placed.size() && placed[i].cy - placed[j].cy <= 6) ++j;
            std::stable_sort(placed.begin() + i, placed.begin() + j, [](const E& a, const E& b) { return a.l < b.l; });
            for (size_t k = i; k < j; ++k) out.push_back(placed[k].id);
            i = j;
        }
        out.insert(out.end(), unplaced.begin(), unplaced.end());
        return out;
    }
    // The window, menu or dialog on top, if one with something to press is open.
    // The window on top: the last pop-up with something to press. A pop-up inside a window is a part
    // of that window's page (the Build page's panels), not a window of its own.
    uint32_t TopPopup() {
        uint32_t found = 0;
        std::function<void(uint32_t)> walk = [&](uint32_t id) {
            if (!Visible(id)) return;
            if (FrameProc(id) == cls::popup && HasInteractive(id)) { found = id; return; }
            for (uint32_t c : Kids(id)) walk(c);
        };
        for (uint32_t r : roots) walk(r);
        return found;
    }
    // An open dropdown list under a frame (0 if none). The list class is also used for other
    // lists (the inventory's bags), so only one belonging to a dropdown counts.
    uint32_t OpenList(uint32_t under) {
        uint32_t found = 0;
        std::function<void(uint32_t)> walk = [&](uint32_t id) {
            if (!Visible(id) || found) return;
            FRect r;
            if (FrameProc(id) == cls::dropList && FrameProc(ParentId(id)) == cls::dropdown && FrameRect(id, r)) { found = id; return; }
            for (uint32_t c : Kids(id)) walk(c);
        };
        if (under) walk(under);
        else for (uint32_t r : roots) walk(r);
        return found;
    }
    // A tooltip: a pop-up with nothing to press that belongs to a control (a tab's, a slot's) or
    // floats on its own (the menu bar's). Pop-ups of the same class inside a window are panels
    // (the Story Journal's current step) and are read with the window.
    bool IsTooltip(uint32_t id) {
        if (FrameProc(id) != cls::popup || HasInteractive(id)) return false;
        // a control's own pop-up (an item's, a slot's, a button's), however deep in it, before
        // the window it sits in
        for (uint32_t a = ParentId(id); a; a = ParentId(a)) {
            if (IsInteractive(FrameProc(a))) return true;
            if (FrameProc(a) == cls::popup) return false;
        }
        return true;
    }
    // Text of a tooltip that is showing.
    std::wstring Tooltip() {
        std::wstring out;
        std::function<void(uint32_t)> walk = [&](uint32_t id) {
            if (!Visible(id)) return;
            if (IsTooltip(id)) {
                // top to bottom, as it is drawn (an item's name first)
                std::vector<std::pair<float, std::wstring>> lines;
                std::function<void(uint32_t)> gather = [&](uint32_t f) {
                    if (!Visible(f)) return;
                    FRect r;
                    std::vector<std::wstring> t;
                    if (FrameProc(f) == cls::coins || !TextOf(f).empty()) {
                        Texts(f, t);
                        if (!t.empty() && FrameRect(f, r)) lines.push_back({-r.t * 10000.0f + r.l, t[0]});
                        if (FrameProc(f) == cls::coins) return;
                    }
                    for (uint32_t c : Kids(f)) gather(c);
                };
                gather(id);
                std::stable_sort(lines.begin(), lines.end(), [](auto& a, auto& b) { return a.first < b.first; });
                std::vector<std::wstring> t;
                for (auto& l : lines) t.push_back(l.second);
                out = Join(t);
                return;
            }
            for (uint32_t c : Kids(id)) walk(c);
        };
        for (uint32_t r : roots) walk(r);
        return out;
    }
    // Visible text under a frame, in order.
    void Texts(uint32_t id, std::vector<std::wstring>& out) {
        if (!Visible(id)) return;
        if (FrameProc(id) == cls::coins) {
            // An amount: up to three numbers, each followed by its coin. The frames are reused, so
            // which coin is which is only certain when all three show (gold, silver, copper, left to
            // right); otherwise the number is given and the coin said to be unknown.
            std::vector<std::pair<float, std::wstring>> shown;
            for (uint32_t c : Kids(id)) {
                if (FrameProc(c) == cls::coinIcon || !Visible(c)) continue;
                std::wstring x = TextOf(c);
                FRect r;
                if (!x.empty() && FrameRect(c, r)) shown.push_back({r.l, x});
            }
            std::sort(shown.begin(), shown.end());
            std::wstring money;
            if (shown.size() == 3) money = shown[0].second + L" gold " + shown[1].second + L" silver " + shown[2].second + L" copper";
            else if (!shown.empty()) {
                for (auto& s : shown) money += (money.empty() ? L"" : L" and ") + s.second;
                money += L" (coin type not read yet)";
            }
            if (!money.empty()) out.push_back(money);
            return;
        }
        std::wstring t = TextOf(id);
        FRect r;
        if (!t.empty() && FrameRect(id, r)) out.push_back(t);
        for (uint32_t c : Kids(id)) Texts(c, out);
    }
    bool HasInteractive(uint32_t id) {
        if (!Visible(id)) return false;
        if (IsInteractive(FrameProc(id))) return true;
        for (uint32_t c : Kids(id)) if (HasInteractive(c)) return true;
        return false;
    }
    bool Find(uint32_t id, uintptr_t proc) {
        if (!Visible(id)) return false;
        if (FrameProc(id) == proc) return true;
        for (uint32_t c : Kids(id)) if (Find(c, proc)) return true;
        return false;
    }
    bool AnyVisible(uint32_t id, uintptr_t proc) {
        FRect r;
        for (uint32_t c : Kids(id)) if (Visible(c) && FrameRect(c, r) && FrameProc(c) == proc) return true;
        return false;
    }
    // The value shown in a dropdown's box (any visible child but its list).
    std::wstring DropdownValue(uint32_t id) {
        for (uint32_t c : Kids(id)) {
            if (!Visible(c) || FrameProc(c) == cls::dropList) continue;
            std::vector<std::wstring> t;
            Texts(c, t);
            return Join(t);
        }
        return L"";
    }
};

static Snapshot g_snap;  // the tree as of the last Refresh (window thread only)
static Snapshot& CurrentSnapshot() { return g_snap; }

static std::wstring SliderText(uint32_t id) {
    auto vb = g_sliderValueBox.find(id);
    if (vb != g_sliderValueBox.end()) {
        std::vector<std::wstring> t;
        g_snap.Texts(vb->second, t);
        if (!t.empty()) return Join(t);
    }
    SliderInfo si;
    if (!ReadSlider(id, si)) return L"";
    if (si.steps <= 20) return std::to_wstring((int)(si.pos * si.steps + 0.5f)) + L" of " + std::to_wstring(si.steps);
    return std::to_wstring((int)(si.pos * 100 + 0.5f)) + L" percent";
}

// A check box: a short button whose label starts after room for the box and runs to its right
// edge (a plain button's label is centered: "Play" sits 19 units in from both sides).
static bool LooksLikeCheckBox(Snapshot& s, uint32_t id) {
    FRect b;
    if (!FrameRect(id, b) || (b.t - b.b) > 22) return false;
    for (uint32_t c : s.Kids(id)) {
        FRect t;
        if (TextOf(c).empty() || !FrameRect(c, t)) continue;
        return (t.l - b.l) >= 12 && (b.r - t.r) <= 3;
    }
    return false;
}

// Parts read as one line: "Mastery Rank, 0"; after a label ending in ":" just a space
// ("Currently: My Story"); after a sentence, a space ("Protect the Dream. Speak with ...").
static std::wstring Join(const std::vector<std::wstring>& parts) {
    std::wstring s;
    for (auto& p : parts) {
        if (p.empty()) continue;
        if (!s.empty() && p[0] != L'.') {
            wchar_t last = s.back();
            s += (last == L':' || last == L'.' || last == L'!' || last == L'?') ? L" " : L", ";
        }
        s += p;
    }
    return s;
}

struct Item {
    uint32_t id;
    std::wstring label;
    Kind kind;
    bool clickable;
    bool inner = false;  // a tab of a panel inside the page (Build: Terrestrial, Aquatic), not of the window
};

// Tooltips seen on each frame, used as names for icon buttons, tabs and character slots. Frame ids
// are reused, so a name is kept for an id at a place on screen with a class.
static std::unordered_map<uint64_t, std::wstring> g_tipCache;

static uint64_t TipKey(uint32_t id) {
    FRect r{};
    FrameRect(id, r);
    return ((uint64_t)id << 40) ^ ((uint64_t)(uint16_t)(int)r.l << 24) ^ ((uint64_t)(uint16_t)(int)r.b << 8) ^ (FrameProc(id) & 0xff);
}

static std::wstring CachedTip(uint32_t id) {
    auto it = g_tipCache.find(TipKey(id));
    return it == g_tipCache.end() ? L"" : it->second;
}

static void CacheTip(uint32_t id, const std::wstring& tip) { g_tipCache[TipKey(id)] = tip; }

// "Double-click to play Ffdsazv." -> "Ffdsazv"
static std::wstring NameFromSlotTip(const std::wstring& tip) {
    size_t p = tip.rfind(L"play ");
    if (p == std::wstring::npos) return L"";
    std::wstring n = tip.substr(p + 5);
    while (!n.empty() && (n.back() == L'.' || n.back() == L' ')) n.pop_back();
    return n;
}

static std::wstring IconButtonLabel(Snapshot& s, uint32_t id) {
    std::wstring tip = CachedTip(id);
    if (!tip.empty()) return tip;
    uint32_t parent = ParentId(id);
    // the inventory's header icons (the objective tracker usually covers them, so their tooltips
    // never show): left to right, deposit materials, compact, options
    for (uint32_t a = parent, depth = 0; a && depth < 2; a = ParentId(a), ++depth)
        if (FrameProc(a) == cls::invHeader) {
            std::vector<std::pair<float, uint32_t>> btns;
            std::function<void(uint32_t)> walk = [&](uint32_t f) {
                FRect r;
                if (FrameProc(f) == cls::button && Snapshot::Visible(f) && FrameRect(f, r)) btns.push_back({r.l, f});
                for (uint32_t c : s.Kids(f)) walk(c);
            };
            walk(a);
            std::sort(btns.begin(), btns.end());
            static const wchar_t* names[] = {L"Deposit All Materials", L"Compact", L"Inventory Options"};
            for (size_t i = 0; i < btns.size() && i < 3; ++i)
                if (btns[i].second == id) return names[btns.size() == 3 ? i : 2 - (btns.size() - 1 - i)];
        }
    if (FrameProc(parent) == cls::windowButtons) {
        FRect r;
        if (FrameRect(id, r)) {
            // left to right: minimize, maximize, close
            int rank = 0;
            for (uint32_t sib : s.Kids(parent)) {
                FRect o;
                if (sib != id && Snapshot::Visible(sib) && FrameRect(sib, o) && o.l < r.l) ++rank;
            }
            static const wchar_t* names[] = {L"Minimize", L"Maximize", L"Close game"};
            return names[rank < 3 ? rank : 2];
        }
    }
    return L"";
}

// Tab names. A tab keeps only its tooltip's encoded form, so names come from what the game shows:
// the selected tab is the window's subtitle ("Sound Options"), others their tooltip once the mouse
// has been on them. Names are kept per window title and tab position for the session.
static std::unordered_map<std::wstring, std::wstring> g_tabNames;
static std::wstring g_windowSubtitle, g_windowName;

static size_t TabPosition(Snapshot& s, uint32_t id) {
    auto order = Snapshot::VisualOrder(s.Kids(ParentId(id)));
    return std::find(order.begin(), order.end(), id) - order.begin();
}

static std::wstring TabName(Snapshot& s, uint32_t id) {
    // The tab's own name (+0x60) and tooltip (+0x40), encoded strings, through the game's decoder.
    uintptr_t inst = Inst(id), namePtr = 0, tipPtr = 0;
    if (inst) {
        Read(inst + 0x60, namePtr);
        Read(inst + 0x40, tipPtr);
        std::wstring name = namePtr ? CleanText(DecodeAt(namePtr)) : L"";
        std::wstring tip = tipPtr ? CleanText(DecodeAt(tipPtr)) : L"";
        if (TabState(id) == 2) {  // locked: say why
            if (name.empty()) name = tip, tip.clear();
            if (!name.empty()) return name + L", locked" + (tip.empty() || tip == name ? L"" : L", " + tip);
        }
        if (!name.empty()) return name;
        if (!tip.empty()) return tip;
    }
    size_t pos = TabPosition(s, id);
    std::wstring key = g_windowName + L"#" + std::to_wstring(pos);
    std::wstring tip = CachedTip(id);
    if (!tip.empty()) g_tabNames[key] = tip;
    else if (TabSelected(id) && !g_windowSubtitle.empty()) g_tabNames[key] = g_windowSubtitle;
    auto it = g_tabNames.find(key);
    if (it != g_tabNames.end()) return it->second;
    return L"Tab " + std::to_wstring(pos + 1);
}

// The label written to the left of a control on the same row ("Music Volume:" for its slider).
static uint32_t RowLabel(Snapshot& s, uint32_t parent, uint32_t ctrl) {
    FRect cr;
    if (!FrameRect(ctrl, cr)) return 0;
    float cy = (cr.b + cr.t) / 2, half = std::max(6.0f, (cr.t - cr.b) / 2);
    uint32_t best = 0;
    float bestR = -1e9f;
    for (uint32_t sib : s.Kids(parent)) {
        if (sib == ctrl || !Snapshot::Visible(sib) || s.HasInteractive(sib)) continue;
        std::vector<std::wstring> t;
        s.Texts(sib, t);  // a text, or a box holding one (Gamma's "1.00" is an edit box in a frame)
        FRect r;
        if (t.empty() || !FrameRect(sib, r)) continue;
        float ly = (r.b + r.t) / 2;
        if (fabsf(ly - cy) <= half && r.r <= cr.l + 4 && r.r > bestR) { best = sib; bestR = r.r; }
    }
    return best;
}

static uint32_t g_popupForCollect;  // the window being read (its own tabs vs. tabs of panels inside it)

struct Collector {
    Snapshot& s;
    std::vector<Item>& out;
    bool visual;  // inside a window: reading order by position
    std::unordered_map<uint32_t, uint32_t> labelOf;  // control -> its row label
    std::unordered_map<uint32_t, bool> consumed;     // labels spoken with their control

    void Add(uint32_t id, std::wstring label, Kind k, bool clickable) { out.push_back({id, label, k, clickable}); }

    std::wstring LabelFor(uint32_t id) {
        auto it = labelOf.find(id);
        return it == labelOf.end() ? L"" : TextOf(it->second);
    }

    void Walk(uint32_t id) {
        if (!Snapshot::Visible(id) || consumed.count(id)) return;
        FRect r;
        bool placed = FrameRect(id, r);
        uintptr_t p = FrameProc(id);

        if (s.IsTooltip(id)) return;  // read on its own when it appears
        if (p == cls::complexity) return;  // "Complexity:" and icons only: nothing to read
        uintptr_t parentProc = FrameProc(ParentId(id));
        if (parentProc == cls::dropdown) return;  // its list and value box are read through it
        if (placed && p == cls::bindRow) {
            // "Move Forward: W or Up Arrow"
            std::wstring action;
            std::vector<std::wstring> keys;
            for (uint32_t c : s.Kids(id)) {
                std::vector<std::wstring> t;
                s.Texts(c, t);
                if (FrameProc(c) == cls::bindSlot) { if (!t.empty()) keys.push_back(Join(t)); }
                else if (!t.empty()) action = Join(t);
            }
            std::wstring label = action + L": ";
            for (size_t i = 0; i < keys.size(); ++i) label += (i ? L" or " : L"") + keys[i];
            if (keys.empty()) label += L"not bound";
            Add(id, label, K_BINDING, true);
            return;
        }
        if (placed && p == cls::sectionHeader) {
            std::vector<std::wstring> t;
            s.Texts(id, t);
            Add(id, Join(t), K_SECTION, true);
            return;
        }
        if (placed && parentProc == cls::dropList && p != cls::button) {
            // an entry of a list (bags, slots, rows): its text, or its tooltip once seen. Bigger
            // entries (sections holding lists of their own) are walked into instead.
            std::vector<std::wstring> t;
            s.Texts(id, t);
            if (t.size() <= 4 && !s.Find(id, cls::dropList)) {
                std::wstring label = t.empty() ? CachedTip(id) : Join(t);
                Add(id, label.empty() ? L"Unlabeled" : label, K_ENTRY, true);
                return;
            }
        }
        if (placed && p == cls::coins) {  // an amount of money (see Snapshot::Texts)
            std::vector<std::wstring> parts;
            s.Texts(id, parts);
            if (!parts.empty()) { Add(id, Join(parts), K_TEXT, false); return; }
        }
        if (placed) {
            if (p == cls::edit) {
                std::wstring label = LabelFor(id);
                for (uint32_t a = ParentId(id); a && label.empty(); a = ParentId(a)) {
                    if (FrameProc(a) == cls::nameBox) label = L"Character name";
                    if (FrameProc(a) == cls::confirmDialog) label = L"Name to confirm";
                }
                if (label.empty()) {  // a box inside a frame: the label is beside the frame
                    uint32_t box = ParentId(id), l = RowLabel(s, ParentId(box), box);
                    if (l) label = TextOf(l);
                }
                Add(id, label, K_EDIT, true);
                return;
            }
            if (p == cls::button) {
                std::wstring label = CleanText(InstanceText(id));
                std::vector<std::wstring> t;
                if (label.empty()) s.Texts(id, t), label = Join(t);
                if (label.empty()) label = IconButtonLabel(s, id);
                if (label.empty()) label = L"Unlabeled";
                Add(id, label, CheckState(id) >= 0 ? K_CHECK : K_BUTTON, true);
                return;
            }
            if (p == cls::menuEntry) {
                std::vector<std::wstring> t;
                s.Texts(id, t);
                Add(id, t.empty() ? L"Unlabeled" : Join(t), K_MENU, true);
                return;
            }
            if (p == cls::tab) {
                Add(id, TabName(s, id), K_TAB, true);
                // a tab inside a panel of the page (its nearest pop-up is not the window) is content
                uint32_t a = ParentId(id);
                while (a && FrameProc(a) != cls::popup) a = ParentId(a);
                out.back().inner = a && a != g_popupForCollect;
                return;
            }
            if (p == cls::category) {
                std::wstring name;
                for (uint32_t c : s.Kids(id))
                    if (FrameProc(c) == cls::text && name.empty()) name = TextOf(c);
                if (name.empty()) name = L"Category";
                if (CategoryLocked(id)) {
                    std::wstring why = CachedTip(id);
                    name += L", locked" + (why.empty() ? L"" : L", " + why);
                }
                Add(id, name, K_CATEGORY, true);
                return;
            }
            if (p == cls::categoryBack) {
                std::vector<std::wstring> t;
                for (uint32_t c : s.Kids(id))
                    if (FrameProc(c) == cls::label && Snapshot::Visible(c)) t.push_back(TextOf(c));
                std::wstring where;
                for (auto& x : t) where += (where.empty() ? L"" : L" ") + x;
                Add(id, L"Back" + (where.empty() ? L"" : L", " + where), K_BUTTON, true);
                return;
            }
            if (p == cls::equipSlot) {
                // its item, from its tooltip once the mouse has been on it (an empty slot's tooltip
                // is the slot's name: "Headgear"); until then it waits for the tooltip
                bool item = s.AnyVisible(id, cls::itemIcon);
                std::wstring tip = CachedTip(id);
                Add(id, tip.empty() ? L"" : (item ? TidyItemTip(tip) : tip + L", empty"), K_EQUIP, true);
                return;
            }
            if (p == cls::bagSlot) {  // "Starter Backpack 3 / 20 Slots Full", or why it is locked, from its tooltip
                std::wstring tip = CachedTip(id);
                Add(id, tip.empty() ? L"" : L"Bag slot: " + tip, K_ENTRY, true);
                return;
            }
            if (p == cls::invSlot) {
                // an item: its name from its tooltip once the mouse has been on it, and how many.
                // Empty slots are one line for the bag: "17 empty slots".
                if (!s.AnyVisible(id, cls::itemIcon)) {
                    std::vector<uint32_t> empties;
                    for (uint32_t sib : s.Kids(ParentId(id)))
                        if (FrameProc(sib) == cls::invSlot && Snapshot::Visible(sib) && !s.AnyVisible(sib, cls::itemIcon)) empties.push_back(sib);
                    if (!empties.empty() && empties[0] == id)
                        Add(id, std::to_wstring(empties.size()) + (empties.size() == 1 ? L" empty slot" : L" empty slots"), K_TEXT, false);
                    return;
                }
                // the tooltip names the item with its count ("2 Needles"); the count is also on the icon
                std::wstring tip = CachedTip(id), count;
                for (uint32_t c : s.Kids(id))
                    if (FrameProc(c) == cls::itemIcon) {
                        std::vector<std::wstring> t;
                        s.Texts(c, t);
                        if (!t.empty()) count = t[0];
                    }
                std::wstring label = tip.empty() ? L"" : TidyItemTip(tip);
                if (!label.empty() && !count.empty() && count != L"1" && !iswdigit(label[0])) label = count + L" " + label;
                Add(id, label, K_ITEM, true);
                return;
            }
            if (p == cls::attrRow) {
                // "Power: 51" (the name is a hidden label; the value is shown)
                std::wstring name, value;
                for (uint32_t c : s.Kids(id)) {
                    std::wstring t = TextOf(c);
                    if (t.empty()) continue;
                    if (name.empty()) name = t;
                    else if (Snapshot::Visible(c)) value = t;
                }
                if (!name.empty()) { Add(id, name + L": " + value, K_TEXT, false); return; }
            }
            if (p == cls::createNav) {
                std::vector<std::wstring> t;
                s.Texts(id, t);
                std::wstring label = t.empty() ? L"Unlabeled" : Join(t);
                // on the last step, Next makes the character
                if (label == L"Next") {
                    std::vector<std::wstring> st;
                    for (uint32_t sib : s.Kids(ParentId(id)))
                        if (FrameProc(sib) == cls::createStep) s.Texts(sib, st);
                    size_t slash = st.empty() ? std::wstring::npos : st[0].find(L'/');
                    if (slash != std::wstring::npos && st[0].substr(0, slash) == st[0].substr(slash + 1))
                        label = L"Next, creates the character";
                }
                Add(id, label, K_BUTTON, true);
                return;
            }
            if (p == cls::createStep) {
                std::wstring t = TextOf(id);
                std::vector<std::wstring> tt;
                s.Texts(id, tt);
                if (!tt.empty()) t = tt[0];
                size_t slash = t.find(L'/');
                if (slash != std::wstring::npos) t = L"Step " + t.substr(0, slash) + L" of " + t.substr(slash + 1);
                Add(id, t, K_TEXT, false);
                return;
            }
            if (p == cls::createModel) {
                // the models of a step in order: the five races (race order), or the two genders
                std::vector<uint32_t> models;
                for (uint32_t sib : s.Kids(ParentId(id)))
                    if (FrameProc(sib) == cls::createModel && Snapshot::Visible(sib)) models.push_back(sib);
                size_t k = std::find(models.begin(), models.end(), id) - models.begin();
                static const wchar_t* races[] = {L"Asura", L"Charr", L"Human", L"Norn", L"Sylvari"};
                static const wchar_t* genders[] = {L"Male", L"Female"};
                std::wstring name = CachedTip(id);
                if (name.empty() && models.size() == 5 && k < 5) name = races[k];
                if (name.empty() && models.size() == 2 && k < 2) name = genders[k];
                if (name.empty()) name = L"Choice " + std::to_wstring(k + 1);
                Add(id, name, K_CHOICE, true);
                return;
            }
            if (p == cls::createProfession) {
                std::wstring name;
                for (uint32_t c : s.Kids(id))
                    if (name.empty() && FrameProc(c) == cls::text) name = TextOf(c);
                if (FrameState(id) & 0x10) {
                    std::wstring why = CachedTip(id);
                    name += L", locked" + (why.empty() ? L"" : L", " + why);
                }
                Add(id, name, K_CHOICE, true);
                return;
            }
            if (p == cls::bioOption) {
                Add(id, CachedTip(id), K_CHOICE, true);  // its name comes from its tooltip
                return;
            }
            if (p == cls::appearanceButton || p == cls::dyeButton) {
                // "Head Options" (its text without the colon), else its tooltip (the features under it)
                std::wstring name;
                for (uint32_t c : s.Kids(id))
                    if (name.empty() && Snapshot::Visible(c)) name = TextOf(c);
                while (!name.empty() && (name.back() == L':' || name.back() == L' ')) name.pop_back();
                if (name.empty()) name = CachedTip(id);
                Add(id, name, K_ENTRY, true);
                return;
            }
            if (p == cls::styleOption) {
                std::vector<uint32_t> opts;  // numbered in the order they are listed
                for (uint32_t sib : visual ? Snapshot::VisualOrder(s.Kids(ParentId(id))) : s.Ordered(ParentId(id)))
                    if (FrameProc(sib) == cls::styleOption && Snapshot::Visible(sib)) opts.push_back(sib);
                size_t k = std::find(opts.begin(), opts.end(), id) - opts.begin();
                std::wstring tip = CachedTip(id);
                Add(id, tip.empty() ? L"Style " + std::to_wstring(k + 1) + L" of " + std::to_wstring(opts.size()) : tip, K_CHOICE, true);
                return;
            }
            if (p == cls::stylePager) { Add(id, L"More styles", K_BUTTON, true); return; }
            if (p == cls::palette && s.Find(id, cls::swatch)) {  // the class is also a plain grid (character slots)
                // one item; Left / Right choose its colors. Its name is the label beside it.
                std::wstring name;
                for (uint32_t sib : s.Kids(ParentId(id)))
                    if (FrameProc(sib) == cls::label && name.empty()) name = TextOf(sib);
                Add(id, name.empty() ? L"Colors" : name, K_PALETTE, true);
                return;
            }
            if (p == cls::appearanceHeader) {
                // "Editing: Body Features, Height"
                std::vector<std::wstring> t;
                s.Texts(id, t);
                for (auto& x : t) while (!x.empty() && (x.back() == L':' || x.back() == L' ')) x.pop_back();
                if (!t.empty()) Add(id, L"Editing: " + Join(t), K_TEXT, false);
                return;
            }
            if (p == cls::nameRule) {
                // the rule and whether the name meets it: its icon is the same as the always met
                // maximum length rule's when met
                std::wstring text;
                uintptr_t icon = 0, metIcon = 0;
                for (uint32_t c : s.Kids(id)) {
                    if (FrameProc(c) == cls::label) text = TextOf(c);
                    else if (FrameProc(c) == cls::nameRuleIcon) { uintptr_t fp = FramePtr(c), in = 0; if (fp && Read(fp + 0x228, in) && in) Read(in + 0x18, icon); }
                }
                for (uint32_t sib : s.Kids(ParentId(id))) {
                    if (FrameProc(sib) != cls::nameRule) continue;
                    std::wstring st;
                    uintptr_t ic = 0;
                    for (uint32_t c : s.Kids(sib)) {
                        if (FrameProc(c) == cls::label) st = TextOf(c);
                        else if (FrameProc(c) == cls::nameRuleIcon) { uintptr_t fp = FramePtr(c), in = 0; if (fp && Read(fp + 0x228, in) && in) Read(in + 0x18, ic); }
                    }
                    if (st.find(L"maximum") != std::wstring::npos) metIcon = ic;
                }
                if (!text.empty()) {
                    if (metIcon && icon) text += icon == metIcon ? L" Met." : L" Not met yet.";
                    Add(id, text, K_TEXT, false);
                }
                return;
            }
            if (p == cls::templateTab) {
                // its number is the label two levels in; a locked one (bought with gems) is left out
                std::wstring num;
                for (uint32_t c : s.Kids(id))
                    for (uint32_t cc : s.Kids(c))
                        if (num.empty() && FrameProc(cc) == cls::label && Snapshot::Visible(cc)) num = TextOf(cc);
                if (!num.empty()) Add(id, L"Template " + num, K_ENTRY, true);
                return;
            }
            if (p == cls::dropdown) { Add(id, LabelFor(id), K_DROPDOWN, true); return; }
            if (p == cls::slider) {
                std::wstring label = LabelFor(id);
                if (label.empty())  // character creation: the feature being edited ("Height")
                    for (uint32_t a = ParentId(id); a; a = ParentId(a))
                        if (FrameProc(a) == cls::appearancePanel) {
                            for (uint32_t c : s.Kids(a))
                                if (FrameProc(c) == cls::appearanceHeader) {
                                    std::vector<std::wstring> t;
                                    s.Texts(c, t);
                                    if (!t.empty()) label = t.back();
                                }
                            break;
                        }
                Add(id, label, K_SLIDER, true);
                return;
            }
            if (p == cls::charSlot) {
                std::vector<std::wstring> t;
                s.Texts(id, t);
                std::wstring label;
                std::wstring name = NameFromSlotTip(CachedTip(id));
                if (!t.empty()) label = (name.empty() ? L"Character" : name) + L", level " + t[0];
                else if (s.AnyVisible(id, cls::image)) label = L"Locked slot";
                else label = L"Empty slot, create a character";
                Add(id, label, K_SLOT, true);
                return;
            }
            std::wstring own = TextOf(id);
            if (!own.empty() && p == cls::label)  // a palette's name is read with the palette
                for (uint32_t sib : s.Kids(ParentId(id)))
                    if (FrameProc(sib) == cls::palette) return;
            if (!own.empty()) { Add(id, own, K_TEXT, false); return; }
        }
        // A small group of texts with nothing to press in it reads as one line ("Mastery Rank, 0").
        if (!s.HasInteractive(id)) {
            std::vector<std::wstring> t;
            s.Texts(id, t);
            t.erase(std::remove(t.begin(), t.end(), std::wstring(L"Complexity:")), t.end());  // shown as icons only
            if (!t.empty() && t.size() <= 3) { Add(id, Join(t), K_TEXT, false); return; }
        }
        // Pair dropdowns and sliders with the label beside them; a slider's value box (the text
        // between its label and it, or after it on the row) is read as its value.
        for (uint32_t c : s.Kids(id)) {
            uintptr_t cp = FrameProc(c);
            if (cp != cls::dropdown && cp != cls::slider && cp != cls::edit) continue;
            uint32_t l = RowLabel(s, id, c);
            if (cp == cls::slider && l && FrameProc(l) != cls::label && FrameProc(l) != cls::text) {
                // the nearest text is the value box; the label is the one before it
                g_sliderValueBox[c] = l;
                consumed[l] = true;
                FRect vr;
                FrameRect(l, vr);
                uint32_t before = 0;
                float bestR = -1e9f;
                for (uint32_t sib : s.Kids(id)) {
                    FRect r;
                    if (sib == l || sib == c || TextOf(sib).empty() || !FrameRect(sib, r)) continue;
                    if (fabsf((r.b + r.t) / 2 - (vr.b + vr.t) / 2) <= 8 && r.r <= vr.l + 4 && r.r > bestR) { before = sib; bestR = r.r; }
                }
                l = before;
            }
            if (l) { labelOf[c] = l; consumed[l] = true; }
        }
        for (uint32_t c : visual ? Snapshot::VisualOrder(s.Kids(id)) : s.Ordered(id)) Walk(c);
    }
};

// Which screen is up, by the scene frames that are visible.
static std::wstring SceneName(Snapshot& s) {
    for (uint32_t r : s.roots) {
        uint32_t c = s.Find(r, cls::createScene);
        if (c && Snapshot::Visible(c)) return L"Character creation";
    }
    for (uint32_t r : s.roots)
        if (s.Find(r, cls::sceneCharSelect)) return L"Character select";
    return L"";
}

// A window's title: the texts directly in it ("Options, Sound Options, shortcut F11"); a menu has
// none. Also sets the window's name and subtitle (the page or tab shown).
static std::wstring WindowTitle(Snapshot& s, uint32_t w) {
    std::vector<std::wstring> t;
    for (uint32_t c : Snapshot::VisualOrder(s.Kids(w))) {
        std::wstring x = TextOf(c);
        FRect r;
        if (x.empty() || !Snapshot::Visible(c) || !FrameRect(c, r)) continue;
        if (x.size() > 2 && x.front() == L'[' && x.back() == L']') x = L"shortcut " + x.substr(1, x.size() - 2);
        t.push_back(x);
    }
    g_windowName = t.empty() ? L"" : t[0];
    g_windowSubtitle = t.size() > 1 && t[1].rfind(L"shortcut ", 0) != 0 ? t[1] : L"";
    if (t.empty()) {  // a confirmation has no title: named after what it confirms
        uint32_t d = s.Find(w, cls::confirmDialog);
        if (d) {
            std::vector<std::wstring> x;
            s.Texts(d, x);
            for (auto line : x) {
                for (auto& ch : line) ch = towlower(ch);
                if (line.find(L"delet") != std::wstring::npos && line.find(L"character") != std::wstring::npos) return L"Delete character";
            }
            return L"Confirm";
        }
    }
    return Join(t);
}

// ---------------------------------------------------------------- navigator

static std::vector<Item> g_items;
static size_t g_index;
static std::wstring g_scene;
static uint32_t g_popup;     // the window or menu on top (0: none)
static uint32_t g_list;      // an open dropdown list in it (0: none)
static std::wstring g_title; // the title of g_popup as last spoken
static std::wstring g_tooltip;
static DWORD g_hoverTick;    // when the mouse was put on g_hoverFor
static uint32_t g_hoverFor;  // the item the mouse was put on, until its tooltip is read
static uint32_t g_pendingSpeak;  // an item without a name, spoken once its tooltip comes
static DWORD g_pendingTick;
static std::atomic<bool> g_navActive{false};
static std::atomic<bool> g_nameTyping{false};  // character creation: the cursor is in the name box
static std::atomic<bool> g_onSlider{false};
static std::atomic<bool> g_inWindow{false};
static std::atomic<bool> g_frontEnd{false};  // character select (for the keyboard thread)
static DWORD g_clickTick;
static uint32_t g_clickedId;
static uint32_t g_watchId;   // a control whose new state is read shortly after it was used
static DWORD g_watchTick;

// F10 in the world: the menu bar (the icons at the top left: Game Menu, Contacts, Hero, Inventory,
// Mail, Guild, Wizard's Vault, Black Lion Trading Company) as a list.
static std::atomic<bool> g_hud{false};

static std::vector<Item> MenuBarItems(Snapshot& s) {
    std::vector<Item> items;
    FRect root;
    if (!FrameRect(1, root)) return items;
    std::vector<std::pair<float, uint32_t>> found;
    std::function<void(uint32_t)> walk = [&](uint32_t id) {
        if (!Snapshot::Visible(id)) return;
        FRect r;
        if (FrameProc(id) == cls::button && FrameRect(id, r) && r.t >= root.t - 1 && r.b >= root.t - 40 && r.l < 400) {
            found.push_back({r.l, id});
            return;
        }
        for (uint32_t c : s.Kids(id)) walk(c);
    };
    for (uint32_t r : s.roots) walk(r);
    std::sort(found.begin(), found.end());
    for (auto& f : found) items.push_back({f.second, IconButtonLabel(s, f.second), K_BUTTON, true});
    return items;
}

// Windows with tabs read in levels: the tabs; Enter on one, that page's categories (when it has
// any); Enter on a category, what is in it. Backspace goes back up.
static int g_scope;                 // 0 tabs, 1 a page's categories, 2 the contents
static std::vector<Item> g_allItems;  // the whole window, whatever the level

static bool WindowTab(const Item& i) { return i.kind == K_TAB && !i.inner; }

static int EffectiveScope(const std::vector<Item>& all) {
    bool tabs = false, cats = false;
    for (auto& i : all) {
        tabs = tabs || WindowTab(i);
        cats = cats || i.kind == K_CATEGORY;
    }
    int sc = g_scope;
    if (sc == 0 && !tabs) sc = 1;
    if (sc == 1 && !cats) sc = 2;
    return sc;
}

static std::vector<Item> ScopeFilter(const std::vector<Item>& all) {
    int sc = EffectiveScope(all);
    std::vector<Item> v;
    for (auto& i : all) {
        bool keep = sc == 0 ? WindowTab(i) : sc == 1 ? i.kind == K_CATEGORY : (!WindowTab(i) && i.kind != K_CATEGORY);
        if (keep) v.push_back(i);
    }
    return v.empty() ? all : v;
}

static std::vector<Item> TalkItems(Snapshot& s);

static std::vector<Item> BuildItems(Snapshot& s) {
    std::vector<Item> items;
    if (!g_popup && g_hud) return MenuBarItems(s);
    if (g_list) {
        for (uint32_t c : Snapshot::VisualOrder(s.Kids(g_list))) {
            if (!Snapshot::Visible(c)) continue;
            std::vector<std::wstring> t;
            s.Texts(c, t);
            if (!t.empty()) items.push_back({c, Join(t), K_OPTION, true});
        }
        return items;
    }
    if (g_popup && g_popup == g_talkRoot) {
        items = TalkItems(s);
        g_allItems = items;
        return items;
    }
    Collector col{s, items, g_popup != 0};
    g_popupForCollect = g_popup;
    g_shownLabels.clear();
    {
        std::function<void(uint32_t)> labels = [&](uint32_t id) {
            if (!Snapshot::Visible(id)) return;
            if (FrameProc(id) == cls::label) {
                std::wstring t = TextOf(id);
                if (!t.empty()) g_shownLabels[t] = true;
            }
            for (uint32_t c : s.Kids(id)) labels(c);
        };
        for (uint32_t r : s.roots) labels(r);
    }
    if (g_popup) {
        for (uint32_t c : s.Kids(g_popup))  // the title is spoken on its own
            if (!TextOf(c).empty()) col.consumed[c] = true;
        for (uint32_t c : Snapshot::VisualOrder(s.Kids(g_popup))) col.Walk(c);
        g_allItems = items;
        return ScopeFilter(items);
    }
    for (uint32_t r : s.roots) col.Walk(r);
    g_allItems = items;
    return items;
}

static std::wstring Describe(const Item& it, size_t i, size_t n) {
    std::wstring s = it.label;
    switch (it.kind) {
    case K_BUTTON:
        s += L", button";
        if (FrameProc(it.id) == cls::button && (FrameState(it.id) & 0x10)) s += L", unavailable";  // greyed out
        break;
    case K_CHECK: s += CheckState(it.id) == 1 ? L", check box, checked" : L", check box, not checked"; break;
    case K_TAB:
        if (s.empty()) s = L"Tab";
        s += TabSelected(it.id) ? L", tab, selected" : L", tab";
        break;
    case K_DROPDOWN: s += (s.empty() ? L"" : L" ") + g_snap.DropdownValue(it.id) + L", dropdown"; break;
    case K_SLIDER: s += (s.empty() ? L"" : L" ") + SliderText(it.id) + L", slider"; break;
    case K_EDIT: {
        std::wstring v = TextOf(it.id);  // what is typed, or the box's hint ("Search.")
        s += (s.empty() ? L"" : L" ") + v + L", edit";
        break;
    }
    case K_SECTION: s += L", section"; break;
    case K_CATEGORY: s += L", category"; break;
    case K_EQUIP: s = (s.empty() ? (g_snap.AnyVisible(it.id, cls::itemIcon) ? L"Equipment slot" : L"Empty slot") : s) + L", slot"; break;
    case K_PALETTE: {
        auto pi = g_paletteIndex.find(it.id);
        s += L", palette, Left and Right choose a color";
        if (pi != g_paletteIndex.end() && pi->second >= 0) s += L", color " + std::to_wstring(pi->second + 1) + L" chosen";
        break;
    }
    case K_CHOICE: {
        if (s.empty()) s = L"Choice";
        std::wstring base = s.substr(0, s.find(L", "));
        if (g_shownLabels.count(base)) s += L", selected";
        break;
    }
    case K_BINDING: s += L", key binding"; break;
    case K_ITEM: s = (s.empty() ? L"Item" : s); break;
    default: break;
    }
    s += L", " + std::to_wstring(i + 1) + L" of " + std::to_wstring(n);
    return s;
}

// Keeps the place on the same frame (or the same label) when the list is rebuilt.
static void Refresh() {
    g_snap.Take();
    uint32_t keepId = g_items.empty() ? 0 : g_items[g_index].id;
    std::wstring keepLabel = g_items.empty() ? L"" : g_items[g_index].label;
    g_items = BuildItems(g_snap);
    {  // the whole list, whenever it is different
        static std::wstring lastList;
        std::wstring all;
        for (auto& it : g_items) all += it.label + L"\n";
        if (all != lastList) {
            lastList = all;
            Log("LIST now %zu items:", g_items.size());
            for (size_t i = 0; i < g_items.size(); ++i) Log("  %zu: %s", i + 1, Narrow(g_items[i].label).c_str());
        }
    }
    g_index = 0;
    bool found = false;
    for (size_t i = 0; i < g_items.size() && !found; ++i)
        if (g_items[i].id == keepId) { g_index = i; found = true; }
    for (size_t i = 0; i < g_items.size() && !found; ++i)
        if (g_items[i].label == keepLabel) { g_index = i; found = true; }
    g_onSlider = !g_items.empty() && (g_items[g_index].kind == K_SLIDER || g_items[g_index].kind == K_PALETTE);
}

static void SetIndexToId(uint32_t id) {
    for (size_t i = 0; i < g_items.size(); ++i)
        if (g_items[i].id == id) g_index = i;
    g_onSlider = !g_items.empty() && (g_items[g_index].kind == K_SLIDER || g_items[g_index].kind == K_PALETTE);
}

// ---- scrolling: an item outside its scrolling area is wheeled into view before it is used

static uint32_t ScrollViewOf(uint32_t id, int& dir) {
    dir = 0;
    FRect r;
    if (!FrameRect(id, r)) return 0;
    for (uint32_t a = ParentId(id); a; a = ParentId(a)) {
        if (FrameProc(a) != cls::scrollView) continue;
        FRect v;
        if (!FrameRect(a, v)) return 0;
        if (r.t > v.t + 1) dir = 1;        // above the view: wheel up
        else if (r.b < v.b - 1) dir = -1;  // below: wheel down
        return a;
    }
    return 0;
}

static void Wheel(uint32_t view, int dir) {
    POINT p;
    if (!FrameCenter(view, p)) return;
    ClientToScreen(g_hwnd, &p);
    SetCursorPos(p.x, p.y);
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = (DWORD)(dir * WHEEL_DELTA);
    SendInput(1, &in, sizeof in);
}

enum Action { ACT_NONE, ACT_HOVER, ACT_CLICK, ACT_DOUBLE, ACT_RIGHT };

static DWORD WINAPI RightClickThread(void* arg) {
    POINT p = *(POINT*)arg;
    delete (POINT*)arg;
    ClientToScreen(g_hwnd, &p);
    SetCursorPos(p.x, p.y);
    Sleep(60);
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
    SendInput(1, &in, sizeof in);
    Sleep(40);
    in.mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    SendInput(1, &in, sizeof in);
    return 0;
}

static DWORD WINAPI DoubleClickThread(void* arg) {
    POINT p = *(POINT*)arg;
    delete (POINT*)arg;
    ClientToScreen(g_hwnd, &p);
    SetCursorPos(p.x, p.y);
    Sleep(60);
    INPUT in = {};
    in.type = INPUT_MOUSE;
    for (int i = 0; i < 2; ++i) {
        in.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        SendInput(1, &in, sizeof in);
        Sleep(30);
        in.mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &in, sizeof in);
        Sleep(60);
    }
    return 0;
}
static uint32_t g_scrollItem;
static Action g_scrollAction;
static int g_scrollTries;

static void DoAction(uint32_t id, Action a);

// Runs the action now if the item is in view, else starts wheeling toward it (see Tick).
static void WhenVisible(uint32_t id, Action a) {
    int dir;
    ScrollViewOf(id, dir);
    if (!dir) { DoAction(id, a); return; }
    g_scrollItem = id;
    g_scrollAction = a;
    g_scrollTries = 0;
}

// The mouse rests on the current item, so the game shows its tooltip (read when it appears).
static void HoverItem(uint32_t id) {
    POINT p;
    if (!FrameCenter(id, p) || Covered(p) || GetForegroundWindow() != g_hwnd) return;
    ClientToScreen(g_hwnd, &p);
    SetCursorPos(p.x, p.y);
    g_hoverFor = id;
    // the same tooltip as the last item's still counts as this one's, once the game has had a
    // moment to replace it
    g_tooltip.clear();
    g_hoverTick = GetTickCount();
}

static void DoAction(uint32_t id, Action a) {
    if (a == ACT_HOVER) HoverItem(id);
    if (a == ACT_DOUBLE || a == ACT_RIGHT) {
        POINT p;
        if (!FrameCenter(id, p) || Covered(p)) { Say(L"Can't reach that"); return; }
        g_clickTick = GetTickCount();
        CloseHandle(CreateThread(nullptr, 0, a == ACT_RIGHT ? RightClickThread : DoubleClickThread, new POINT(p), 0, nullptr));
    }
    if (a == ACT_CLICK) {
        g_clickTick = GetTickCount();
        g_clickedId = id;
        g_watchId = id;
        g_watchTick = GetTickCount();
        // Buttons and check boxes are pressed through CtlBtn's own click message (0x4c), the way
        // the game presses them: no mouse, nothing in the way, no need to be on screen.
        if (FrameProc(id) == cls::button) {
            Log("press frame %u (button message)", id);
            if (SendFrameMessage(id, 0x4c, nullptr, nullptr)) return;
        }
        POINT p;
        if (!FrameCenter(id, p)) { Say(L"Can't press that"); return; }
        ClickAt(p);
    }
}

static void HoverCurrent() {
    g_hoverFor = 0;
    if (g_items.empty()) return;
    if (g_items[g_index].kind == K_PALETTE) return;  // its middle color's tooltip would be read as if chosen
    WhenVisible(g_items[g_index].id, ACT_HOVER);
}

static void SpeakCurrent(bool interrupt = true) {
    if (g_items.empty()) { Say(L"Nothing here", interrupt); return; }
    const Item& it = g_items[g_index];
    HoverCurrent();
    if ((it.label.empty() || it.label == L"Unlabeled") && g_hoverFor == it.id) {
        // its name comes from its tooltip: wait for it (Tick), up to 600 ms
        g_pendingSpeak = it.id;
        g_pendingTick = GetTickCount();
        if (interrupt) StopSpeech();
        return;
    }
    Say(Describe(it, g_index, g_items.size()), interrupt);
}

// The first item to land on for a screen.
static size_t StartIndex() {
    for (size_t i = 0; i < g_items.size(); ++i)
        if (g_items[i].clickable && g_items[i].label == L"Play") return i;
    // a step of character creation: the chosen option, else the first one
    for (size_t i = 0; i < g_items.size(); ++i)
        if (g_items[i].kind == K_CHOICE && Describe(g_items[i], i, g_items.size()).find(L", selected") != std::wstring::npos) return i;
    for (size_t i = 0; i < g_items.size(); ++i)
        if (g_items[i].kind == K_CHOICE) return i;
    for (size_t i = 0; i < g_items.size(); ++i)
        if (g_items[i].clickable) return i;
    return 0;
}

// Character creation: the step's name and number ("Select Race, step 1 of 10").
static std::wstring CreationStep(Snapshot& s) {
    std::wstring title, count;
    std::function<void(uint32_t)> walk = [&](uint32_t id) {
        if (!Snapshot::Visible(id)) return;
        uintptr_t p = FrameProc(id);
        if (p == cls::createTitle || p == cls::createStep) {
            std::vector<std::wstring> t;
            s.Texts(id, t);
            if (!t.empty()) (p == cls::createTitle ? title : count) = t[0];
            return;
        }
        for (uint32_t c : s.Kids(id)) walk(c);
    };
    for (uint32_t r : s.roots) walk(r);
    size_t slash = count.find(L'/');
    if (slash != std::wstring::npos) count = L"step " + count.substr(0, slash) + L" of " + count.substr(slash + 1);
    return title + (count.empty() ? L"" : (title.empty() ? L"" : L", ") + count);
}

static std::wstring ScreenSummary() {
    if (g_popup) return g_title.empty() ? L"Menu" : g_title;
    std::wstring s = g_scene;
    if (g_scene == L"Character creation") {
        std::wstring step = CreationStep(g_snap);
        if (!step.empty()) s += L". " + step;
    }
    if (g_scene == L"Character select") {
        // the selected character's panel: name, then the lines under it
        for (auto& it : g_items) {
            if (it.clickable || it.label.empty()) continue;
            uintptr_t p = FrameProc(ParentId(it.id));
            if (p == cls::charInfoPanel || FrameProc(it.id) == cls::charInfoRow) s += L". " + it.label;
        }
    }
    return s;
}

static void OnSceneChange() {
    Refresh();
    g_index = StartIndex();
    if (g_scene.empty()) return;
    Say(ScreenSummary() + L". " + (g_items.empty() ? L"" : Describe(g_items[g_index], g_index, g_items.size())));
}

// ---- sliders: dragged with the mouse from where the thumb is to the new value

struct DragArgs { POINT from, to; };
static DWORD WINAPI DragThread(void* arg) {
    DragArgs d = *(DragArgs*)arg;
    delete (DragArgs*)arg;
    ClientToScreen(g_hwnd, &d.from);
    ClientToScreen(g_hwnd, &d.to);
    SetCursorPos(d.from.x, d.from.y);
    Sleep(50);
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    SendInput(1, &in, sizeof in);
    for (int i = 1; i <= 6; ++i) {
        Sleep(25);
        SetCursorPos(d.from.x + (d.to.x - d.from.x) * i / 6, d.from.y);
    }
    Sleep(40);
    in.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, &in, sizeof in);
    return 0;
}

static void AdjustSlider(uint32_t id, int dir, bool fine) {
    SliderInfo si;
    FRect r;
    if (!ReadSlider(id, si) || !FrameRect(id, r)) { Say(L"Can't change that"); return; }
    float step = (fine || si.steps <= 20) ? 1.0f / si.steps : 0.05f;
    float target = std::min(1.0f, std::max(0.0f, si.pos + dir * step));
    if (target == si.pos) { Say(SliderText(id)); return; }
    float track = (r.r - r.l) - si.thumb, y = (r.b + r.t) / 2;
    POINT a, b;
    if (!ToClient(id, r.l + si.thumb / 2 + si.pos * track, y, a) || !ToClient(id, r.l + si.thumb / 2 + target * track, y, b)) return;
    CloseHandle(CreateThread(nullptr, 0, DragThread, new DragArgs{a, b}, 0, nullptr));
    g_watchId = id;
    g_watchTick = GetTickCount();
}

// A panel in the world with a button to press and no window around it: a story chapter's reward
// ("Defending Shaemoor Completed! Reward 72 1,320 Accept"). Said when it appears; Enter presses
// its button (the game's own button message: no mouse needed), and Enter goes to chat again once
// it is gone.
static bool IsAcceptLabel(const std::wstring& l) {
    // only these: Enter is chat in the world, so it is taken only while such a button is showing
    return l.rfind(L"Accept", 0) == 0 || l.rfind(L"Claim", 0) == 0;
}

static std::wstring ButtonLabel(Snapshot& s, uint32_t id) {
    std::vector<std::wstring> t;
    s.Texts(id, t);
    return t.empty() ? CleanText(InstanceText(id)) : t[0];
}

static void WatchWorldButton(Snapshot& s) {
    uint32_t found = 0;
    std::wstring label;
    std::function<void(uint32_t)> walk = [&](uint32_t id) {
        if (found || !Snapshot::Visible(id)) return;
        if (FrameProc(id) == cls::button) {
            std::wstring l = ButtonLabel(s, id);
            FRect r;
            if (IsAcceptLabel(l) && !(FrameState(id) & 0x10) && FrameRect(id, r)) { found = id; label = l; }
            return;
        }
        for (uint32_t c : s.Kids(id)) walk(c);
    };
    for (uint32_t r : s.roots) walk(r);
    uint32_t prev = g_worldButton.exchange(found);
    if (!found || found == prev) return;
    // what the panel says: the texts around the button, up the panel while it stays small
    uint32_t panel = found;
    std::vector<std::wstring> texts;
    for (int up = 0; up < 4; ++up) {
        uint32_t parent = ParentId(panel);
        if (!parent) break;
        std::vector<std::wstring> t;
        s.Texts(parent, t);
        if (t.size() > 16) break;
        panel = parent;
        texts = t;
    }
    std::wstring said;
    for (auto& x : texts)
        if (x != label && !x.empty()) said += (said.empty() ? L"" : L", ") + x;
    Log("world panel with '%s' (frame %u): %s", Narrow(label).c_str(), found, Narrow(said).c_str());
    Say((said.empty() ? std::wstring() : said + L". ") + L"Enter presses " + label, false);
}

// The game's interact prompt ("Talk [F]", "Open [F]", "Entertain [F]": the action and its key),
// when one is showing; "" when none. *verb gets the action alone ("Talk").
static std::wstring CurrentPrompt(std::wstring* verb = nullptr, std::wstring* key = nullptr) {
    std::lock_guard<std::mutex> lk(g_textLock);
    for (auto& e : g_texts) {
        const std::wstring& tx = e.second.text;
        if (tx.size() < 5 || tx.size() > 48 || tx.back() != L']') continue;
        size_t b = tx.rfind(L" [");
        if (b == std::wstring::npos || b == 0 || tx.size() - b > 12) continue;
        if (e.second.proc != FrameProc(e.first) || !Snapshot::Visible(e.first)) continue;
        FRect r;
        if (!FrameRect(e.first, r)) continue;
        if (verb) *verb = tx.substr(0, b);
        if (key) *key = tx.substr(b + 2, tx.size() - b - 3);
        return tx;
    }
    return L"";
}

// Whether the game says the player is downed or defeated ("You are downed", "You are defeated."):
// a walk cannot go on.
static std::wstring DownedText() {
    std::lock_guard<std::mutex> lk(g_textLock);
    for (auto& e : g_texts) {
        const std::wstring& tx = e.second.text;
        if (tx.rfind(L"You are defeated", 0) != 0 && tx.rfind(L"You are downed", 0) != 0) continue;
        if (e.second.proc != FrameProc(e.first) || !Snapshot::Visible(e.first)) continue;
        FRect r;
        if (FrameRect(e.first, r)) return tx;
    }
    return L"";
}

// Whether the prompt's action is one that opens the way (a door, gate, lever), not talking to
// someone or picking something up.
static bool OpensTheWay(const std::wstring& verb) {
    static const wchar_t* verbs[] = {L"Open", L"Close", L"Use", L"Pull", L"Push", L"Activate", L"Unlock", L"Lift", L"Raise",
                                     L"Lower", L"Interact", L"Turn", L"Operate", nullptr};
    for (const wchar_t* const* v = verbs; *v; ++v)
        if (verb == *v || verb.rfind(std::wstring(*v) + L" ", 0) == 0) return true;
    return false;
}

static std::wstring InteractTarget(const std::wstring& verb);  // world.inc: who or what the prompt is for
static bool IsWalking();

// The interact prompt, said as it comes: "Farmer Diah: Talk, F". Quiet while auto walk runs (it
// passes many); said again when it changes to another action or another target.
static void WatchInteractPrompt() {
    static std::wstring last, lastPrompt;
    static DWORD lastLook;
    std::wstring verb, key;
    std::wstring prompt = CurrentPrompt(&verb, &key);
    if (prompt.empty()) { last.clear(); lastPrompt.clear(); return; }
    if (IsWalking()) return;
    DWORD tick = GetTickCount();
    if (prompt == lastPrompt && tick - lastLook < 500) return;  // who it is for, looked at twice a second at most
    lastPrompt = prompt;
    lastLook = tick;
    std::wstring target = InteractTarget(verb);
    std::wstring now = target + L"|" + prompt;
    if (now == last) return;
    last = now;
    std::wstring s = (target.empty() ? L"" : target + L": ") + verb + L", " + key;
    Log("interact prompt: %s", Narrow(s).c_str());
    Say(s, false);
}

static void PressWorldButton() {
    uint32_t id = g_worldButton;
    if (!id || !Snapshot::Visible(id)) { g_worldButton = 0; Say(L"Nothing to press"); return; }
    Snapshot s;
    s.Take();
    std::wstring label = ButtonLabel(s, id);
    DoAction(id, ACT_CLICK);
    Say(label + L", pressed");
}

// ---------------------------------------------------------------- talking to NPCs
// The game's conversation panel (an NPC's name, what they say, your answers under it) is not one of
// the windows the navigator knows by class. It is found from what the game writes on screen just
// after you press F (interact): the panel holding the long line said and the texts around it. It
// then works as a window: read when it opens and whenever it says something new ("Farmhand Rebecca:
// Jeb and his wife are great to work for. 1 answer: That's nice."), Up and Down go through the
// answers, Enter gives the one you are on. The panel's class is logged, so it can be known by class.
// (g_interactTick, g_talkRoot, g_talkClass: at the top of this file.)
struct TalkText { uint32_t id; std::wstring text; FRect r; };

static bool HasLetter(const std::wstring& t) {
    for (wchar_t c : t)
        if (iswalpha(c)) return true;
    return false;
}

// The panel's texts in reading order (top to bottom), each once.
static std::vector<TalkText> TalkTexts(Snapshot& s, uint32_t root) {
    std::vector<uint32_t> ids;
    std::function<void(uint32_t)> walk = [&](uint32_t id) {
        if (!Snapshot::Visible(id)) return;
        FRect r;
        std::wstring t = TextOf(id);
        if (!t.empty() && HasLetter(t) && FrameRect(id, r)) ids.push_back(id);
        for (uint32_t c : s.Kids(id)) walk(c);
    };
    walk(root);
    std::vector<TalkText> out;
    std::unordered_map<std::wstring, bool> seen;
    for (uint32_t id : Snapshot::VisualOrder(ids)) {
        std::wstring t = TextOf(id);
        if (seen[t]) continue;
        seen[t] = true;
        FRect r{};
        FrameRect(id, r);
        out.push_back({id, t, r});
    }
    return out;
}

// What is said (the longest text), and the answers: the texts below it.
static size_t TalkBody(const std::vector<TalkText>& t) {
    size_t body = 0;
    for (size_t i = 1; i < t.size(); ++i)
        if (t[i].text.size() > t[body].text.size()) body = i;
    return body;
}
static bool TalkAnswer(const std::vector<TalkText>& t, size_t i, size_t body) { return i != body && t[i].r.t < t[body].r.b + 1; }

// The conversation panel and its parts, by class (learned from the game: the panel, the box with
// the NPC's name, the box with what is said, and each answer's row).
namespace talk {
const uintptr_t panel = 0x489c40, speaker = 0x48d6f0, body = 0x48dc50, answer = 0x4913f0;
}

// Which part of the panel a text is in: 1 the name, 2 what is said, 3 an answer (*row its row), 0 other.
static int TalkRole(uint32_t id, uint32_t root, uint32_t* row) {
    for (uint32_t p = ParentId(id), up = 0; p && p != root && up < 6; p = ParentId(p), ++up) {
        uintptr_t c = FrameProc(p);
        if (c == talk::speaker) return 1;
        if (c == talk::body) return 2;
        if (c == talk::answer) { if (row) *row = p; return 3; }
    }
    return 0;
}

static uint32_t FindTalk(Snapshot& s) {
    if (g_talkRoot && FrameValid(g_talkRoot) && Snapshot::Visible(g_talkRoot) && FrameProc(g_talkRoot) == talk::panel) return g_talkRoot;
    g_talkRoot = 0;
    std::function<void(uint32_t)> walk = [&](uint32_t id) {
        if (g_talkRoot || !Snapshot::Visible(id)) return;
        if (FrameProc(id) == talk::panel) {
            if (!TalkTexts(s, id).empty()) g_talkRoot = id;
            return;
        }
        for (uint32_t c : s.Kids(id)) walk(c);
    };
    for (uint32_t r : s.roots) walk(r);
    if (g_talkRoot) g_talkClass = talk::panel;
    return g_talkRoot;
}

static std::vector<Item> TalkItems(Snapshot& s) {
    std::vector<Item> items;
    auto t = TalkTexts(s, g_talkRoot);
    if (t.empty()) return items;
    std::wstring who, said;
    uint32_t sayId = 0;
    std::vector<std::pair<uint32_t, std::wstring>> answers;
    for (auto& x : t) {
        uint32_t row = 0;
        int role = TalkRole(x.id, g_talkRoot, &row);
        if (role == 1) who = who.empty() ? x.text : who;
        else if (role == 3) answers.push_back({row ? row : x.id, x.text});
        else {  // what is said (and anything else in the panel, in reading order)
            said += (said.empty() ? L"" : L" ") + x.text;
            if (!sayId) sayId = x.id;
        }
    }
    if (!said.empty() || !who.empty())
        items.push_back({sayId ? sayId : t[0].id, who.empty() ? said : (said.empty() ? who : who + L": " + said), K_TEXT, false});
    for (auto& a : answers) items.push_back({a.first, a.second, K_OPTION, true});
    return items;
}
// "Farmhand Rebecca: Jeb and his wife are great to work for. 1 answer. That's nice, 2 of 2"
static std::wstring TalkSummary() {
    size_t answers = 0;
    for (auto& it : g_items) answers += it.kind == K_OPTION;
    std::wstring s = g_items.empty() ? L"Conversation" : g_items[0].label;
    s += L". " + (answers ? std::to_wstring(answers) + (answers == 1 ? L" answer; Up and Down, Enter answers" : L" answers; Up and Down, Enter answers")
                          : std::wstring(L"No answers"));
    return s;
}

enum NavKey {
    KEY_NEXT, KEY_PREV, KEY_FIRST, KEY_LAST, KEY_ACTIVATE, KEY_READ_ALL, KEY_REPEAT,
    KEY_LEFT, KEY_RIGHT, KEY_LEFT_FINE, KEY_RIGHT_FINE, KEY_NEXT_TAB, KEY_PREV_TAB,
    KEY_ACTIVATE_ALT, KEY_CAPTURED, KEY_HUD, KEY_HUD_CLOSE,
    KEY_SCAN_CAT_NEXT, KEY_SCAN_CAT_PREV, KEY_SCAN_NEXT, KEY_SCAN_PREV, KEY_SCAN_TURN, KEY_SCAN_WALK,
    KEY_SCAN_REPEAT, KEY_WALK_STOP, KEY_TRACKER, KEY_WALK_STATUS, KEY_BACK, KEY_TO_LAND, KEY_MARK, KEY_TURN_OBJECTIVE,
    KEY_WORLD_ACCEPT
};

// After Enter on a tab or category the game redraws the page; its new list is said a moment later.
static DWORD g_scopeAnnounce;
static std::wstring g_scopeName;

static void EnterScope(int scope, const std::wstring& name) {
    g_scope = scope;
    g_scopeName = name;
    g_scopeAnnounce = GetTickCount() + 350;
}

static void AnnounceScope() {
    if (!g_scopeAnnounce || GetTickCount() < g_scopeAnnounce) return;
    g_scopeAnnounce = 0;
    Refresh();
    g_index = 0;
    for (size_t i = 0; i < g_items.size(); ++i)
        if (WindowTab(g_items[i]) && TabSelected(g_items[i].id)) { g_index = i; break; }
    int sc = EffectiveScope(g_allItems);
    std::wstring what = sc == 0 ? L"tabs" : sc == 1 ? L"categories" : L"items";
    std::wstring s = g_scopeName + L". " + std::to_wstring(g_items.size()) + L" " + what + L". ";
    if (!g_items.empty()) s += Describe(g_items[g_index], g_index, g_items.size());
    Say(s);
    HoverCurrent();
}

// Rebinding a key: the slot is double-clicked as the game asks, then the very next key pressed
// goes to the game untouched (g_capture), and the row is read again with its new key.
static std::atomic<bool> g_capture{false};
static uint32_t g_bindRow;
static DWORD g_bindTick;

static void StartRebind(uint32_t row, int slot) {
    std::vector<uint32_t> slots;
    for (uint32_t c : g_snap.Kids(row)) if (FrameProc(c) == cls::bindSlot) slots.push_back(c);
    if ((size_t)slot >= slots.size()) { Say(L"No key slot there"); return; }
    WhenVisible(slots[slot], ACT_DOUBLE);
    g_capture = true;
    g_bindRow = row;
    Say(slot == 0 ? L"Press the new key" : L"Press the new second key");
}

static void SwitchTab(int dir) {
    std::vector<size_t> tabs;
    for (size_t i = 0; i < g_allItems.size(); ++i) if (WindowTab(g_allItems[i])) tabs.push_back(i);
    if (tabs.empty()) { Say(L"No tabs here"); return; }
    size_t cur = 0;
    for (size_t k = 0; k < tabs.size(); ++k) if (TabSelected(g_allItems[tabs[k]].id)) cur = k;
    size_t next = (cur + tabs.size() + dir) % tabs.size();
    const Item& t = g_allItems[tabs[next]];
    DoAction(t.id, ACT_CLICK);
    if (g_scope > 0) EnterScope(1, t.label);  // in a page: the new tab's page
}

static void OnNavKey(NavKey k) {
    switch (k) {  // the scanner (world.inc)
    case KEY_SCAN_CAT_NEXT: ScanCategory(1); return;
    case KEY_SCAN_CAT_PREV: ScanCategory(-1); return;
    case KEY_SCAN_NEXT: ScanStep(1); return;
    case KEY_SCAN_PREV: ScanStep(-1); return;
    case KEY_SCAN_REPEAT: ScanRepeat(); return;
    case KEY_SCAN_TURN: StartTurn(); return;
    case KEY_TURN_OBJECTIVE: TurnToObjective(); return;
    case KEY_WORLD_ACCEPT: PressWorldButton(); return;
    case KEY_SCAN_WALK: StartWalk(); return;
    case KEY_WALK_STOP: StopWalk(L"Stopped"); return;
    case KEY_TRACKER: ReadTracker(); return;
    case KEY_WALK_STATUS: WalkStatus(); return;
    case KEY_TO_LAND: StartToLand(); return;
    case KEY_MARK: MarkProblem(); return;
    default: break;
    }
    if (k == KEY_HUD || k == KEY_HUD_CLOSE) {
        bool open = k == KEY_HUD && !g_hud;
        g_hud = open;
        g_navActive = open || g_popup || !g_scene.empty();
        if (!open) { Say(L"Menu bar closed"); return; }
        Refresh();
        g_index = 0;
        Say(L"Menu bar. " + (g_items.empty() ? std::wstring(L"Nothing here") : L""));
        if (!g_items.empty()) SpeakCurrent(false);
        return;
    }
    Refresh();
    size_t n = g_items.size();
    if (!n) { Say(L"Nothing here"); return; }
    g_scrollItem = 0;
    const Item& cur = g_items[g_index];
    switch (k) {
    case KEY_NEXT: g_index = (g_index + 1) % n; SpeakCurrent(); break;
    case KEY_PREV: g_index = (g_index + n - 1) % n; SpeakCurrent(); break;
    case KEY_FIRST: g_index = 0; SpeakCurrent(); break;
    case KEY_LAST: g_index = n - 1; SpeakCurrent(); break;
    case KEY_REPEAT: Say(ScreenSummary() + L". " + Describe(cur, g_index, n)); break;
    case KEY_READ_ALL: {
        std::wstring all = ScreenSummary() + L". ";
        for (size_t i = 0; i < n; ++i) all += Describe(g_items[i], i, n) + L". ";
        Say(all);
        break;
    }
    case KEY_ACTIVATE:
        // Known controls are pressed their own way; anything else (list entries of classes not
        // named yet) is clicked where the game drew it. A tab or a category opens its level.
        if (cur.kind == K_EDIT && g_nameTyping)
            Say(g_popup ? L"Type the name here, then go to Delete and press Enter." : L"Type the name here. To make the character, go to Next and press Enter.");
        else if (WindowTab(cur) && TabState(cur.id) != 2) { std::wstring n = cur.label; WhenVisible(cur.id, ACT_CLICK); EnterScope(1, n); }
        else if (cur.kind == K_CATEGORY && CategoryLocked(cur.id)) Say(cur.label);
        else if (cur.kind == K_CATEGORY) { std::wstring n = cur.label; WhenVisible(cur.id, ACT_CLICK); EnterScope(2, n); }
        else if (FrameProc(cur.id) == cls::categoryBack) { WhenVisible(cur.id, ACT_CLICK); EnterScope(1, L"Categories"); }
        else if (cur.kind == K_ITEM) WhenVisible(cur.id, ACT_DOUBLE);  // use, equip, open (the game's double-click)
        else if (cur.kind == K_BINDING) StartRebind(cur.id, 0);
        else if (FrameProc(cur.id) == cls::button) DoAction(cur.id, ACT_CLICK);  // pressed by message, wherever it is
        else WhenVisible(cur.id, ACT_CLICK);
        break;
    case KEY_ACTIVATE_ALT:
        if (cur.kind == K_ITEM || cur.kind == K_EQUIP) WhenVisible(cur.id, ACT_RIGHT);  // its menu (Equip, Salvage, Destroy...)
        else if (cur.kind == K_BINDING) StartRebind(cur.id, 1);
        else if (FrameProc(cur.id) == cls::button) DoAction(cur.id, ACT_CLICK);
        else WhenVisible(cur.id, ACT_CLICK);
        break;
    case KEY_CAPTURED:
        g_bindTick = GetTickCount();  // the row is read again in Tick
        break;
    case KEY_LEFT: case KEY_RIGHT: case KEY_LEFT_FINE: case KEY_RIGHT_FINE:
        if (cur.kind == K_PALETTE) {
            // the next or previous color of the palette, in reading order, clicked
            std::vector<uint32_t> sw;
            for (uint32_t c : Snapshot::VisualOrder(g_snap.Kids(cur.id)))
                if (FrameProc(c) == cls::swatch && Snapshot::Visible(c)) sw.push_back(c);
            if (sw.empty()) { Say(L"No colors"); break; }
            int dir = (k == KEY_LEFT || k == KEY_LEFT_FINE) ? -1 : 1;
            auto pi = g_paletteIndex.find(cur.id);
            int i = pi == g_paletteIndex.end() || pi->second < 0 ? (dir > 0 ? 0 : (int)sw.size() - 1) : pi->second + dir;
            if (i < 0) i = 0;
            if (i >= (int)sw.size()) i = (int)sw.size() - 1;
            g_paletteIndex[cur.id] = i;
            WhenVisible(sw[i], ACT_CLICK);
            g_swatchTipTick = GetTickCount();  // its name comes in its tooltip ("White"), said when it shows
            Say(L"Color " + std::to_wstring(i + 1) + L" of " + std::to_wstring(sw.size()));
        } else if (cur.kind == K_SLIDER)
            AdjustSlider(cur.id, (k == KEY_LEFT || k == KEY_LEFT_FINE) ? -1 : 1, k == KEY_LEFT_FINE || k == KEY_RIGHT_FINE);
        break;
    case KEY_NEXT_TAB: SwitchTab(1); break;
    case KEY_PREV_TAB: SwitchTab(-1); break;
    case KEY_BACK: {
        int sc = EffectiveScope(g_allItems);
        bool tabs = false, cats = false;
        for (auto& i : g_allItems) { tabs = tabs || WindowTab(i); cats = cats || i.kind == K_CATEGORY; }
        // leaving a category: the game's own back header too, so its page shows the categories
        // again (they are hidden while a category is open)
        uint32_t back = 0;
        for (auto& i : g_allItems) if (FrameProc(i.id) == cls::categoryBack) back = i.id;
        if (sc == 2 && back) {
            WhenVisible(back, ACT_CLICK);
            EnterScope(1, L"Categories");
            g_scopeAnnounce = GetTickCount() + 600;
            break;
        }
        int up = sc - 1;
        if (up == 1 && !cats) up = 0;
        if (up == 0 && !tabs) up = -1;
        if (up < 0) { Say(L"Top level. Escape closes the window"); break; }
        g_scope = up;
        g_scopeName = up == 0 ? L"Tabs" : L"Categories";
        g_scopeAnnounce = GetTickCount();
        AnnounceScope();
        break;
    }
    }
    g_onSlider = !g_items.empty() && (g_items[g_index].kind == K_SLIDER || g_items[g_index].kind == K_PALETTE);
}

// After a click, read what the game wrote in response (a character's details, a message).
static void ReadChangesAfterClick() {
    if (!g_clickTick || GetTickCount() - g_clickTick < 450) return;
    DWORD since = g_clickTick;
    g_clickTick = 0;
    if (g_popup) return;  // in windows the control's own new state is read instead
    Refresh();
    std::vector<std::wstring> changed;
    {
        std::lock_guard<std::mutex> lk(g_textLock);
        for (auto& it : g_items) {
            if (it.clickable) continue;
            auto t = g_texts.find(it.id);
            if (t != g_texts.end() && t->second.tick >= since) changed.push_back(it.label);
        }
    }
    if (!changed.empty()) Say(Join(changed), false);
}

// The new state of a check box or slider just used.
static void ReadWatched() {
    if (!g_watchId || GetTickCount() - g_watchTick < 300) return;
    uint32_t id = g_watchId;
    g_watchId = 0;
    uintptr_t p = FrameProc(id);
    if (p == cls::button) {
        int c = CheckState(id);
        if (c >= 0) Say(c ? L"checked" : L"not checked");
    } else if (p == cls::slider) {
        Say(SliderText(id));
    }
}

// Runs on the window thread every 150 ms.
static void Tick() {
    // (turning and walking run on their own faster timer, see world.inc)
    LogState(false);  // the session log's state line, whether the game is in front or not
    // The game draws its interface only while it is in front; frames would all look undrawn.
    if (GetForegroundWindow() != g_hwnd) return;
    Snapshot s;
    s.Take();
    std::wstring scene = SceneName(s);
    WorldWatch(scene.empty());  // quest changes said at once; names decoded ahead (world.inc)
    uint32_t popup = s.TopPopup();
    if (!popup && scene.empty()) popup = FindTalk(s);  // a conversation with an NPC
    else if (popup != g_talkRoot) g_talkRoot = 0;
    uint32_t focus = FocusId();
    bool typing = focus != 0;
    if (popup) g_hud = false;  // a window opened from the menu bar takes over

    // Typing in a text box: say where on entering, each character as it is typed, and where you
    // are again on leaving. The keys all go to the game meanwhile.
    static uint32_t typingIn;
    static std::wstring typed;
    // Character creation's name step, and the confirmation of deleting a character, keep the cursor
    // in their name box: letters go to it, while Up, Down, Tab, F2, F3 and Enter stay with the
    // navigator (Enter never reaches the box, so nothing is confirmed by accident).
    bool confirming = focus && popup && s.Find(popup, cls::confirmDialog);
    g_nameTyping = focus && (scene == L"Character creation" || confirming);
    if (focus != typingIn) {
        if (focus && confirming) {
            typed = RawTextOf(focus);
            Say(L"Type the character's name to confirm. Up and Down move to Delete and Cancel; Escape cancels.", false);
        } else if (focus && g_nameTyping) {
            typed = RawTextOf(focus);
            Say(L"Type the character's name" + (typed.empty() ? std::wstring() : L", now " + typed) +
                L". Up and Down move to the other items; Next creates the character.", false);
        } else if (focus) {
            std::wstring label;
            for (auto& it : g_items) if (it.id == focus) label = it.label;
            typed = RawTextOf(focus);
            Say(L"Typing" + (label.empty() ? L"" : L" in " + label) + L". " + (typed.empty() ? L"" : typed + L". ") +
                L"Enter or Escape to finish");
        } else if (typingIn && (g_popup || !g_scene.empty())) {
            Refresh();
            if (!g_items.empty() && popup == g_popup) SpeakCurrent();  // a closing window says itself
            if (g_scene == L"Character creation") {  // the name's rules it does not meet yet
                std::wstring unmet;
                bool rules = false;
                for (auto& it : g_items) {
                    if (FrameProc(it.id) != cls::nameRule) continue;
                    rules = true;
                    if (it.label.find(L"Not met yet") != std::wstring::npos) unmet += L" " + it.label.substr(0, it.label.find(L" Not met yet"));
                }
                if (rules) Say(unmet.empty() ? L"The name meets every rule." : L"Not met:" + unmet, false);
            }
        }
        typingIn = focus;
    } else if (focus) {
        std::wstring now = RawTextOf(focus);
        if (now != typed) {
            if (now.size() == typed.size() + 1 && now.compare(0, typed.size(), typed) == 0) Say(std::wstring(1, now.back()));
            else if (now.size() + 1 == typed.size() && typed.compare(0, now.size(), now) == 0) Say(L"deleted " + std::wstring(1, typed.back()));
            else Say(now.empty() ? L"empty" : now);
            typed = now;
        }
        if (confirming) {  // the confirm button comes on once the name is right
            static int lastOn = -1;
            uint32_t dialog = s.Find(popup, cls::confirmDialog);
            for (uint32_t c : s.Kids(dialog)) {
                if (FrameProc(c) != cls::button || CleanText(InstanceText(c)).empty()) continue;
                std::vector<std::wstring> t;
                s.Texts(c, t);
                if (t.empty() || t[0] == L"Cancel") continue;
                int on = (FrameState(c) & 0x10) ? 0 : 1;
                if (lastOn >= 0 && on != lastOn) Say(t[0] + (on ? L" is now available" : L" is unavailable"), false);
                lastOn = on;
                break;
            }
        }
        return;
    }
    g_navActive = (!scene.empty() || popup || g_hud) && !typing;
    g_frontEnd = !scene.empty();
    g_inWindow = popup != 0;

    if (scene != g_scene) {
        g_scene = scene;
        g_popup = 0;
        g_list = 0;
        Log("screen: %s", scene.empty() ? "(the world)" : Narrow(scene).c_str());
        OnSceneChange();
    }

    static uint32_t returnTo;  // the item to come back to when a window or list closes
    if (popup != g_popup) {
        bool opened = popup != 0;
        if (opened && !g_popup && !g_items.empty()) returnTo = g_items[g_index].id;
        std::wstring oldTitle = g_title;
        g_popup = popup;
        g_list = 0;
        g_clickTick = 0;
        g_scrollItem = 0;
        g_scope = 0;  // a window opens on its tabs
        g_scopeAnnounce = 0;
        g_title = !popup ? L"" : popup == g_talkRoot ? L"Conversation" : WindowTitle(s, popup);
        Refresh();
        if (opened && popup == g_talkRoot) {
            g_index = 0;
            for (size_t i = 0; i < g_items.size(); ++i)
                if (g_items[i].kind == K_OPTION) { g_index = i; break; }
            Log("conversation opened: frame %u", popup);
            for (size_t i = 0; i < g_items.size(); ++i) Log("  conversation item %zu: %s", i + 1, Narrow(g_items[i].label).c_str());
            std::wstring s2 = TalkSummary();
            if (g_index > 0) s2 += L". " + Describe(g_items[g_index], g_index, g_items.size());
            Say(s2);
            HoverCurrent();
            return;
        }
        if (opened) {
            g_index = 0;
            for (size_t i = 0; i < g_items.size(); ++i)
                if (g_items[i].clickable) { g_index = i; break; }
            for (size_t i = 0; i < g_items.size(); ++i)
                if (g_items[i].kind == K_TAB && TabSelected(g_items[i].id)) { g_index = i; break; }
            Log("window opened: frame %u '%s'", popup, Narrow(g_title).c_str());
            for (size_t i = 0; i < g_allItems.size() && i < 150; ++i) Log("  window item %zu: %s", i + 1, Narrow(g_allItems[i].label).c_str());
            std::wstring head = (g_title.empty() ? std::wstring(L"Menu") : g_title) + L".";
            if (g_windowSubtitle == L"Story Journal") head = g_windowName + L". " + JournalSummary(g_allItems);
            if (EffectiveScope(g_allItems) == 0) head += L" Tabs; Enter opens one, Backspace goes back.";
            Say(head + L" " + (g_items.empty() ? L"" : Describe(g_items[g_index], g_index, g_items.size())));
            HoverCurrent();
        } else {
            Log("window closed");
            SetIndexToId(returnTo);
            Say((oldTitle.empty() ? std::wstring(L"Menu") : oldTitle) + L" closed", true);
            if (!g_scene.empty()) SpeakCurrent(false);
        }
        return;
    }
    if (!g_popup && g_scene.empty()) {
        WatchWorldButton(s);   // a reward's Accept in the world
        WatchInteractPrompt();  // "Farmer Diah: Talk, F"
    } else {
        g_worldButton = 0;
    }
    if (!g_popup && g_scene.empty() && !g_hud) return;  // in the world with nothing open

    // character creation: a new step is said with where you land on it
    static std::wstring lastStep;
    if (g_scene == L"Character creation" && !g_popup) {
        std::wstring step = CreationStep(s);
        if (!step.empty() && step != lastStep) {
            bool first = lastStep.empty();
            lastStep = step;
            if (!first) {
                Refresh();
                g_index = StartIndex();
                Say(step + L". " + (g_items.empty() ? L"" : Describe(g_items[g_index], g_index, g_items.size())));
                HoverCurrent();
                return;
            }
        }
    } else {
        lastStep.clear();
    }

    uint32_t list = s.OpenList(g_popup);
    if (list != g_list) {
        bool opened = list != 0;
        if (opened && !g_list && !g_items.empty()) returnTo = g_items[g_index].id;
        g_list = list;
        g_scrollItem = 0;
        Refresh();
        if (opened) {
            g_index = 0;
            Say(L"List. " + (g_items.empty() ? L"" : Describe(g_items[0], 0, g_items.size())));
            HoverCurrent();
        } else {
            SetIndexToId(returnTo);
            SpeakCurrent();
        }
        return;
    }

    if (g_popup && g_popup == g_talkRoot) {
        // the conversation goes on: something new said (after an answer), read out
        static std::wstring lastSaid;
        static uint32_t lastRoot;
        auto items = TalkItems(s);
        std::wstring now;
        for (auto& it : items) now += it.label + L"|";
        if (g_popup != lastRoot) { lastRoot = g_popup; lastSaid = now; }
        if (now != lastSaid) {
            lastSaid = now;
            Refresh();
            g_index = 0;
            for (size_t i = 0; i < g_items.size(); ++i)
                if (g_items[i].kind == K_OPTION) { g_index = i; break; }
            Log("conversation goes on:");
            for (size_t i = 0; i < g_items.size(); ++i) Log("  conversation item %zu: %s", i + 1, Narrow(g_items[i].label).c_str());
            std::wstring s2 = TalkSummary();
            if (g_index > 0) s2 += L". " + Describe(g_items[g_index], g_index, g_items.size());
            Say(s2);
            return;
        }
    } else if (g_popup) {
        std::wstring title = WindowTitle(s, g_popup);
        if (title != g_title) {  // another page of the same window (a tab was chosen)
            g_title = title;
            if (g_scopeAnnounce) {  // Enter on the tab: its page is said by AnnounceScope
                if (g_windowSubtitle == L"Story Journal") { Refresh(); g_scopeName = JournalSummary(g_allItems); }
                return;
            }
            bool onTab = !g_items.empty() && g_items[g_index].kind == K_TAB;
            Refresh();
            if (onTab)  // stay on the tab strip, on the tab now selected
                for (size_t i = 0; i < g_items.size(); ++i)
                    if (g_items[i].kind == K_TAB && TabSelected(g_items[i].id)) g_index = i;
            std::wstring page = (g_windowSubtitle.empty() ? title : g_windowSubtitle) + L".";
            if (g_windowSubtitle == L"Story Journal") page = JournalSummary(g_allItems);
            Say(page + L" " + (g_items.empty() ? L"" : Describe(g_items[g_index], g_index, g_items.size())));
            return;
        }
    }

    AnnounceScope();

    if (g_scrollItem) {
        int dir;
        uint32_t view = ScrollViewOf(g_scrollItem, dir);
        if (!dir) {
            uint32_t id = g_scrollItem;
            g_scrollItem = 0;
            DoAction(id, g_scrollAction);
        } else if (++g_scrollTries > 60) {
            g_scrollItem = 0;
            Say(L"Can't scroll to it");
        } else {
            Wheel(view, dir);
        }
    }

    // The tooltip of the item the mouse was just put on: read once, and kept as its name. An item
    // with no name of its own waits for it (g_pendingSpeak) and is then read with it as its name.
    std::wstring tip = s.Tooltip();
    {  // every tooltip the game shows
        static std::wstring loggedTip;
        if (tip != loggedTip) {
            loggedTip = tip;
            if (!tip.empty()) Log("TOOLTIP: %s", Narrow(tip).c_str());
        }
    }
    if (g_swatchTipTick && !tip.empty() && (tip != g_tooltip || GetTickCount() - g_swatchTipTick > 400)) {
        g_swatchTipTick = 0;
        Say(tip, false);
        g_tooltip = tip;
        return;
    }
    if (g_swatchTipTick && GetTickCount() - g_swatchTipTick > 1500) g_swatchTipTick = 0;
    if (!tip.empty() && tip != g_tooltip && g_hoverFor && GetTickCount() - g_hoverTick > 150 && !g_items.empty() &&
        g_items[g_index].id == g_hoverFor) {
        bool known = CachedTip(g_hoverFor) == tip;
        CacheTip(g_hoverFor, tip);
        if (g_pendingSpeak == g_hoverFor) {
            g_pendingSpeak = 0;
            Refresh();
            Say(Describe(g_items[g_index], g_index, g_items.size()));
        } else if (g_items[g_index].kind != K_EQUIP && g_items[g_index].kind != K_ITEM && (!known || g_items[g_index].label.find(tip) == std::wstring::npos)) {
            Say(tip, false);
        }
        g_hoverFor = 0;
    }
    g_tooltip = tip;
    if (g_pendingSpeak && GetTickCount() - g_pendingTick > 600) {  // no tooltip came
        g_pendingSpeak = 0;
        if (!g_items.empty()) Say(Describe(g_items[g_index], g_index, g_items.size()));
    }

    if (g_bindTick && GetTickCount() - g_bindTick > 500) {  // a key was just bound
        g_bindTick = 0;
        Refresh();
        SetIndexToId(g_bindRow);
        if (!g_items.empty()) Say(g_items[g_index].label);
    }
    ReadWatched();
    ReadChangesAfterClick();
}

// ---------------------------------------------------------------- keyboard
// A low-level hook takes the navigator's keys while the game is in front and a menu screen or a
// window is up, and nothing is being typed; every other key, and every key elsewhere, goes to the
// game untouched.

static const UINT WM_GW2A_KEY = WM_APP + 0x4742;
static const UINT WM_GW2A_START = WM_APP + 0x4743;
static HHOOK g_kbHook;

// ---- the session log of what the player does (see LogState in world.inc for the game's side)

static std::string KeyName(DWORD vk, DWORD scan, bool extended) {
    wchar_t name[64] = {};
    LONG lp = (LONG)(scan << 16) | (extended ? (1 << 24) : 0);
    if (!GetKeyNameTextW(lp, name, 64) || !name[0]) swprintf(name, 64, L"vk %02lx", vk);
    return Narrow(name);
}

static std::atomic<int> g_markRequests{0};

// Every key you press, while the game is in front: its name, modifiers, and whether the mod or
// the game takes it ("sent by the mod" for keys the mod presses itself, like W while walking).
static void LogKey(WPARAM w, const KBDLLHOOKSTRUCT* k) {
    bool down = w == WM_KEYDOWN || w == WM_SYSKEYDOWN;
    static DWORD lastVk;
    static bool lastDown;
    bool repeat = down && lastDown && lastVk == k->vkCode;
    lastVk = k->vkCode;
    lastDown = down;
    // only keys meant for the game: what you type in other programs (passwords) is never logged
    if (GetForegroundWindow() != g_hwnd) return;
    std::string mods;
    if (GetAsyncKeyState(VK_CONTROL) < 0 && k->vkCode != VK_LCONTROL && k->vkCode != VK_RCONTROL) mods += "Ctrl+";
    if (GetAsyncKeyState(VK_MENU) < 0 && k->vkCode != VK_LMENU && k->vkCode != VK_RMENU) mods += "Alt+";
    if (GetAsyncKeyState(VK_SHIFT) < 0 && k->vkCode != VK_LSHIFT && k->vkCode != VK_RSHIFT) mods += "Shift+";
    Log("%s %s%s%s", down ? (repeat ? "KEY (held)" : "KEY") : "key up", mods.c_str(),
        KeyName(k->vkCode, k->scanCode, (k->flags & LLKHF_EXTENDED) != 0).c_str(), (k->flags & LLKHF_INJECTED) ? " (sent by the mod)" : "");
}

static HHOOK g_mouseHook;
static LRESULT CALLBACK MouseProc(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION && GetForegroundWindow() == g_hwnd) {
        auto* m = (MSLLHOOKSTRUCT*)l;
        const char* what = w == WM_LBUTTONDOWN ? "left button down" : w == WM_LBUTTONUP ? "left button up" :
                           w == WM_RBUTTONDOWN ? "right button down" : w == WM_RBUTTONUP ? "right button up" :
                           w == WM_MBUTTONDOWN ? "middle click" :
                           w == WM_MOUSEWHEEL ? ((short)HIWORD(m->mouseData) > 0 ? "wheel up" : "wheel down") : nullptr;
        if (w == WM_MOUSEMOVE) {  // movement, at most every 200 ms
            static DWORD lastMove;
            if (GetTickCount() - lastMove >= 200) {
                lastMove = GetTickCount();
                POINT p = m->pt;
                ScreenToClient(g_hwnd, &p);
                Log("MOUSE moved to %ld,%ld%s", p.x, p.y, (m->flags & LLMHF_INJECTED) ? " (sent by the mod)" : "");
            }
        }
        if (what) {
            POINT p = m->pt;
            ScreenToClient(g_hwnd, &p);
            Log("MOUSE %s at %ld,%ld%s", what, p.x, p.y, (m->flags & LLMHF_INJECTED) ? " (sent by the mod)" : "");
        }
    }
    return CallNextHookEx(g_mouseHook, code, w, l);
}

static LRESULT CALLBACK KeyboardProc(int code, WPARAM w, LPARAM l) {
    if (code == HC_ACTION) {
        auto* k = (KBDLLHOOKSTRUCT*)l;
        LogKey(w, k);
        // Ctrl+Shift+F12: mark this moment in the log (something went wrong here)
        if ((w == WM_KEYDOWN || w == WM_SYSKEYDOWN) && k->vkCode == VK_F12 && GetAsyncKeyState(VK_CONTROL) < 0 &&
            GetAsyncKeyState(VK_SHIFT) < 0 && GetForegroundWindow() == g_hwnd) {
            ++g_markRequests;
            PostMessageW(g_hwnd, WM_GW2A_KEY, KEY_MARK, 0);
            return 1;
        }
    }
    if (code == HC_ACTION && g_capture && GetForegroundWindow() == g_hwnd) {
        // binding a key: the next key goes to the game whatever it is
        auto* k = (KBDLLHOOKSTRUCT*)l;
        bool isModifier = k->vkCode == VK_SHIFT || k->vkCode == VK_LSHIFT || k->vkCode == VK_RSHIFT ||
                          k->vkCode == VK_CONTROL || k->vkCode == VK_LCONTROL || k->vkCode == VK_RCONTROL ||
                          k->vkCode == VK_MENU || k->vkCode == VK_LMENU || k->vkCode == VK_RMENU;
        if ((w == WM_KEYDOWN || w == WM_SYSKEYDOWN) && !isModifier) {
            g_capture = false;
            Log("key: %lu (bound by the game)", k->vkCode);
            PostMessageW(g_hwnd, WM_GW2A_KEY, KEY_CAPTURED, 0);
        }
        return CallNextHookEx(g_kbHook, code, w, l);
    }
    if (code == HC_ACTION && g_moving && !(((KBDLLHOOKSTRUCT*)l)->flags & LLKHF_INJECTED) &&
        (w == WM_KEYDOWN || w == WM_SYSKEYDOWN)) {
        // The player moving or pressing Escape stops turning or walking (the key still goes to the
        // game); other keys (the scanner's, the screen reader's) do not. Ctrl+Home stops it itself.
        DWORD vk = ((KBDLLHOOKSTRUCT*)l)->vkCode;
        bool stops = vk == 'W' || vk == 'A' || vk == 'S' || vk == 'D' || vk == 'Q' || vk == 'E' || vk == VK_SPACE ||
                     vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_ESCAPE;
        if (stops) PostMessageW(g_hwnd, WM_GW2A_KEY, KEY_WALK_STOP, 0);
    }
    if (code == HC_ACTION && GetForegroundWindow() == g_hwnd && FocusId() == 0 && !g_frontEnd && !g_inWindow) {
        // the scanner, in the world with no window open: Ctrl+Page Up/Down categories, Page Up/Down
        // results, Home turn toward it, Ctrl+Home walk to it, End say it again
        auto* k = (KBDLLHOOKSTRUCT*)l;
        bool c = GetAsyncKeyState(VK_CONTROL) < 0, a = GetAsyncKeyState(VK_MENU) < 0, sh = GetAsyncKeyState(VK_SHIFT) < 0;
        // F (interact): a conversation may open; its panel is looked for in what appears next
        if (w == WM_KEYDOWN && k->vkCode == 'F' && !(k->flags & LLKHF_INJECTED)) g_interactTick = GetTickCount();
        int scan = -1;
        if (a && !c && !sh && !g_hud && k->vkCode == VK_HOME) scan = KEY_WALK_STATUS;  // Alt+Home: distance left
        if (sh && !a && !c && !g_hud && k->vkCode == VK_HOME) scan = KEY_TURN_OBJECTIVE;  // Shift+Home: the nearest objective
        if (!a && !c && !sh && !g_hud && k->vkCode == VK_RETURN && g_worldButton) scan = KEY_WORLD_ACCEPT;  // Enter: the panel's button
        if (!a && !sh && !g_hud) {
            switch (k->vkCode) {
            case VK_PRIOR: scan = c ? KEY_SCAN_CAT_PREV : KEY_SCAN_PREV; break;
            case VK_NEXT: scan = c ? KEY_SCAN_CAT_NEXT : KEY_SCAN_NEXT; break;
            case VK_HOME: scan = c ? KEY_SCAN_WALK : KEY_SCAN_TURN; break;
            case VK_END: scan = c ? KEY_TO_LAND : KEY_SCAN_REPEAT; break;  // Ctrl+End: out of the water
            case VK_F9: if (!c) scan = KEY_TRACKER; break;
            }
        }
        if (scan >= 0) {
            if (w == WM_KEYDOWN || w == WM_SYSKEYDOWN) {
                Log("key: %lu%s (scanner)", k->vkCode, c ? " ctrl" : "");
                PostMessageW(g_hwnd, WM_GW2A_KEY, scan, 0);
            }
            return 1;
        }
        bool mods = c || a || sh;
        bool hudKey = !mods && (k->vkCode == VK_F10 || (k->vkCode == VK_ESCAPE && g_hud));
        if (hudKey) {
            if (w == WM_KEYDOWN || w == WM_SYSKEYDOWN)
                PostMessageW(g_hwnd, WM_GW2A_KEY, k->vkCode == VK_F10 ? KEY_HUD : KEY_HUD_CLOSE, 0);
            return 1;
        }
    }
    if (code == HC_ACTION && g_nameTyping && GetForegroundWindow() == g_hwnd) {
        // the name box has the cursor: the navigator keeps its moving keys and Enter
        auto* k = (KBDLLHOOKSTRUCT*)l;
        bool down = (w == WM_KEYDOWN || w == WM_SYSKEYDOWN);
        bool ctrl = GetAsyncKeyState(VK_CONTROL) < 0, alt = GetAsyncKeyState(VK_MENU) < 0;
        bool shift = GetAsyncKeyState(VK_SHIFT) < 0;
        int nav = -1;
        if (!ctrl && !alt) {
            switch (k->vkCode) {
            case VK_DOWN: nav = KEY_NEXT; break;
            case VK_UP: nav = KEY_PREV; break;
            case VK_TAB: nav = shift ? KEY_PREV : KEY_NEXT; break;
            case VK_RETURN: nav = KEY_ACTIVATE; break;
            case VK_F2: nav = KEY_READ_ALL; break;
            case VK_F3: nav = KEY_REPEAT; break;
            }
        }
        if (nav >= 0) {
            if (down) PostMessageW(g_hwnd, WM_GW2A_KEY, nav, 0);
            return 1;
        }
    }
    if (code == HC_ACTION && g_navActive && GetForegroundWindow() == g_hwnd && FocusId() == 0) {
        auto* k = (KBDLLHOOKSTRUCT*)l;
        bool down = (w == WM_KEYDOWN || w == WM_SYSKEYDOWN);
        bool ctrl = GetAsyncKeyState(VK_CONTROL) < 0, alt = GetAsyncKeyState(VK_MENU) < 0;
        bool shift = GetAsyncKeyState(VK_SHIFT) < 0;
        int nav = -1;
        if (!alt) {
            switch (k->vkCode) {
            case VK_DOWN: if (!ctrl) nav = KEY_NEXT; break;
            case VK_UP: if (!ctrl) nav = KEY_PREV; break;
            case VK_TAB:
                if (ctrl) nav = g_inWindow ? (shift ? KEY_PREV_TAB : KEY_NEXT_TAB) : -1;
                else nav = shift ? KEY_PREV : KEY_NEXT;
                break;
            case VK_HOME: if (!ctrl) nav = KEY_FIRST; break;
            case VK_END: if (!ctrl) nav = KEY_LAST; break;
            case VK_RETURN: if (!ctrl) nav = shift ? KEY_ACTIVATE_ALT : KEY_ACTIVATE; break;
            case VK_SPACE: if (!ctrl && g_inWindow) nav = KEY_ACTIVATE; break;
            case VK_F2: if (!ctrl) nav = KEY_READ_ALL; break;
            case VK_F3: if (!ctrl) nav = KEY_REPEAT; break;
            case VK_F9: if (!ctrl) nav = KEY_TRACKER; break;
            case VK_BACK: if (!ctrl && g_inWindow) nav = KEY_BACK; break;
            case VK_PRIOR: if (!ctrl && g_inWindow) nav = KEY_PREV_TAB; break;
            case VK_NEXT: if (!ctrl && g_inWindow) nav = KEY_NEXT_TAB; break;
            case VK_LEFT: if (!ctrl && g_onSlider) nav = shift ? KEY_LEFT_FINE : KEY_LEFT; break;
            case VK_RIGHT: if (!ctrl && g_onSlider) nav = shift ? KEY_RIGHT_FINE : KEY_RIGHT; break;
            }
        }
        if (nav >= 0) {
            if (down) {
                Log("key: %lu%s%s (mod)", k->vkCode, ctrl ? " ctrl" : "", shift ? " shift" : "");
                PostMessageW(g_hwnd, WM_GW2A_KEY, nav, 0);
            }
            return 1;
        }
    }
    return CallNextHookEx(g_kbHook, code, w, l);
}

static DWORD WINAPI KeyboardThread(void*) {
    g_kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, g_self, 0);
    Log("keyboard hook %s", g_kbHook ? "installed" : "FAILED");
    g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, MouseProc, g_self, 0);
    Log("mouse log %s", g_mouseHook ? "on" : "FAILED");
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {}
    return 0;
}
