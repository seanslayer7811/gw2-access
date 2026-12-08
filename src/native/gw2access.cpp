// GW2 Access: loaded by Guild Wars 2 as version.dll from the game folder (the game imports
// version.dll); every export is passed on to the system version.dll.
//
// Reads the game's own interface (the "Frame" system in Gw2\Engine\Frame) and speaks it through
// NVDA, or the Windows voice when NVDA is not running.
//
// Development: a named pipe \\.\pipe\gw2access takes one command per line (tools\dev.ps1).
// Commands run on the game window's thread.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <sapi.h>
#include <shlobj.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <string>
#include <vector>
#include <mutex>
#include <deque>
#include <condition_variable>
#include <atomic>
#include <sstream>
#include <unordered_map>
#include <map>
#include <queue>
#include <functional>
#include <algorithm>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#include <intrin.h>
#include <cmath>
#include "..\..\tools\navbuild\navquery.h"

static HMODULE g_self;
static uintptr_t g_base;
static HWND g_hwnd;
static WNDPROC g_origProc;
static std::atomic<bool> g_ready{false};

// ---------------------------------------------------------------- log

static std::wstring DataDir() {
    wchar_t path[MAX_PATH];
    SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, path);
    std::wstring dir = std::wstring(path) + L"\\GW2 Access";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

static std::mutex g_logLock;
static FILE* g_log;         // game.log: this session (tools read it)
static FILE* g_sessionLog;  // logs\<date time>.log: this session, kept (all of them)

// Everything goes to the log, at any length; every session is kept. Lines are buffered and
// written out at least twice a second, and at once for the game closing and crashes.
static DWORD g_lastFlush;

static void FlushLogs() {
    for (FILE* f : {g_log, g_sessionLog})
        if (f) fflush(f);
    g_lastFlush = GetTickCount();
}

static void Log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int need = _vscprintf(fmt, ap);
    va_end(ap);
    if (need < 0) return;
    std::string buf((size_t)need + 1, '\0');
    va_start(ap, fmt);
    vsnprintf(&buf[0], buf.size(), fmt, ap);
    va_end(ap);
    buf.resize((size_t)need);
    std::lock_guard<std::mutex> lk(g_logLock);
    SYSTEMTIME t;
    GetLocalTime(&t);
    if (!g_log && !g_sessionLog) {
        std::wstring dir = DataDir();
        g_log = _wfsopen((dir + L"\\game.log").c_str(), L"w", _SH_DENYWR);
        std::wstring logs = dir + L"\\logs";
        CreateDirectoryW(logs.c_str(), nullptr);
        wchar_t name[64];
        swprintf(name, 64, L"\\%04d-%02d-%02d %02d-%02d-%02d.log", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        g_sessionLog = _wfsopen((logs + name).c_str(), L"w", _SH_DENYWR);
        for (FILE* f : {g_log, g_sessionLog})
            if (f) setvbuf(f, nullptr, _IOFBF, 1 << 20);
        if (!g_log && !g_sessionLog) return;
    }
    for (FILE* f : {g_log, g_sessionLog}) {
        if (!f) continue;
        fprintf(f, "%02d:%02d:%02d.%03d %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, buf.c_str());
    }
    bool urgent = buf.rfind("CRASH", 0) == 0 || buf.rfind("GAME", 0) == 0 || buf.rfind("===", 0) == 0;
    if (urgent || GetTickCount() - g_lastFlush > 500) FlushLogs();
}

static std::wstring Widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static std::string Narrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

// ---------------------------------------------------------------- speech

typedef unsigned long(__stdcall* NvdaSpeak_t)(const wchar_t*);
typedef unsigned long(__stdcall* NvdaVoid_t)();
static NvdaSpeak_t g_nvdaSpeak;
static NvdaVoid_t g_nvdaCancel, g_nvdaTest;

static std::mutex g_speechLock;
static std::condition_variable g_speechCv;
static std::deque<std::pair<std::wstring, bool>> g_speechQueue;

static void Say(const std::wstring& text, bool interrupt = true) {
    if (text.empty()) return;
    Log("SAY: %s", Narrow(text).c_str());
    {
        std::lock_guard<std::mutex> lk(g_speechLock);
        if (interrupt) g_speechQueue.clear();
        g_speechQueue.emplace_back(text, interrupt);
    }
    g_speechCv.notify_one();
}

static DWORD WINAPI SpeechThread(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ISpVoice* voice = nullptr;
    for (;;) {
        std::pair<std::wstring, bool> item;
        {
            std::unique_lock<std::mutex> lk(g_speechLock);
            g_speechCv.wait(lk, [] { return !g_speechQueue.empty(); });
            item = g_speechQueue.front();
            g_speechQueue.pop_front();
        }
        if (g_nvdaTest && g_nvdaTest() == 0) {
            if (item.second) g_nvdaCancel();
            g_nvdaSpeak(item.first.c_str());
            continue;
        }
        if (!voice && FAILED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&voice)))
            voice = nullptr;
        if (voice)
            voice->Speak(item.first.c_str(), SPF_ASYNC | SPF_IS_NOT_XML | (item.second ? SPF_PURGEBEFORESPEAK : 0), nullptr);
    }
}

static void StopSpeech() {
    {
        std::lock_guard<std::mutex> lk(g_speechLock);
        g_speechQueue.clear();
    }
    if (g_nvdaTest && g_nvdaTest() == 0) g_nvdaCancel();
}

static void InitSpeech() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_self, path, MAX_PATH);
    std::wstring dir(path);
    dir = dir.substr(0, dir.find_last_of(L'\\') + 1);
    HMODULE h = LoadLibraryW((dir + L"nvdaControllerClient.dll").c_str());
    if (h) {
        g_nvdaSpeak = (NvdaSpeak_t)GetProcAddress(h, "nvdaController_speakText");
        g_nvdaCancel = (NvdaVoid_t)GetProcAddress(h, "nvdaController_cancelSpeech");
        g_nvdaTest = (NvdaVoid_t)GetProcAddress(h, "nvdaController_testIfRunning");
    }
    Log("NVDA client %s", g_nvdaSpeak ? "loaded" : "not found, using SAPI");
    CloseHandle(CreateThread(nullptr, 0, SpeechThread, nullptr, 0, nullptr));
}

// ---------------------------------------------------------------- safe memory

static bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t a = (uintptr_t)p, end = a + n;
    while (a < end) {
        if (!VirtualQuery((void*)a, &mbi, sizeof mbi)) return false;
        if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
        a = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    }
    return true;
}

// Fast read guarded by SEH only (VirtualQuery on every read made a full tree walk slow).
template <class T> static bool Read(uintptr_t addr, T& out) {
    if (addr < 0x10000 || addr > 0x7FFFFFFFFFFF) return false;
    __try { out = *(const T*)addr; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static std::string ReadCStr(uintptr_t addr, size_t max = 256) {
    std::string s;
    char c;
    for (size_t i = 0; i < max && Read(addr + i, c) && c; ++i) s += c;
    return s;
}

// ---------------------------------------------------------------- game addresses
// RVAs in Gw2-64.exe. Each function is checked against its first bytes before use, so a game
// update that moves code turns the feature off instead of calling the wrong place.

namespace rva {
const uintptr_t focusFrame = 0x28a69c8;    // FrKey.cpp s_focus (Frame*)
const uintptr_t frameIds = 0x28a6dc0;      // IdMgr of frames: +8 Frame** table, +0x14 count
const uintptr_t FrameIsValid = 0x1088c50;  // bool(uint32 id), no assert
const uintptr_t FrameFromId = 0x1088400;   // Frame*(uint32 id), asserts on bad id
const uintptr_t FrameGetName = 0x1071ef0;  // const char*(uint32 id), message 0xC
const uintptr_t FrameText = 0x1071410;     // void(uint32 id, const wchar_t* text, uint32 len, ...)
const uintptr_t FrameTextParams = 0x1071570; // void(uint32 id, params*), params: +0 text, +8 len
const uintptr_t FrameSendMessage = 0x1073e90; // (uint32 id, uint32 msg >= 0x4c, void* w, void* l): a class's own messages
const uintptr_t TextDecode = 0x10ddcd0;       // (const wchar_t* coded, void(*result)(void* param, const wchar_t* text), void* param)
const uintptr_t AgentView = 0x1113110;        // AvBase*(agent): an agent's view; its vtable +0xa0 gives its encoded name (what nameplates show)
}  // namespace rva

namespace frame {
const uintptr_t rootSize = 0x28; // float w, h of the whole interface (1365 x 768 at 4K, interface size Normal)
const uintptr_t rect = 0x30;     // float left, bottom, right, top; interface units, origin bottom left
const uintptr_t key = 0x198;     // FrKey component (s_focus compare uses frame + 0x198)
const uintptr_t msg = 0x220;     // FrMsg component
const uintptr_t id = 0x270;      // uint32 frame id
const uintptr_t state = 0x29c;   // FRAME_STATE bits; 0x200 = hidden (rect is empty)
const uint32_t STATE_HIDDEN = 0x200;
// Set until the frame is drawn: pages a window keeps but does not show (the Hero panel's other
// sub-pages) never lose it. Only meaningful while the game is in front (it does not draw its
// interface in the background).
const uint32_t STATE_UNDRAWN = 0x40000;
const uintptr_t relation = 0x60; // FrRelation component
}  // namespace frame

struct Sig { uintptr_t rva; const char* bytes; };
// "??" = any byte (rip-relative displacements)
static const Sig kSigs[] = {
    {rva::FrameIsValid, "48 83 EC 28 3B 0D ?? ?? ?? ?? 73 2E 48 8B 05 ?? ?? ?? ?? 8B D1"},
    {rva::FrameFromId, "40 53 48 83 EC 20 3B 0D ?? ?? ?? ?? 8B D9 73 22 48 8B 05"},
    {rva::FrameGetName, "40 53 48 83 EC 20 8B D9 85 C9 75 19 41 B8 17 04 00 00"},
    {rva::FrameText, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 70 49 8B E9 45 8B F0"},
    {rva::FrameTextParams, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 54 41 55 41 56 41 57 48 83 EC 70 4C 8B 72 30"},
    {rva::FrameSendMessage, "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 49 8B F1 49 8B E8 8B DA 8B F9 85 C9"},
    {rva::TextDecode, "48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 49 8B E8 48 8B F2 48 8B F9 48 85 C9 75 19 41 B8 D7"},
    {rva::AgentView, "40 53 48 83 EC 20 48 8B D9 E8 ?? ?? ?? ?? 48 8B D3 48 8B C8 48 83 C4 20"},
};

static bool g_addrOk;

static bool CheckSig(const Sig& s) {
    const uint8_t* p = (const uint8_t*)(g_base + s.rva);
    std::istringstream in(s.bytes);
    std::string tok;
    for (int i = 0; in >> tok; ++i) {
        if (tok == "??") continue;
        uint8_t b;
        if (!Read((uintptr_t)(p + i), b) || b != (uint8_t)strtoul(tok.c_str(), nullptr, 16)) {
            Log("signature mismatch at rva %llx byte %d", (unsigned long long)s.rva, i);
            return false;
        }
    }
    return true;
}

typedef int(__fastcall* FrameIsValid_t)(uint32_t);
typedef uintptr_t(__fastcall* FrameFromId_t)(uint32_t);
typedef const char*(__fastcall* FrameGetName_t)(uint32_t);

static bool FrameValid(uint32_t id) {
    if (!g_addrOk || !id) return false;
    __try { return ((FrameIsValid_t)(g_base + rva::FrameIsValid))(id) != 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static uintptr_t FramePtr(uint32_t id) {
    if (!FrameValid(id)) return 0;
    __try { return ((FrameFromId_t)(g_base + rva::FrameFromId))(id); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static const char* FrameNameRaw(uint32_t id) {
    __try { return ((FrameGetName_t)(g_base + rva::FrameGetName))(id); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

static std::string FrameName(uint32_t id) {
    if (!FrameValid(id)) return "";
    const char* n = FrameNameRaw(id);
    return n ? ReadCStr((uintptr_t)n) : "";
}

// Sends one of a frame class's own messages (FRAME_MSG_EX and up) on the interface thread.
// Only send a message to a frame of the class it belongs to.
typedef uintptr_t(__fastcall* FrameSendMessage_t)(uint32_t, uint32_t, void*, void*);
static bool SendFrameMessage(uint32_t id, uint32_t msg, void* w, void* l) {
    if (!FrameValid(id) || msg < 0x4c) return false;
    __try { ((FrameSendMessage_t)(g_base + rva::FrameSendMessage))(id, msg, w, l); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ---- the game's text decoder (Gw2\Engine\Text\TextApi.cpp)
// Encoded strings ("\x8101\x413f") name things whose text the interface has not drawn (tab
// tooltips). Decoding is asynchronous: the first ask starts it, and the text is there on a later ask.
typedef void(__fastcall* TextResult_t)(void* param, const wchar_t* text);
typedef void(__fastcall* TextDecode_t)(const wchar_t* coded, TextResult_t result, void* param);
static std::mutex g_decodeLock;
static std::unordered_map<std::wstring, std::wstring> g_decoded;  // coded -> text ("" while pending)

struct DecodeRequest { std::wstring coded; };

static size_t CopyDecoded(wchar_t* out, size_t cap, const wchar_t* text) {
    __try {
        size_t n = 0;
        while (text && text[n] && n + 1 < cap) { out[n] = text[n]; ++n; }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static void __fastcall OnDecoded(void* param, const wchar_t* text) {
    auto* req = (DecodeRequest*)param;
    static thread_local wchar_t buf[2048];
    std::wstring t(buf, CopyDecoded(buf, 2048, text));
    {
        std::lock_guard<std::mutex> lk(g_decodeLock);
        g_decoded[req->coded] = t.empty() ? L"\x1" : t;  // \x1: decoded to nothing
    }
    delete req;
}

static void StartDecode(DecodeRequest* req) {
    __try { ((TextDecode_t)(g_base + rva::TextDecode))(req->coded.c_str(), OnDecoded, req); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("text decode failed"); }
}

static std::wstring DecodeCoded(const std::wstring& coded);

// Reads an encoded string at addr (codes >= 0x100 up to a 0) and returns its text once decoded.
static std::wstring DecodeAt(uintptr_t addr) {
    std::wstring coded;
    for (int i = 0; i < 16; ++i) {
        wchar_t c = 0;
        if (!Read(addr + i * 2, c)) return L"";
        if (!c) break;
        if (c < 0x100) return L"";
        coded += c;
    }
    if (coded.empty() || coded.size() >= 16) return L"";
    return DecodeCoded(coded);
}

// An encoded string the game itself keeps (a character's name: templates with arguments, which
// contain small separator codes, and literal letters for players' names). Only for such sources.
static std::wstring DecodeGameString(uintptr_t addr) {
    std::wstring coded;
    for (int i = 0; i < 128; ++i) {
        wchar_t c = 0;
        if (!Read(addr + i * 2, c)) return L"";
        if (!c) break;
        coded += c;
    }
    if (coded.empty() || coded.size() >= 128 || coded[0] < 0x100) return L"";
    return DecodeCoded(coded);
}

static std::wstring DecodeCoded(const std::wstring& coded) {
    {
        std::lock_guard<std::mutex> lk(g_decodeLock);
        auto it = g_decoded.find(coded);
        if (it != g_decoded.end()) return it->second == L"\x1" ? L"" : it->second;
        g_decoded[coded] = L"";
    }
    StartDecode(new DecodeRequest{coded});
    std::lock_guard<std::mutex> lk(g_decodeLock);  // a cached string answers at once
    auto it = g_decoded.find(coded);
    return (it == g_decoded.end() || it->second == L"\x1") ? L"" : it->second;
}

static uint32_t FrameCount() {
    uint32_t n = 0;
    Read(g_base + rva::frameIds + 0x14, n);
    return n;
}

static uint32_t FocusId() {
    uintptr_t f = 0;
    uint32_t id = 0;
    if (Read(g_base + rva::focusFrame, f) && f) Read(f + frame::id, id);
    return id;
}

struct FRect { float l, b, r, t; };

static bool FrameRect(uint32_t id, FRect& r) {
    uintptr_t f = FramePtr(id);
    return f && Read(f + frame::rect, r) && r.r > r.l && r.t > r.b;
}

static uint32_t FrameState(uint32_t id) {
    uint32_t s = 0;
    uintptr_t f = FramePtr(id);
    if (f) Read(f + frame::state, s);
    return s;
}

// The class handler of the frame's message component, as an offset in the game (0 if elsewhere).
static uintptr_t FrameProc(uint32_t id) {
    uintptr_t f = FramePtr(id), p = 0;
    if (!f || !Read(f + frame::msg, p)) return 0;
    return (p > g_base && p < g_base + 0x4000000) ? p - g_base : 0;
}

// Interface units (origin bottom left) to client pixels. The interface's size is the root frame's
// (frame 1) rectangle; it changes with the interface size option and the window size.
static bool ToClient(uint32_t, float x, float y, POINT& out) {
    FRect root;
    RECT c;
    if (!FrameRect(1, root) || !GetClientRect(g_hwnd, &c)) return false;
    float w = root.r - root.l, h = root.t - root.b;
    if (w <= 0 || h <= 0) return false;
    out.x = (LONG)((x - root.l) * c.right / w);
    out.y = (LONG)((root.t - y) * c.bottom / h);
    return true;
}

// Parent: frame + 0x60 points at the parent's relation component (also at + 0x60).
static uint32_t ParentId(uint32_t id) {
    uintptr_t f = FramePtr(id), rel = 0;
    uint32_t pid = 0;
    if (!f || !Read(f + frame::relation, rel) || !rel) return 0;
    if (!Read(rel - frame::relation + frame::id, pid) || pid == id || FramePtr(pid) != rel - frame::relation) return 0;
    return pid;
}

// ---------------------------------------------------------------- hooks
// A 14-byte absolute jump replaces the first instructions (exactly `stolen` bytes, checked by the
// signature to be position independent); the trampoline runs them and jumps back.

static void* InstallHook(uintptr_t target, void* detour, size_t stolen) {
    uint8_t* tramp = (uint8_t*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return nullptr;
    memcpy(tramp, (void*)target, stolen);
    uint8_t jmp[14] = {0xFF, 0x25, 0, 0, 0, 0};
    uintptr_t back = target + stolen;
    memcpy(jmp + 6, &back, 8);
    memcpy(tramp + stolen, jmp, 14);
    DWORD old;
    if (!VirtualProtect((void*)target, stolen, PAGE_EXECUTE_READWRITE, &old)) return nullptr;
    uintptr_t to = (uintptr_t)detour;
    memcpy(jmp + 6, &to, 8);
    memcpy((void*)target, jmp, 14);
    for (size_t i = 14; i < stolen; ++i) ((uint8_t*)target)[i] = 0x90;
    VirtualProtect((void*)target, stolen, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)target, stolen);
    return tramp;
}

// Text the game has laid out for each frame, as it set it. Frame ids are reused, so the entry
// keeps the class that drew it and is ignored once the id belongs to a frame of another class.
struct FrameTextEntry { std::wstring text; DWORD tick; uintptr_t proc; };
static std::mutex g_textLock;
static std::unordered_map<uint32_t, FrameTextEntry> g_texts;
static std::atomic<DWORD> g_uiThread{0};

static uint32_t CopyText(wchar_t* out, const wchar_t* text, uint32_t len) {
    __try {
        if (len == 0xFFFFFFFF || len > 4095) len = (uint32_t)wcsnlen(text, 4095);
        memcpy(out, text, len * sizeof(wchar_t));
        return len;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static void RecordText(uint32_t id, const wchar_t* text, uint32_t len) {
    g_uiThread = GetCurrentThreadId();
    if (!text) return;
    static thread_local wchar_t buf[4096];
    uint32_t n = CopyText(buf, text, len);
    std::wstring s(buf, n);
    uintptr_t proc = FrameProc(id);
    bool changed;
    {
        std::lock_guard<std::mutex> lk(g_textLock);
        auto& e = g_texts[id];
        changed = e.text != s;
        if (e.text != s || e.proc != proc || !e.tick) e = {s, GetTickCount(), proc};  // some texts are set again every frame
    }
    // everything the game writes on the screen, as it changes (chat, messages, dialogs, numbers)
    if (changed && !s.empty()) Log("SCREEN frame %u: %s", id, Narrow(s).c_str());
}

typedef void(__fastcall* FrameText_t)(uint32_t, const wchar_t*, uint32_t, void*, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);
typedef void(__fastcall* FrameTextParams_t)(uint32_t, void*);
static FrameText_t g_origFrameText;
static FrameTextParams_t g_origFrameTextParams;

static void __fastcall HookFrameText(uint32_t id, const wchar_t* text, uint32_t len, void* r9, uintptr_t a5, uintptr_t a6,
                                     uintptr_t a7, uintptr_t a8, uintptr_t a9, uintptr_t a10) {
    RecordText(id, text, len);
    g_origFrameText(id, text, len, r9, a5, a6, a7, a8, a9, a10);
}

static void __fastcall HookFrameTextParams(uint32_t id, void* params) {
    const wchar_t* text = nullptr;
    uint32_t len = 0;
    if (Read((uintptr_t)params, text)) Read((uintptr_t)params + 8, len);
    RecordText(id, text, len);
    g_origFrameTextParams(id, params);
}

static void InstallHooks() {
    g_origFrameText = (FrameText_t)InstallHook(g_base + rva::FrameText, (void*)HookFrameText, 15);
    g_origFrameTextParams = (FrameTextParams_t)InstallHook(g_base + rva::FrameTextParams, (void*)HookFrameTextParams, 15);
    Log("text hooks %s", g_origFrameText && g_origFrameTextParams ? "installed" : "FAILED");
}

// ---------------------------------------------------------------- mouse
// A click is real mouse input at a client point, done off the window thread so the game can
// process each step. The cursor goes back where it was afterwards.

static DWORD WINAPI ClickThread(void* arg) {
    POINT p = *(POINT*)arg;
    delete (POINT*)arg;
    POINT old;
    GetCursorPos(&old);
    ClientToScreen(g_hwnd, &p);
    SetCursorPos(p.x, p.y);
    Sleep(60);
    INPUT in[1] = {};
    in[0].type = INPUT_MOUSE;
    in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    SendInput(1, in, sizeof(INPUT));
    Sleep(50);
    in[0].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    SendInput(1, in, sizeof(INPUT));
    Sleep(60);
    SetCursorPos(old.x, old.y);
    return 0;
}

// Whether a client point of the game is covered by another window (the taskbar sits over the
// bottom of a borderless game, where Play and Create are).
static bool Covered(POINT client) {
    POINT s = client;
    ClientToScreen(g_hwnd, &s);
    HWND h = WindowFromPoint(s);
    return !h || GetAncestor(h, GA_ROOT) != g_hwnd;
}

static void ClickAt(POINT client) {
    if (Covered(client)) {
        // Real input would land on the covering window: hand the click to the game window itself.
        Log("click at %ld,%ld (covered, sent to the game window)", client.x, client.y);
        LPARAM lp = MAKELPARAM(client.x, client.y);
        PostMessageW(g_hwnd, WM_MOUSEMOVE, 0, lp);
        PostMessageW(g_hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp);
        PostMessageW(g_hwnd, WM_LBUTTONUP, 0, lp);
        return;
    }
    Log("click at %ld,%ld", client.x, client.y);
    CloseHandle(CreateThread(nullptr, 0, ClickThread, new POINT(client), 0, nullptr));
}

static bool FrameCenter(uint32_t id, POINT& p) {
    FRect r;
    return FrameRect(id, r) && ToClient(id, (r.l + r.r) / 2, (r.b + r.t) / 2, p);
}

#include "navigator.inc"

// ---------------------------------------------------------------- dev commands

static std::string Hex(uintptr_t v) {
    char b[32];
    snprintf(b, sizeof b, "%llx", (unsigned long long)v);
    return b;
}

static uintptr_t ParseAddr(const std::string& s) {
    if (!s.empty() && s[0] == '+') return g_base + strtoull(s.c_str() + 1, nullptr, 16);
    return strtoull(s.c_str(), nullptr, 16);
}

static std::string Peek(uintptr_t a, size_t n) {
    std::ostringstream o;
    for (size_t row = 0; row < n; row += 16) {
        o << Hex(a + row) << " +" << Hex(row) << ": ";
        std::string ascii;
        for (size_t i = 0; i < 16 && row + i < n; ++i) {
            uint8_t b;
            if (Read(a + row + i, b)) {
                char h[4];
                snprintf(h, sizeof h, "%02x ", b);
                o << h;
                ascii += (b >= 32 && b < 127) ? (char)b : '.';
            } else {
                o << "?? ";
                ascii += '?';
            }
        }
        o << " " << ascii << "\n";
    }
    return o.str();
}

static std::string DescribeFrame(uint32_t id) {
    uintptr_t f = FramePtr(id);
    uint32_t state = 0;
    Read(f + frame::state, state);
    std::ostringstream o;
    o << "frame " << id << " @" << Hex(f) << " proc +" << Hex(FrameProc(id)) << " state " << Hex(state);
    FRect r;
    if (FrameRect(id, r)) {
        char b[64];
        snprintf(b, sizeof b, " rect %.0f,%.0f-%.0f,%.0f", r.l, r.b, r.r, r.t);
        o << b;
    }
    std::string name = FrameName(id);
    if (!name.empty()) o << " name '" << name << "'";
    std::string text = Narrow(TextOf(id));
    for (char& ch : text) if (ch == '\n' || ch == '\r') ch = '/';
    if (!text.empty()) o << " text \"" << text << "\"";
    int check = FrameProc(id) == cls::button ? CheckState(id) : -1;
    if (check >= 0) o << (check ? " [checked]" : " [unchecked]");
    if (FrameProc(id) == cls::slider) o << " [" << Narrow(SliderText(id)) << "]";
    if (FrameProc(id) == cls::tab && TabSelected(id)) o << " [selected]";
    return o.str();
}

static std::string Tree() {
    uint32_t n = FrameCount();
    std::unordered_map<uint32_t, std::vector<uint32_t>> kids;
    std::vector<uint32_t> roots;
    for (uint32_t id = 1; id < n; ++id) {
        if (!FrameValid(id)) continue;
        uint32_t p = ParentId(id);
        if (p) kids[p].push_back(id); else roots.push_back(id);
    }
    std::ostringstream o;
    std::function<void(uint32_t, int)> walk = [&](uint32_t id, int depth) {
        o << std::string(depth * 2, ' ') << DescribeFrame(id) << "\n";
        for (uint32_t c : kids[id]) walk(c, depth + 1);
    };
    for (uint32_t r : roots) walk(r, 0);
    return o.str();
}

#include "world.inc"

static std::string RunCommand(const std::string& line) {
    std::istringstream in(line);
    std::string cmd;
    in >> cmd;
    std::ostringstream o;
    if (cmd == "base") {
        o << "base " << Hex(g_base) << " addresses " << (g_addrOk ? "ok" : "MISMATCH") << " frames " << FrameCount();
    } else if (cmd == "peek") {
        std::string a;
        size_t n = 64;
        in >> a >> std::hex >> n;
        o << Peek(ParseAddr(a), n);
    } else if (cmd == "frames") {
        uint32_t max = 100000;
        in >> max;
        uint32_t n = FrameCount(), shown = 0;
        o << n << " ids\n";
        for (uint32_t id = 1; id < n && shown < max; ++id)
            if (FrameValid(id)) { o << DescribeFrame(id) << "\n"; ++shown; }
    } else if (cmd == "frame") {
        uint32_t id = 0;
        in >> id;
        o << DescribeFrame(id);
    } else if (cmd == "click") {
        uint32_t id = 0;
        in >> id;
        FRect r;
        POINT p;
        if (!FrameRect(id, r) || !ToClient(id, (r.l + r.r) / 2, (r.b + r.t) / 2, p)) {
            o << "frame " << id << " has no place on screen";
        } else {
            ClickAt(p);
            o << "clicking frame " << id << " at " << p.x << "," << p.y;
        }
    } else if (cmd == "press") {
        uint32_t id = 0;
        in >> id;
        if (FrameProc(id) != cls::button) o << "frame " << id << " is not a button";
        else o << (SendFrameMessage(id, 0x4c, nullptr, nullptr) ? "pressed " : "could not press ") << id;
    } else if (cmd == "hover") {
        uint32_t id = 0;
        in >> id;
        POINT p;
        if (FrameCenter(id, p)) { ClientToScreen(g_hwnd, &p); SetCursorPos(p.x, p.y); o << "mouse on frame " << id; }
        else o << "frame " << id << " has no place on screen";
    } else if (cmd == "recent") {
        DWORD ms = 2000;
        in >> ms;
        DWORD now = GetTickCount();
        std::lock_guard<std::mutex> lk(g_textLock);
        for (auto& kv : g_texts)
            if (now - kv.second.tick <= ms) o << kv.first << ": \"" << Narrow(kv.second.text) << "\"\n";
    } else if (cmd == "items") {
        Refresh();
        o << "screen '" << Narrow(g_scene) << "', " << g_items.size() << " items, on " << g_index + 1 << "\n";
        for (size_t i = 0; i < g_items.size(); ++i)
            o << g_items[i].id << ": " << Narrow(Describe(g_items[i], i, g_items.size())) << "\n";
    } else if (cmd == "key") {
        int k = 0;
        in >> k;
        OnNavKey((NavKey)k);
        o << "ok";
    } else if (cmd == "tree") {
        o << Tree();
    } else if (cmd == "texts") {
        std::lock_guard<std::mutex> lk(g_textLock);
        o << g_texts.size() << " frames with text, ui thread " << g_uiThread << ", window thread " << GetCurrentThreadId() << "\n";
        for (auto& kv : g_texts) o << kv.first << ": \"" << Narrow(kv.second.text) << "\"\n";
    } else if (cmd == "focus") {
        uint32_t id = FocusId();
        o << "focus " << (id ? DescribeFrame(id) : "none");
    } else if (cmd == "say") {
        std::string rest;
        std::getline(in, rest);
        Say(Widen(rest));
        o << "ok";
    } else {
        std::string w = WorldCommand(cmd, in);
        if (!w.empty()) return w;
        o << "commands: base, peek <addr|+rva> [hexlen], frames [max], frame <id>, focus, say <text>";
    }
    return o.str();
}

// Commands from the pipe are run on the window thread through this message.
static const UINT WM_GW2A_COMMAND = WM_APP + 0x4741;
struct PendingCommand { std::string in, out; };

static LRESULT CALLBACK HookedProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_GW2A_COMMAND) {
        auto* pc = (PendingCommand*)l;
        pc->out = RunCommand(pc->in);
        return 1;
    }
    if (m == WM_GW2A_KEY) {
        OnNavKey((NavKey)w);
        return 0;
    }
    if (m == WM_TIMER && w == 0x4741) {
        Tick();
        return 0;
    }
    if (m == WM_TIMER && w == 0x4744) {  // turning or walking (world.inc)
        WorldTick();
        return 0;
    }
    if (m == WM_GW2A_START) {
        SetTimer(h, 0x4741, 150, nullptr);
        return 0;
    }
    // the game closing, minimized or switched away from, in the log
    if (m == WM_CLOSE) Log("GAME: the window was asked to close (WM_CLOSE)");
    else if (m == WM_DESTROY) Log("GAME: the window is being destroyed");
    else if (m == WM_QUERYENDSESSION || m == WM_ENDSESSION) Log("GAME: Windows is shutting down or signing out");
    else if (m == WM_SYSCOMMAND && (w & 0xfff0) == SC_CLOSE) Log("GAME: close chosen (Alt+F4 or the close button)");
    else if (m == WM_SYSCOMMAND && (w & 0xfff0) == SC_MINIMIZE) Log("GAME: minimized");
    else if (m == WM_ACTIVATEAPP) Log("GAME: %s", w ? "switched to the game" : "switched away from the game");
    return CallWindowProcW(g_origProc, h, m, w, l);
}

static DWORD WINAPI PipeThread(void*) {
    for (;;) {
        HANDLE pipe = CreateNamedPipeW(L"\\\\.\\pipe\\gw2access", PIPE_ACCESS_DUPLEX,
                                       PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 1 << 20, 1 << 16, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) { Sleep(1000); continue; }
        if (ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) {
            std::string buf;
            char chunk[4096];
            DWORD got;
            while (ReadFile(pipe, chunk, sizeof chunk, &got, nullptr) && got) {
                buf.append(chunk, got);
                if (buf.find('\n') != std::string::npos) break;
            }
            while (!buf.empty() && (buf.back() == '\n' || buf.back() == '\r')) buf.pop_back();
            PendingCommand pc{buf, ""};
            DWORD_PTR res = 0;
            if (buf.rfind("memfloat2", 0) == 0) pc.out = MemFloat2(buf);  // long scan: not on the game's thread
            else if (!g_hwnd || !SendMessageTimeoutW(g_hwnd, WM_GW2A_COMMAND, 0, (LPARAM)&pc, SMTO_NORMAL, 15000, &res))
                pc.out = "error: game window did not run the command";
            pc.out += "\n";
            DWORD wrote;
            WriteFile(pipe, pc.out.data(), (DWORD)pc.out.size(), &wrote, nullptr);
            FlushFileBuffers(pipe);
        }
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }
}

// ---------------------------------------------------------------- start

static BOOL CALLBACK FindGameWindow(HWND h, LPARAM) {
    DWORD pid;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    wchar_t cls[128];
    GetClassNameW(h, cls, 128);
    // The launcher's window is class "ArenaNet"; the game's is "ArenaNet_Gr_Window_Class".
    if (wcscmp(cls, L"ArenaNet_Gr_Window_Class") != 0) return TRUE;
    Log("game window found");
    g_hwnd = h;
    return FALSE;
}

// ---- crashes: the game going down is written to the log with where it happened
static LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter;

static void LogCrash(EXCEPTION_POINTERS* e, const char* how) {
    uintptr_t at = (uintptr_t)e->ExceptionRecord->ExceptionAddress;
    HMODULE mod = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)at, &mod) && mod)
        GetModuleFileNameA(mod, name, MAX_PATH);
    const char* shortName = strrchr(name, '\\') ? strrchr(name, '\\') + 1 : name;
    Log("CRASH (%s): exception %08lx at %s+%llx", how, e->ExceptionRecord->ExceptionCode, shortName,
        (unsigned long long)(at - (uintptr_t)mod));
}

static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* e) {
    LogCrash(e, "unhandled");
    FlushLogs();
    return g_prevFilter ? g_prevFilter(e) : EXCEPTION_CONTINUE_SEARCH;
}

// Serious faults anywhere outside the mod's own guarded reads, the first few: the game's own crash
// reporter may take over before the unhandled filter runs.
static LONG CALLBACK FaultWatch(EXCEPTION_POINTERS* e) {
    static std::atomic<int> logged{0};
    DWORD code = e->ExceptionRecord->ExceptionCode;
    bool serious = code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_STACK_OVERFLOW || code == EXCEPTION_ILLEGAL_INSTRUCTION ||
                   code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == 0xC0000409 /* stack buffer overrun */;
    uintptr_t at = (uintptr_t)e->ExceptionRecord->ExceptionAddress;
    MODULEINFO mi{};
    bool ours = GetModuleInformation(GetCurrentProcess(), g_self, &mi, sizeof mi) &&
                at >= (uintptr_t)mi.lpBaseOfDll && at < (uintptr_t)mi.lpBaseOfDll + mi.SizeOfImage;
    if (serious && !ours && logged < 15) {
        ++logged;
        LogCrash(e, "fault, may be handled");
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD WINAPI MainThread(void*) {
    g_base = (uintptr_t)GetModuleHandleW(nullptr);
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    auto* dos = (IMAGE_DOS_HEADER*)g_base;
    auto* nt = (IMAGE_NT_HEADERS*)(g_base + dos->e_lfanew);
    Log("GW2 Access, built %s %s. Game %s, timestamp %08x, base %llx", __DATE__, __TIME__, exe,
        nt->FileHeader.TimeDateStamp, (unsigned long long)g_base);
    InitSpeech();
    InitMumble();

    g_addrOk = true;
    for (const Sig& s : kSigs) g_addrOk = CheckSig(s) && g_addrOk;
    Log("game addresses %s", g_addrOk ? "match" : "do not match this game version; interface reading is off");
    if (g_addrOk) InstallHooks();

    CloseHandle(CreateThread(nullptr, 0, PipeThread, nullptr, 0, nullptr));

    while (!g_hwnd) {
        EnumWindows(FindGameWindow, 0);
        if (!g_hwnd) Sleep(250);
    }
    g_origProc = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)HookedProc);
    g_ready = true;
    g_prevFilter = SetUnhandledExceptionFilter(CrashFilter);
    AddVectoredExceptionHandler(0, FaultWatch);
    Log("crash log on");
    if (g_addrOk) {
        PostMessageW(g_hwnd, WM_GW2A_START, 0, 0);  // the timer must be set from the window's own thread
        CloseHandle(CreateThread(nullptr, 0, KeyboardThread, nullptr, 0, nullptr));
    }
    Say(g_addrOk ? L"GW2 Access loaded" : L"GW2 Access loaded, but this game version is not supported yet");
    return 0;
}

// ---------------------------------------------------------------- version.dll proxy

static HMODULE g_real;
static FARPROC Real(const char* name) {
    if (!g_real) {
        wchar_t sys[MAX_PATH];
        GetSystemDirectoryW(sys, MAX_PATH);
        g_real = LoadLibraryW((std::wstring(sys) + L"\\version.dll").c_str());
    }
    return g_real ? GetProcAddress(g_real, name) : nullptr;
}

#define FWD(ret, name, params, args)                                         \
    extern "C" ret WINAPI Proxy_##name params {                              \
        static auto fn = (ret(WINAPI*) params)Real(#name);                   \
        return fn args;                                                      \
    }

FWD(BOOL, GetFileVersionInfoA, (LPCSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD(BOOL, GetFileVersionInfoByHandle, (DWORD a, HANDLE b, LPVOID c, DWORD d), (a, b, c, d))
FWD(BOOL, GetFileVersionInfoExA, (DWORD a, LPCSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FWD(BOOL, GetFileVersionInfoExW, (DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e), (a, b, c, d, e))
FWD(DWORD, GetFileVersionInfoSizeA, (LPCSTR a, LPDWORD b), (a, b))
FWD(DWORD, GetFileVersionInfoSizeExA, (DWORD a, LPCSTR b, LPDWORD c), (a, b, c))
FWD(DWORD, GetFileVersionInfoSizeExW, (DWORD a, LPCWSTR b, LPDWORD c), (a, b, c))
FWD(DWORD, GetFileVersionInfoSizeW, (LPCWSTR a, LPDWORD b), (a, b))
FWD(BOOL, GetFileVersionInfoW, (LPCWSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD(DWORD, VerFindFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD(DWORD, VerFindFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD(DWORD, VerInstallFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR f, LPSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD(DWORD, VerInstallFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR f, LPWSTR g, PUINT h), (a, b, c, d, e, f, g, h))
FWD(DWORD, VerLanguageNameA, (DWORD a, LPSTR b, DWORD c), (a, b, c))
FWD(DWORD, VerLanguageNameW, (DWORD a, LPWSTR b, DWORD c), (a, b, c))
FWD(BOOL, VerQueryValueA, (LPCVOID a, LPCSTR b, LPVOID* c, PUINT d), (a, b, c, d))
FWD(BOOL, VerQueryValueW, (LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d), (a, b, c, d))

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring name(exe);
        name = name.substr(name.find_last_of(L'\\') + 1);
        // Only the game gets the mod; anything else in the folder (CefHost in bin64 loads its own) just gets version.dll.
        if (_wcsicmp(name.c_str(), L"Gw2-64.exe") == 0)
            CloseHandle(CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr));
    }
    if (reason == DLL_PROCESS_DETACH && g_log) {
        // the game process ending (a normal quit or a crash): no lock, other threads may be gone
        for (FILE* f : {g_log, g_sessionLog})
            if (f) { fputs("-- the game process is ending\n", f); fflush(f); }
    }
    return TRUE;
}
