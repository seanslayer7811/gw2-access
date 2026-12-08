// ArenaNet's PF pack files: a header, then typed and versioned chunks of packed structs whose
// pointers are offsets relative to the pointer field (64-bit when the header has flag 4).
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <stdexcept>

struct PfChunk { uint32_t magic; uint16_t version; size_t off, size; };

struct Pf {
    const uint8_t* d = nullptr;
    size_t n = 0;
    bool wide = false;
    uint32_t type = 0;
    std::vector<PfChunk> chunks;
    bool Parse(const std::vector<uint8_t>& v) {
        d = v.data();
        n = v.size();
        if (n < 12 || d[0] != 'P' || d[1] != 'F') return false;
        uint16_t flags;
        memcpy(&flags, d + 2, 2);
        wide = (flags & 4) != 0;
        memcpy(&type, d + 8, 4);
        size_t pos = 12;
        while (pos + 16 <= n) {
            uint32_t magic, next;
            uint16_t ver, hs;
            memcpy(&magic, d + pos, 4);
            memcpy(&next, d + pos + 4, 4);
            memcpy(&ver, d + pos + 8, 2);
            memcpy(&hs, d + pos + 10, 2);
            size_t total = (size_t)next + 8, end = pos + total < n ? pos + total : n;
            size_t start = pos + (hs > 16 ? hs : 16);
            chunks.push_back({magic, ver, pos + 16, end > start ? end - start : 0});
            pos += total > 16 ? total : 16;
        }
        return true;
    }
    const PfChunk* Find(const char* fcc) const {
        uint32_t m;
        memcpy(&m, fcc, 4);
        for (auto& c : chunks)
            if (c.magic == m) return &c;
        return nullptr;
    }
};

struct Cur {
    const Pf* f;
    size_t p;
    void Need(size_t k) const {
        if (p + k > f->n) throw std::runtime_error("field outside the file");
    }
    uint8_t U8() { Need(1); return f->d[p++]; }
    uint16_t U16() { Need(2); uint16_t v; memcpy(&v, f->d + p, 2); p += 2; return v; }
    uint32_t U32() { Need(4); uint32_t v; memcpy(&v, f->d + p, 4); p += 4; return v; }
    uint64_t U64() { Need(8); uint64_t v; memcpy(&v, f->d + p, 8); p += 8; return v; }
    float F32() { Need(4); float v; memcpy(&v, f->d + p, 4); p += 4; return v; }
    void Skip(size_t k) { Need(k); p += k; }
    // Ptr: absolute target or 0
    size_t Ptr() {
        size_t field = p;
        int64_t o = f->wide ? (int64_t)U64() : (int64_t)(int32_t)U32();
        if (!o) return 0;
        int64_t t = (int64_t)field + o;
        if (t < 0 || (size_t)t >= f->n) throw std::runtime_error("pointer outside the file");
        return (size_t)t;
    }
    // Array: count and a cursor at the first element
    size_t Array(Cur& at) {
        uint32_t count = U32();
        size_t t = Ptr();
        if (!t && count) throw std::runtime_error("null array with elements");
        at = {f, t ? t : p};
        return count;
    }
};
