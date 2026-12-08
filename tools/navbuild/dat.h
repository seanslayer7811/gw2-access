// Reading Gw2.dat: the archive header, the master file table, the id table, and ArenaNet's
// Huffman + LZ77 compression. Written from the published descriptions of the format.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#include <stdexcept>

struct DatEntry { uint64_t offset; uint32_t size; uint16_t comp, flags; };

// MSB-first bit reader over little-endian 32-bit words; every 0x4000th word (a block checksum)
// is skipped.
struct Bits {
    const uint8_t* d;
    size_t words, word = 0, skip;
    uint64_t acc = 0;
    uint32_t n = 0;
    Bits(const uint8_t* data, size_t len, size_t period) : d(data), words(len / 4), skip(period) { Refill(); }
    void Refill() {
        while (n <= 32) {
            if (skip && (word + 1) % skip == 0) ++word;
            if (word >= words) break;
            uint32_t w;
            memcpy(&w, d + word * 4, 4);
            ++word;
            acc |= (uint64_t)w << (32 - n);
            n += 32;
        }
    }
    uint32_t Peek(uint32_t k) const { return (uint32_t)(acc >> (64 - k)); }
    void Eat(uint32_t k) {
        if (k > n) throw std::runtime_error("truncated");
        acc = k == 64 ? 0 : acc << k;
        n -= k;
        if (n <= 32) Refill();
    }
    uint32_t Take(uint32_t k) {
        if (!k) return 0;
        uint32_t v = Peek(k);
        Eat(k);
        return v;
    }
};

static const int kMaxSym = 285, kMaxBits = 32;
static const uint16_t kNone = 0xffff;

struct Huff {
    uint16_t hashSym[256];
    uint8_t hashBits[256];
    uint32_t codeMin[kMaxBits];
    uint8_t codeBits[kMaxBits];
    uint16_t symOff[kMaxBits];
    uint16_t syms[kMaxSym];
    int levels = 0;
    bool single = false;
    uint16_t singleSym = 0;
    uint16_t Read(Bits& b) const {
        if (single) return singleSym;
        uint32_t h = b.Peek(8);
        if (hashSym[h] != kNone) { b.Eat(hashBits[h]); return hashSym[h]; }
        uint32_t v = b.Peek(32);
        int lv = 0;
        while (lv < levels && v < codeMin[lv]) ++lv;
        if (lv >= levels) throw std::runtime_error("bad huffman code");
        uint32_t cb = codeBits[lv];
        uint32_t dist = (v - codeMin[lv]) >> (32 - cb);
        if (dist > symOff[lv]) throw std::runtime_error("bad huffman code");
        uint16_t s = syms[symOff[lv] - dist];
        b.Eat(cb);
        return s;
    }
};

struct HuffBuilder {
    uint16_t head[kMaxBits], next[kMaxSym];
    HuffBuilder() { Clear(); }
    void Clear() {
        for (auto& h : head) h = kNone;
        for (auto& x : next) x = kNone;
    }
    void Add(uint16_t sym, uint8_t bits) {
        if (sym >= kMaxSym || bits >= kMaxBits) throw std::runtime_error("huffman symbol out of range");
        next[sym] = head[bits];
        head[bits] = sym;
    }
    bool Empty() const {
        for (auto h : head)
            if (h != kNone) return false;
        return true;
    }
    void Build(Huff& t) const {
        for (int i = 0; i < 256; ++i) { t.hashSym[i] = kNone; t.hashBits[i] = 0; }
        t.levels = 0;
        t.single = false;
        uint32_t code = 0, bits = 0;
        while (bits <= 8) {
            uint16_t s = head[bits];
            while (s != kNone) {
                size_t first = (uint16_t)(code << (8 - bits)), last = (uint16_t)((code + 1) << (8 - bits));
                if (last > 256) throw std::runtime_error("bad huffman lengths");
                for (size_t h = first; h < last; ++h) { t.hashSym[h] = s; t.hashBits[h] = (uint8_t)bits; }
                s = next[s];
                --code;
            }
            code = (code << 1) + 1;
            ++bits;
        }
        int count = 0;
        while (bits < (uint32_t)kMaxBits) {
            uint16_t s = head[bits];
            if (s != kNone) {
                while (s != kNone) {
                    if (count >= kMaxSym) throw std::runtime_error("too many symbols");
                    t.syms[count++] = s;
                    s = next[s];
                    --code;
                }
                t.codeMin[t.levels] = (code + 1) << (32 - bits);
                t.codeBits[t.levels] = (uint8_t)bits;
                t.symOff[t.levels] = (uint16_t)(count - 1);
                ++t.levels;
            }
            code = (code << 1) + 1;
            ++bits;
        }
    }
};

static const uint8_t kDict[256][2] = {
    {0x0A,3},{0x09,3},{0x08,3},{0x0C,4},{0x0B,4},{0x07,4},{0x00,4},{0xE0,5},{0x2A,5},{0x29,5},{0x06,5},{0x4A,6},{0x40,6},{0x2C,6},{0x2B,6},{0x28,6},
    {0x20,6},{0x05,6},{0x04,6},{0x49,7},{0x48,7},{0x27,7},{0x26,7},{0x25,7},{0x0D,7},{0x03,7},{0x6A,8},{0x69,8},{0x4C,8},{0x4B,8},{0x47,8},{0x24,8},
    {0xE8,9},{0xA0,9},{0x89,9},{0x88,9},{0x68,9},{0x67,9},{0x63,9},{0x60,9},{0x46,9},{0x23,9},{0xE9,10},{0xC9,10},{0xC0,10},{0xA9,10},{0xA8,10},{0x8A,10},
    {0x87,10},{0x80,10},{0x66,10},{0x65,10},{0x45,10},{0x44,10},{0x43,10},{0x2D,10},{0x02,10},{0x01,10},{0xE5,11},{0xC8,11},{0xAA,11},{0xA5,11},{0xA4,11},{0x8B,11},
    {0x85,11},{0x84,11},{0x6C,11},{0x6B,11},{0x64,11},{0x4D,11},{0x0E,11},{0xE7,12},{0xCA,12},{0xC7,12},{0xA7,12},{0xA6,12},{0x86,12},{0x83,12},{0xE6,13},{0xE4,13},
    {0xC4,13},{0x8C,13},{0x2E,13},{0x22,13},{0xEC,14},{0xC6,14},{0x6D,14},{0x4E,14},{0xEA,15},{0xCC,15},{0xAC,15},{0xAB,15},{0x8D,15},{0x11,15},{0x10,15},{0x0F,15},
    {0xFF,16},{0xFE,16},{0xFD,16},{0xFC,16},{0xFB,16},{0xFA,16},{0xF9,16},{0xF8,16},{0xF7,16},{0xF6,16},{0xF5,16},{0xF4,16},{0xF3,16},{0xF2,16},{0xF1,16},{0xF0,16},
    {0xEF,16},{0xEE,16},{0xED,16},{0xEB,16},{0xE3,16},{0xE2,16},{0xE1,16},{0xDF,16},{0xDE,16},{0xDD,16},{0xDC,16},{0xDB,16},{0xDA,16},{0xD9,16},{0xD8,16},{0xD7,16},
    {0xD6,16},{0xD5,16},{0xD4,16},{0xD3,16},{0xD2,16},{0xD1,16},{0xD0,16},{0xCF,16},{0xCE,16},{0xCD,16},{0xCB,16},{0xC5,16},{0xC3,16},{0xC2,16},{0xC1,16},{0xBF,16},
    {0xBE,16},{0xBD,16},{0xBC,16},{0xBB,16},{0xBA,16},{0xB9,16},{0xB8,16},{0xB7,16},{0xB6,16},{0xB5,16},{0xB4,16},{0xB3,16},{0xB2,16},{0xB1,16},{0xB0,16},{0xAF,16},
    {0xAE,16},{0xAD,16},{0xA3,16},{0xA2,16},{0xA1,16},{0x9F,16},{0x9E,16},{0x9D,16},{0x9C,16},{0x9B,16},{0x9A,16},{0x99,16},{0x98,16},{0x97,16},{0x96,16},{0x95,16},
    {0x94,16},{0x93,16},{0x92,16},{0x91,16},{0x90,16},{0x8F,16},{0x8E,16},{0x82,16},{0x81,16},{0x7F,16},{0x7E,16},{0x7D,16},{0x7C,16},{0x7B,16},{0x7A,16},{0x79,16},
    {0x78,16},{0x77,16},{0x76,16},{0x75,16},{0x74,16},{0x73,16},{0x72,16},{0x71,16},{0x70,16},{0x6F,16},{0x6E,16},{0x62,16},{0x61,16},{0x5F,16},{0x5E,16},{0x5D,16},
    {0x5C,16},{0x5B,16},{0x5A,16},{0x59,16},{0x58,16},{0x57,16},{0x56,16},{0x55,16},{0x54,16},{0x53,16},{0x52,16},{0x51,16},{0x50,16},{0x4F,16},{0x42,16},{0x41,16},
    {0x3F,16},{0x3E,16},{0x3D,16},{0x3C,16},{0x3B,16},{0x3A,16},{0x39,16},{0x38,16},{0x37,16},{0x36,16},{0x35,16},{0x34,16},{0x33,16},{0x32,16},{0x31,16},{0x30,16},
    {0x2F,16},{0x21,16},{0x1F,16},{0x1E,16},{0x1D,16},{0x1C,16},{0x1B,16},{0x1A,16},{0x19,16},{0x18,16},{0x17,16},{0x16,16},{0x15,16},{0x14,16},{0x13,16},{0x12,16},
};

static const Huff& Dictionary() {
    static Huff t;
    static bool built;
    if (!built) {
        HuffBuilder b;
        for (auto& e : kDict) b.Add(e[0], e[1]);
        b.Build(t);
        built = true;
    }
    return t;
}

static void ReadLengths(Bits& b, HuffBuilder& hb, Huff& out) {
    int count = (int)b.Take(16);
    if (count > kMaxSym) throw std::runtime_error("too many symbols");
    hb.Clear();
    const Huff& dict = Dictionary();
    int remaining = count - 1;
    uint16_t single = (uint16_t)remaining;
    while (remaining >= 0) {
        uint16_t code = dict.Read(b);
        uint8_t cb = code & 0x1f;
        int n = (code >> 5) + 1;
        if (cb == 0) { remaining -= n; continue; }
        while (n-- > 0) {
            if (remaining < 0) throw std::runtime_error("code lengths overflow");
            hb.Add((uint16_t)remaining--, cb);
        }
    }
    if (hb.Empty()) { out.single = true; out.singleSym = single; return; }
    hb.Build(out);
}

// A compressed entry: 4 bytes, the inflated size, then the stream. limit: stop after that much.
static std::vector<uint8_t> Inflate(const uint8_t* in, size_t len, uint32_t limit = 0xffffffff) {
    Bits b(in, len, 0x4000);
    b.Take(32);
    uint32_t size = b.Take(32);
    if (size > limit) size = limit;
    std::vector<uint8_t> out;
    out.reserve(size);
    b.Take(4);
    uint32_t bias = b.Take(4) + 1;
    HuffBuilder hb;
    Huff symbols, offsets;
    while (out.size() < size) {
        ReadLengths(b, hb, symbols);
        ReadLengths(b, hb, offsets);
        uint32_t maxCodes = (b.Take(4) + 1) << 12, codes = 0;
        while (codes < maxCodes && out.size() < size) {
            ++codes;
            uint32_t s = symbols.Read(b);
            if (s < 0x100) { out.push_back((uint8_t)s); continue; }
            s -= 0x100;
            uint32_t q = s / 4, r = s % 4, copy;
            if (q == 0) copy = s;
            else if (q <= 6) copy = (1u << (q - 1)) * (4 + r);
            else if (s == 28) copy = 0xff;
            else throw std::runtime_error("bad copy size");
            if (q > 1 && s != 28) copy |= b.Take(q - 1);
            copy += bias;
            uint32_t o = offsets.Read(b);
            uint32_t oq = o / 2, orr = o % 2, dist;
            if (oq == 0) dist = o;
            else if (oq <= 16) dist = (1u << (oq - 1)) * (2 + orr);
            else throw std::runtime_error("bad copy offset");
            if (oq > 1) dist |= b.Take(oq - 1);
            size_t d = (size_t)dist + 1;
            if (d > out.size()) throw std::runtime_error("back reference before start");
            size_t c = copy;
            if (c > size - out.size()) c = size - out.size();
            size_t start = out.size() - d;
            for (size_t i = 0; i < c; ++i) out.push_back(out[start + i]);
        }
    }
    return out;
}

struct Dat {
    FILE* f = nullptr;
    uint64_t fileSize = 0;
    std::vector<DatEntry> entries;
    std::vector<uint32_t> baseId, fileId;
    std::unordered_map<uint32_t, uint32_t> byId;

    void ReadAt(void* buf, size_t n, uint64_t off) {
        _fseeki64(f, (long long)off, SEEK_SET);
        if (fread(buf, 1, n, f) != n) throw std::runtime_error("read failed");
    }
    void Open(const char* path) {
        f = fopen(path, "rb");
        if (!f) throw std::runtime_error("cannot open the archive");
        _fseeki64(f, 0, SEEK_END);
        fileSize = (uint64_t)_ftelli64(f);
        uint8_t h[40];
        ReadAt(h, 40, 0);
        if (memcmp(h + 1, "AN\x1a", 3)) throw std::runtime_error("not Gw2.dat");
        uint64_t mftOff;
        uint32_t mftSize;
        memcpy(&mftOff, h + 24, 8);
        memcpy(&mftSize, h + 32, 4);
        std::vector<uint8_t> mft(mftSize);
        ReadAt(mft.data(), mftSize, mftOff);
        if (memcmp(mft.data(), "Mft\x1a", 4)) throw std::runtime_error("no MFT");
        size_t n = mftSize / 24;
        entries.resize(n);
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* e = mft.data() + i * 24;
            memcpy(&entries[i].offset, e, 8);
            memcpy(&entries[i].size, e + 8, 4);
            memcpy(&entries[i].comp, e + 12, 2);
            memcpy(&entries[i].flags, e + 14, 2);
        }
        baseId.assign(n, 0);
        fileId.assign(n, 0);
        std::vector<uint8_t> table = Raw(2);
        for (size_t i = 0; i + 8 <= table.size(); i += 8) {
            uint32_t id, idx;
            memcpy(&id, &table[i], 4);
            memcpy(&idx, &table[i + 4], 4);
            if (!id && !idx) continue;
            if (idx >= n) continue;
            byId[id] = idx;
            if (!baseId[idx]) baseId[idx] = id;
            else if (!fileId[idx]) fileId[idx] = id;
            if (baseId[idx] && fileId[idx] && baseId[idx] > fileId[idx]) std::swap(baseId[idx], fileId[idx]);
        }
    }
    std::vector<uint8_t> Raw(uint32_t i, size_t maxLen = SIZE_MAX) {
        const DatEntry& e = entries.at(i);
        if (!(e.flags & 1) || e.offset + e.size > fileSize) throw std::runtime_error("unused entry");
        size_t n = e.size < maxLen ? e.size : maxLen;
        std::vector<uint8_t> buf(n);
        if (n) ReadAt(buf.data(), n, e.offset);
        return buf;
    }
    static std::vector<uint8_t> StripChecksums(const std::vector<uint8_t>& s) {
        std::vector<uint8_t> out;
        out.reserve(s.size());
        for (size_t p = 0; p < s.size(); p += 0x10000) {
            size_t n = std::min<size_t>(0x10000, s.size() - p);
            out.insert(out.end(), s.begin() + p, s.begin() + p + (n >= 4 ? n - 4 : 0));
        }
        return out;
    }
    std::vector<uint8_t> Read(uint32_t i) {
        std::vector<uint8_t> raw = Raw(i);
        if (entries[i].comp & 8) return Inflate(raw.data(), raw.size());
        return StripChecksums(raw);
    }
    // The first bytes of a file, decoding as little as possible.
    std::vector<uint8_t> Peek(uint32_t i, uint32_t len) {
        const DatEntry& e = entries.at(i);
        if (!(e.comp & 8)) {
            auto v = StripChecksums(Raw(i, 0x10000));
            if (v.size() > len) v.resize(len);
            return v;
        }
        size_t in = 4096;
        for (;;) {
            auto raw = Raw(i, in);
            try {
                return Inflate(raw.data(), raw.size(), len);
            } catch (std::runtime_error& ex) {
                if (strcmp(ex.what(), "truncated") || raw.size() >= e.size) throw;
                in *= 8;
            }
        }
    }
};
