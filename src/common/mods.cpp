// See mods.h. The same file in the ports of Warrior Within and The Two Thrones.
#include "mods.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"

namespace fs = std::filesystem;

namespace mods {
std::string g_enabled = kOnAtFirst;

namespace {
constexpr uint32_t kReadAhead = 4 << 20;  // more than one of the game's read blocks
constexpr uint32_t kMagic = 0xEEFFC099;   // in every record of an archive entry: size, this, key, data
constexpr uint32_t kLastKey = 0x0FF7C0DE;  // the key of the record that ends an entry
constexpr uint32_t kPiece = 0x20000;      // the archive's entries are packed in pieces of this size
constexpr uint32_t kSector = 0x800;
constexpr uint32_t kMostEntry = 256u << 20;  // more than any entry unpacks to
using Bytes = std::vector<uint8_t>;

std::string Utf8(const fs::path& p) {
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
}
uint32_t U32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
void Put32(Bytes& b, uint32_t v) { b.insert(b.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); }

// what is wrong with a mod, in words the menu shows
struct Bad { std::string why; };
constexpr char kDamaged[] = "The file is damaged or incomplete.";
constexpr char kNewParts[] = "It adds new parts to the game in a way this version can't use.";
constexpr char kScript[] = "It changes the game's scripts, which the Xbox version has built into the program: they can't be replaced.";
constexpr char kLayout[] = "It has models, pictures or movements in the PC version's own format, which the Xbox version can't read.";
constexpr char kDiffers[] = "It was made for the PC version, and the Xbox game differs where it makes its changes.";

struct Reader {
    const uint8_t* p;
    size_t left;
    const uint8_t* Take(size_t n) {
        if (n > left) throw Bad{kDamaged};
        const uint8_t* at = p;
        p += n;
        left -= n;
        return at;
    }
    uint32_t U() { return U32(Take(4)); }
    std::string Str() {
        const uint32_t n = U();
        return std::string(reinterpret_cast<const char*>(Take(n)), n);
    }
};

// ---- zlib's packing, which a mod's parts have

bool Inflate(const uint8_t* s, size_t n, uint8_t* out, size_t size) {
    if (n < 6 || (s[0] & 15) != 8 || (s[0] << 8 | s[1]) % 31 || s[1] & 32) return false;
    const uint8_t* end = s + n;
    s += 2;
    uint32_t bits = 0, have = 0;
    size_t o = 0;
    bool ok = true;
    auto take = [&](uint32_t k) -> uint32_t {
        while (have < k) {
            if (s == end) { ok = false; return 0; }
            bits |= uint32_t(*s++) << have;
            have += 8;
        }
        const uint32_t v = bits & ((1u << k) - 1);
        bits >>= k;
        have -= k;
        return v;
    };
    struct Codes {
        std::array<uint16_t, 16> count{};
        std::array<uint16_t, 288> symbol{};
        bool Make(const uint8_t* lengths, uint32_t n) {
            count.fill(0);
            for (uint32_t i = 0; i < n; i++) count[lengths[i]]++;
            int left = 1;
            std::array<uint16_t, 16> at{};
            for (uint32_t k = 1; k < 16; k++) {
                if ((left = left * 2 - count[k]) < 0) return false;
                if (k < 15) at[k + 1] = uint16_t(at[k] + count[k]);
            }
            for (uint32_t i = 0; i < n; i++)
                if (lengths[i]) symbol[at[lengths[i]]++] = uint16_t(i);
            return true;
        }
    };
    auto next = [&](const Codes& c) -> uint32_t {
        int code = 0, first = 0, index = 0;
        for (uint32_t k = 1; k < 16 && ok; k++) {
            code |= int(take(1));
            if (code - c.count[k] < first) return c.symbol[size_t(index + code - first)];
            index += c.count[k];
            first = (first + c.count[k]) << 1;
            code <<= 1;
        }
        ok = false;
        return 0;
    };
    static constexpr uint16_t kLength[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static constexpr uint8_t kLengthBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static constexpr uint16_t kBack[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    for (bool last = false; !last && ok;) {
        last = take(1);
        const uint32_t kind = take(2);
        if (kind == 3) return false;
        if (kind == 0) {
            bits = have = 0;
            if (end - s < 4) return false;
            const size_t k = size_t(s[0] | s[1] << 8);
            if ((k ^ size_t(s[2] | s[3] << 8)) != 0xFFFF || k > size_t(end - s) - 4 || k > size - o) return false;
            std::memcpy(out + o, s + 4, k);
            s += 4 + k;
            o += k;
            continue;
        }
        uint8_t lengths[320] = {};
        uint32_t literals = 288, distances = 30;
        if (kind == 1) {
            for (uint32_t i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (uint32_t i = 288; i < 318; i++) lengths[i] = 5;
        } else {
            static constexpr uint8_t kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            literals = take(5) + 257;
            distances = take(5) + 1;
            const uint32_t k = take(4) + 4;
            if (literals > 286 || distances > 30) return false;
            uint8_t own[19] = {};
            for (uint32_t i = 0; i < k; i++) own[kOrder[i]] = uint8_t(take(3));
            Codes c;
            if (!c.Make(own, 19)) return false;
            for (uint32_t i = 0; i < literals + distances && ok;) {
                const uint32_t v = next(c);
                if (v < 16) { lengths[i++] = uint8_t(v); continue; }
                if (v == 16 && !i) return false;
                const uint8_t was = v == 16 ? lengths[i - 1] : uint8_t(0);
                uint32_t times = v == 16 ? 3 + take(2) : v == 17 ? 3 + take(3) : 11 + take(7);
                if (i + times > literals + distances) return false;
                while (times--) lengths[i++] = was;
            }
        }
        Codes a, b;
        if (!ok || !a.Make(lengths, literals) || !b.Make(lengths + literals, distances)) return false;
        while (ok) {
            const uint32_t v = next(a);
            if (!ok || v == 256) break;
            if (v < 256) {
                if (o == size) return false;
                out[o++] = uint8_t(v);
                continue;
            }
            if (v > 285) return false;
            uint32_t k = kLength[v - 257] + take(kLengthBits[v - 257]);
            const uint32_t d = next(b);
            if (d > 29) return false;
            const size_t back = kBack[d] + size_t(take(d < 2 ? 0 : d / 2 - 1));
            if (!ok || back > o || k > size - o) return false;
            for (; k; k--, o++) out[o] = out[o - back];
        }
    }
    return ok && o == size;
}

// ---- a mod file

struct Splice { uint32_t from, to; std::vector<uint32_t> blobs; };  // records [from, to) become these blobs
struct Change { uint32_t key, records; std::vector<Splice> splices; };
struct Mod {
    std::string file, game, name, author, version, about;
    std::vector<Bytes> blobs;  // each one a whole record
    std::vector<Change> changes;
    uint32_t left_out = 0;     // whole files and entries it adds, which are not used
    std::string problem;       // why it can't be used; empty: it can
};

// a collection of separate fixes: those of them the Xbox version can use are used
bool Partly(const Mod& m) {
    return std::any_of(kGame.collections.begin(), kGame.collections.end(), [&](const char* name) { return m.name == name; });
}

void Head(Reader& r, Mod& m, uint32_t& format) {
    if (std::memcmp(r.Take(8), "JADEJTM1", 8)) throw Bad{"This is not a mod file."};
    format = r.U();
    r.U();
    m.game = r.Str();
    r.Str();       // the archive's name
    r.Take(8);     // its size and
    r.Take(32);    // SHA-256: the PC version's, never the Xbox disc's
    m.name = r.Str();
    m.author = r.Str();
    m.version = r.Str();
    m.about = r.Str();
}

Bytes Blob(Reader& r) {
    const uint8_t packed = *r.Take(1);
    const uint32_t size = r.U(), stored = r.U();
    const uint8_t* at = r.Take(stored);
    if (packed > 1 || size > kMostEntry || size < 12 || (!packed && stored != size)) throw Bad{kDamaged};
    if (!packed) return Bytes(at, at + stored);
    Bytes out(size);
    if (!Inflate(at, stored, out.data(), size))
        throw Bad{kDamaged};
    return out;
}

void Body(Reader& r, Mod& m, uint32_t format) {
    const Bad unknown{kNewParts};
    r.Str();  // the date
    r.Str();  // the program that made it
    r.Str();  // a picture
    if (format != 3 && format != 4 && format != 8 && format != 9) throw unknown;
    r.Take(size_t(r.U()) * 4);  // the keys that are new to the game
    if (format >= 4)
        for (uint32_t n = r.U(); n; n--) m.blobs.push_back(Blob(r));
    for (uint32_t n = r.U(); n; n--) {
        Change c;
        c.key = r.U();
        if (*r.Take(1) != 1) throw unknown;  // 1: records replaced; others: a new entry, one taken out
        c.records = r.U();
        r.Take(32);  // the PC entry's SHA-256
        for (uint32_t k = r.U(); k; k--) {
            Splice s;
            s.from = r.U();
            s.to = r.U();
            for (uint32_t i = r.U(); i; i--) {
                if (format >= 4) {
                    s.blobs.push_back(r.U());
                } else {
                    const uint32_t size = r.U();
                    const uint8_t* at = r.Take(size);
                    if (size < 12) throw Bad{kDamaged};
                    s.blobs.push_back(uint32_t(m.blobs.size()));
                    m.blobs.emplace_back(at, at + size);
                }
                if (s.blobs.back() >= m.blobs.size()) throw Bad{kDamaged};
            }
            if (s.from > s.to || s.to > c.records) throw Bad{kDamaged};
            c.splices.push_back(std::move(s));
        }
        m.changes.push_back(std::move(c));
    }
    // later formats have whole files here, before the closing mark
    if (r.left < 40 || std::memcmp(r.p + r.left - 40, "JTMHASH1", 8)) throw Bad{kDamaged};
    if (r.left != 40) m.left_out++;
    if (m.left_out && !Partly(m)) throw unknown;
    for (const Change& c : m.changes)
        for (const Splice& s : c.splices)
            for (uint32_t i : s.blobs)
                if (const Bytes& b = m.blobs[i]; U32(b.data() + 4) != kMagic || U32(b.data()) != b.size() - 12) throw Bad{kDamaged};
}

std::shared_ptr<const Mod> Load(const fs::path& path) {
    auto m = std::make_shared<Mod>();
    m->file = Utf8(path.filename());
    m->name = Utf8(path.stem());
    try {
        std::ifstream f(path, std::ios::binary);
        // the start first: other games' mods can be large, and only their game's name is needed
        Bytes d(0x10000);
        f.read(reinterpret_cast<char*>(d.data()), std::streamsize(d.size()));
        d.resize(size_t(f.gcount()));
        uint32_t format = 0;
        {
            Reader r{d.data(), d.size()};
            Mod head;
            Head(r, head, format);
            head.file = m->file;
            if (head.name.empty()) head.name = m->name;
            *m = std::move(head);
        }
        if (m->game != kGame.name) return m;
        f.clear();
        std::error_code ec;
        const uint64_t size = fs::file_size(path, ec);
        if (ec || size > 1u << 30) throw Bad{"The file can't be read."};
        d.resize(size_t(size));
        f.seekg(0);
        if (!f.read(reinterpret_cast<char*>(d.data()), std::streamsize(d.size()))) throw Bad{"The file can't be read."};
        Reader r{d.data(), d.size()};
        Mod again;
        Head(r, again, format);
        Body(r, *m, format);
    } catch (const Bad& b) {
        m->problem = b.why;
        m->blobs.clear();
        m->changes.clear();
    }
    return m;
}

// ---- LZO1X, the archive's packing

bool Unpack(const uint8_t* s, size_t n, uint8_t* out, size_t size) {
    size_t i = 0, o = 0;
    bool ok = true;
    uint32_t last = 0;  // literals the last step copied, 4 for a long run
    auto byte = [&]() -> uint32_t { return i < n ? s[i++] : (ok = false, 1u); };
    auto lits = [&](size_t k) {
        if (k > n - i || k > size - o) { ok = false; return; }
        std::memcpy(out + o, s + i, k);
        i += k;
        o += k;
    };
    auto copy = [&](size_t back, size_t k) {
        if (!back || back > o || k > size - o) { ok = false; return; }
        for (; k; k--, o++) out[o] = out[o - back];
    };
    auto more = [&](size_t v) {
        uint32_t b;
        while (!(b = byte())) if ((v += 255) > size) { ok = false; break; }
        return v + b;
    };
    if (n && s[0] > 17) {
        const uint32_t k = s[i++] - 17u;
        lits(k);
        last = std::min(k, 4u);
    }
    while (ok) {
        const uint32_t t = byte();
        uint32_t next;
        if (t < 16) {
            if (!last) {
                lits(t ? t + 3 : more(18));
                last = 4;
                continue;
            }
            const uint32_t h = byte();
            if (last == 4) copy(2049 + (t >> 2) + (h << 2), 3);
            else copy(1 + (t >> 2) + (h << 2), 2);
            next = t & 3;
        } else if (t >= 64) {
            copy(1 + (t >> 2 & 7) + (size_t(byte()) << 3), (t >> 5) + 1);
            next = t & 3;
        } else {
            const uint32_t mask = t >= 32 ? 31 : 7;
            const size_t k = t & mask ? (t & mask) + 2 : more(mask + 2);
            uint32_t v = byte();
            v |= byte() << 8;
            if (t >= 32) {
                copy(1 + (v >> 2), k);
            } else {
                const size_t back = (size_t(t & 8) << 11) + (v >> 2);
                if (!back) return ok && o == size;  // the end mark
                copy(back + 0x4000, k);
            }
            next = v & 3;
        }
        lits(next);
        last = next;
    }
    return false;
}

Bytes Pack(const uint8_t* s, size_t n) {
    Bytes out;
    out.reserve(n + n / 16 + 64);
    constexpr uint32_t kNone = ~0u;
    std::vector<uint32_t> first(1 << 14, kNone), before(n, kNone);
    auto hash = [&](size_t i) { return (U32(s + i) * 0x9E3779B1u) >> 18; };
    auto zeros = [&](size_t v) {
        for (; v > 255; v -= 255) out.push_back(0);
        out.push_back(uint8_t(v));
    };
    size_t from = 0;  // literals waiting
    auto flush = [&](size_t to) {
        const size_t k = to - from;
        if (!k) return;
        if (out.empty() && k <= 238) out.push_back(uint8_t(17 + k));
        else if (k <= 3) out[out.size() - 2] |= uint8_t(k);
        else if (k <= 18) out.push_back(uint8_t(k - 3));
        else { out.push_back(0); zeros(k - 18); }
        out.insert(out.end(), s + from, s + to);
        from = to;
    };
    size_t i = 0;
    while (i + 4 <= n) {
        const uint32_t h = hash(i);
        size_t best = 0, back = 0;
        if (i >= 4) {  // the first four bytes are always literals
            int tries = 48;
            for (uint32_t c = first[h]; c != kNone && i - c <= 0xBFFF && tries--; c = before[c]) {
                if (best && (i + best >= n || s[c + best] != s[i + best])) continue;
                size_t k = 0;
                while (i + k < n && s[c + k] == s[i + k]) k++;
                if (k >= 4 && k > best) { best = k; back = i - c; }
            }
        }
        if (!best) {
            before[i] = first[h];
            first[h] = uint32_t(i++);
            continue;
        }
        flush(i);
        if (best <= 8 && back <= 0x800) {
            out.push_back(uint8_t((best - 1) << 5 | ((back - 1) & 7) << 2));
            out.push_back(uint8_t((back - 1) >> 3));
        } else {
            const bool near = back <= 0x4000;
            const size_t d = near ? back - 1 : back - 0x4000, most = near ? 33 : 9;
            const uint8_t mark = near ? 32 : uint8_t(16 | (d >> 11 & 8));
            if (best <= most) out.push_back(uint8_t(mark | (best - 2)));
            else { out.push_back(mark); zeros(best - most); }
            out.push_back(uint8_t(d << 2));
            out.push_back(uint8_t(d >> 6));
        }
        for (const size_t to = i + best; i < to; i++)
            if (i + 4 <= n) {
                const uint32_t at = hash(i);
                before[i] = first[at];
                first[at] = uint32_t(i);
            }
        from = i;
    }
    flush(n);
    out.insert(out.end(), {17, 0, 0});
    return out;
}

// ---- the archive

struct Archive {
    std::string path;
    uint64_t size = 0;
    std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> at;  // key: the entry's place, and where that is written

    explicit Archive(const std::string& p) : path(p), size(kernel::GameFileSize(p)) {
        uint8_t h[0x44];
        if (kernel::ReadGameFileAt(path, 0, h, sizeof h) != sizeof h || std::memcmp(h, "BIG", 4)) return;
        const uint32_t count = U32(h + 0x2c), table = U32(h + 0x34);
        if (!count || count > 100000 || U32(h + 0x38) != ~0u) return;  // one table is all this archive has
        Bytes t(size_t(count) * 8);
        if (kernel::ReadGameFileAt(path, table, t.data(), uint32_t(t.size())) != t.size()) return;
        for (uint32_t i = 0; i < count; i++)
            if (const uint32_t key = U32(&t[i * 8 + 4]); key != ~0u) at[key] = {U32(&t[i * 8]), table + i * 8};
    }
    bool Entry(uint32_t key, Bytes& out) const {
        auto it = at.find(key);
        uint8_t h[4];
        if (it == at.end() || kernel::ReadGameFileAt(path, it->second.first, h, 4) != 4) return false;
        Bytes d(U32(h));
        if (d.size() > size || kernel::ReadGameFileAt(path, it->second.first + 4ull, d.data(), uint32_t(d.size())) != d.size()) return false;
        out.clear();
        for (size_t p = 0; p + 8 <= d.size();) {
            const uint32_t whole = U32(&d[p]), packed = U32(&d[p + 4]);
            p += 8;
            if (!whole) return true;
            if (whole > kPiece || packed > d.size() - p) return false;
            const size_t o = out.size();
            out.resize(o + whole);
            if (whole == packed) std::memcpy(&out[o], &d[p], whole);
            else if (!Unpack(&d[p], packed, &out[o], whole)) return false;
            p += packed;
        }
        return !out.empty();  // an entry that fills its last sector has no closing mark
    }
};

// an entry as the archive holds it: its size, the packed pieces, an end mark, to the end of a sector
Bytes Packed(const Bytes& entry) {
    Bytes out(4);
    for (size_t p = 0; p < entry.size(); p += kPiece) {
        const uint32_t whole = uint32_t(std::min<size_t>(kPiece, entry.size() - p));
        Bytes z = Pack(&entry[p], whole);
        const bool stored = z.size() >= whole;
        Put32(out, whole);
        Put32(out, stored ? whole : uint32_t(z.size()));
        if (stored) out.insert(out.end(), &entry[p], &entry[p] + whole);
        else out.insert(out.end(), z.begin(), z.end());
    }
    Put32(out, 0);
    Put32(out, 0);
    out.resize((out.size() + kSector - 1) / kSector * kSector);
    const uint32_t n = uint32_t(out.size() - 4);
    std::memcpy(out.data(), &n, 4);
    return out;
}

// ---- what a mod's changes are in the Xbox version

// Records are found by their keys: the PC version's entries, which mods are made from, have a few more or fewer.
struct Entry {
    Bytes data;
    std::vector<uint32_t> starts;  // where each record begins; empty: it can't be read
    std::unordered_map<uint32_t, std::vector<uint32_t>> at;  // key: its records
    explicit Entry(const Archive& a, uint32_t key) {
        if (!a.Entry(key, data)) return;
        size_t p = 0;
        while (p + 12 <= data.size() && U32(&data[p + 4]) == kMagic && U32(&data[p]) <= data.size() - p - 12) {
            at[U32(&data[p + 8])].push_back(uint32_t(starts.size()));
            starts.push_back(uint32_t(p));
            p += 12 + size_t(U32(&data[p]));
        }
        if (p != data.size()) starts.clear();
    }
    const uint8_t* Record(uint32_t i) const { return &data[starts[i]]; }
};

// A script's record: the size of its variables, the size of its code, the code in instructions of 8 bytes, the last
// byte of the last one 0x1F, its texts.
bool IsScript(const uint8_t* record) {
    const uint32_t size = U32(record);
    if (size < 16) return false;
    const uint32_t code = U32(record + 16);
    return code && code % 8 == 0 && code <= size - 8 && record[20 + code - 1] == 0x1F;
}
bool IsObject(const uint8_t* record) { return U32(record) >= 8 && !std::memcmp(record + 12, ".gao", 4); }

uint64_t Hash(const uint8_t* p, size_t n) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}
const Native* NativeOf(const Bytes& b) {
    const uint32_t key = U32(&b[8]);
    for (const Native& n : kGame.natives)
        if (n.key == key && n.hash == Hash(&b[12], b.size() - 12)) return &n;
    return nullptr;
}

// A picture: 56 bytes that say what it is, the same in both versions for this kind, and in one of its two records its
// pixels, in blocks of 4 by 4, each size after the first half as large.
bool IsPicture(const uint8_t* record) { return U32(record) >= 56 && U32(record + 16) == ~0u && U32(record + 44) == 0xC0DEC0DE; }
bool SamePicture(const uint8_t* own, const Bytes& b) {
    const uint8_t *o = own + 12, *n = &b[12];
    const uint32_t format = U32(n + 40), wide = U32(n + 44), high = U32(n + 48), size = uint32_t(b.size() - 12);
    if (std::memcmp(o, n, 44) || (format != 5 && format != 7)) return false;
    if (!wide || !high || wide > 2048 || high > 2048 || (wide & (wide - 1)) || (high & (high - 1)) || U32(n + 52) > 11) return false;
    if ((U32(own) == 56) != (size == 56)) return false;
    uint32_t all = 56;
    for (uint32_t i = 0; i <= U32(n + 52); i++)
        all += std::max(1u, (wide >> i) / 4) * std::max(1u, (high >> i) / 4) * (format == 5 ? 8 : 16);
    return size == 56 || size == all;
}

// Whether a record of a mod can stand where the game's is. Objects are the same in both versions; the rest of what
// has the same size and differs in little (a number, a reference) is too. Null: it can; else why not.
const char* Fits(const uint8_t* own, const Bytes& b) {
    if (IsScript(own) || IsScript(b.data())) return kScript;
    if (IsPicture(own) || IsPicture(b.data())) return IsPicture(own) && IsPicture(b.data()) && SamePicture(own, b) ? nullptr : kLayout;
    const uint32_t size = U32(own);
    if (size != b.size() - 12 || size < 8 || std::memcmp(own + 12, &b[12], 8)) return kLayout;
    size_t other = 0;
    for (size_t i = 12; i < b.size(); i++) other += own[i] != b[i];
    return IsObject(own) || other <= std::max<size_t>(4, size / 20) ? nullptr : kLayout;
}
// a record the game doesn't have there: objects, and the materials objects name
const char* Fits(const Bytes& b) {
    if (IsScript(b.data())) return kScript;
    const bool material = b.size() >= 20 && b.size() < 400 && U32(&b[12]) == 5 && U32(&b[16]) == 9;
    return IsObject(b.data()) || material ? nullptr : kLayout;
}

struct Piece { const Bytes* blob; std::string mod; };
struct Edit {
    std::map<uint32_t, Piece> replaced;  // by record
    std::map<uint32_t, Piece> added;     // by key, before the record that ends the entry
};
using Edits = std::map<uint32_t, Edit>;  // by entry
struct Result {
    std::string problem;  // it can't be used
    uint32_t used = 0, left_out = 0;
    std::vector<bool*> effects;
};
using Problems = std::map<std::string, std::string>;  // by file name
using List = std::vector<std::shared_ptr<const Mod>>;
using Entries = std::map<uint32_t, std::shared_ptr<const Entry>>;

// Adds a mod's changes to those of the ones before it, whole or not at all: only a collection is used in part.
Result Add(const Archive& a, const Mod& m, Entries& entries, Edits& edits) {
    Result r;
    r.left_out = m.left_out;
    const bool partly = Partly(m);
    Edits mine;
    auto skip = [&](const char* why) {
        r.left_out++;
        if (!partly && r.problem.empty()) r.problem = why;
        return !r.problem.empty();
    };
    for (const Change& c : m.changes) {
        // scripts the port has the same change for need nothing of the archive
        std::vector<const Splice*> rest;
        for (const Splice& s : c.splices) {
            std::vector<const Native*> own;
            for (uint32_t i : s.blobs)
                if (const Native* n = NativeOf(m.blobs[i])) own.push_back(n);
            if (own.empty() || own.size() != s.blobs.size()) {
                rest.push_back(&s);
                continue;
            }
            r.used += uint32_t(own.size());
            for (const Native* n : own)
                if (std::find(r.effects.begin(), r.effects.end(), n->effect) == r.effects.end()) r.effects.push_back(n->effect);
        }
        if (rest.empty()) continue;
        auto& e = entries[c.key];
        if (!e) e = std::make_shared<Entry>(a, c.key);
        const uint32_t count = uint32_t(e->starts.size());
        for (const Splice* at : rest) {
            const Splice& s = *at;
            if (!count || (s.from != s.to && s.to - s.from != s.blobs.size())) {
                const bool script = std::any_of(s.blobs.begin(), s.blobs.end(), [&](uint32_t i) { return IsScript(m.blobs[i].data()); });
                if (skip(script ? kScript : count ? kLayout : kDiffers)) return r;
                continue;
            }
            for (uint32_t i = 0; i < s.blobs.size(); i++) {
                const Bytes& b = m.blobs[s.blobs[i]];
                const uint32_t key = U32(&b[8]);
                const auto own = e->at.find(key);
                if (s.from == s.to) {
                    if (own != e->at.end()) continue;  // the Xbox version has it there
                    // new records go before the last one, wherever that is
                    const bool end = c.records - s.from <= 1 && U32(e->Record(count - 1) + 8) == kLastKey;
                    const char* why = end ? Fits(b) : IsScript(b.data()) ? kScript : kDiffers;
                    if (why) {
                        if (skip(why)) return r;
                        continue;
                    }
                    mine[c.key].added[key] = {&b, m.name};
                    r.used++;
                    continue;
                }
                if (own == e->at.end()) {
                    if (skip(IsScript(b.data()) ? kScript : kDiffers)) return r;
                    continue;
                }
                const uint32_t near = s.from + i;
                const uint32_t record = *std::min_element(own->second.begin(), own->second.end(), [&](uint32_t x, uint32_t y) {
                    return std::max(x, near) - std::min(x, near) < std::max(y, near) - std::min(y, near);
                });
                const uint8_t* old = e->Record(record);
                if (U32(old) == b.size() - 12 && !std::memcmp(old + 12, &b[12], b.size() - 12)) continue;
                if (const char* why = Fits(old, b)) {
                    if (skip(why)) return r;
                    continue;
                }
                mine[c.key].replaced[record] = {&b, m.name};
                r.used++;
            }
        }
    }
    if (!r.used) {
        r.problem = kDiffers;
        return r;
    }
    // the first of two mods that change the same thing wins
    auto clash = [&](const std::map<uint32_t, Piece>& before, const std::map<uint32_t, Piece>& now) {
        for (auto& [k, p] : now)
            if (auto o = before.find(k); o != before.end() && *o->second.blob != *p.blob) {
                r.problem = "It changes the same part of the game as \"" + o->second.mod + "\". Turn one of them off.";
                return true;
            }
        return false;
    };
    for (auto& [key, e] : mine)
        if (auto o = edits.find(key); o != edits.end() && (clash(o->second.replaced, e.replaced) || clash(o->second.added, e.added))) return r;
    for (auto& [key, e] : mine) {
        edits[key].replaced.insert(e.replaced.begin(), e.replaced.end());
        edits[key].added.insert(e.added.begin(), e.added.end());
    }
    return r;
}

std::shared_ptr<const kernel::FileOverlay> Build(const std::string& path, const List& mods, Problems& bad, std::vector<bool*>& effects) {
    const Archive a(path);
    if (a.at.empty()) {
        for (auto& m : mods) bad[m->file] = "The game's archive can't be read.";
        return nullptr;
    }
    Entries entries;
    Edits edits;
    for (auto& m : mods) {
        const Result r = Add(a, *m, entries, edits);
        if (!r.problem.empty()) bad[m->file] = r.problem;
        else effects.insert(effects.end(), r.effects.begin(), r.effects.end());
        if (r.problem.empty()) LOGR("mods: \"%s\": %u changes, %u left out", m->name.c_str(), r.used, r.left_out);
    }
    if (edits.empty()) return nullptr;
    // the entries put together and packed, on several threads: a large mod changes many
    std::vector<std::pair<uint32_t, const Edit*>> work;
    for (auto& [key, e] : edits) work.push_back({key, &e});
    std::vector<Bytes> done(work.size());
    std::atomic<size_t> next{0};
    auto run = [&] {
        for (size_t w; (w = next++) < work.size();) {
            const Entry& e = *entries.at(work[w].first);
            const Edit& edit = *work[w].second;
            Bytes out;
            out.reserve(e.data.size() + 4096);
            for (uint32_t i = 0; i < e.starts.size(); i++) {
                if (i + 1 == e.starts.size())
                    for (auto& [k, p] : edit.added) out.insert(out.end(), p.blob->begin(), p.blob->end());
                const auto r = edit.replaced.find(i);
                const uint8_t* from = r == edit.replaced.end() ? e.Record(i) : r->second.blob->data();
                out.insert(out.end(), from, from + 12 + size_t(U32(from)));
            }
            done[w] = Packed(out);
        }
    };
    std::vector<std::thread> more(std::min<size_t>(work.size(), std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u)) - 1);
    for (auto& t : more) t = std::thread(run);
    run();
    for (auto& t : more) t.join();
    auto over = std::make_shared<kernel::FileOverlay>();
    over->size = (a.size + kSector - 1) / kSector * kSector;
    for (size_t w = 0; w < work.size(); w++) {
        if (over->size + done[w].size() > 0xF0000000u) break;
        Bytes place;
        Put32(place, uint32_t(over->size));
        over->pieces[a.at.at(work[w].first).second] = std::move(place);
        const uint64_t at = over->size;
        over->size += done[w].size();
        over->pieces[at] = std::move(done[w]);
    }
    LOGR("mods: %zu entries rebuilt, %.1f MB", work.size(), double(over->size - a.size) / 1048576);
    // the game reads an entry ahead in whole blocks and waits for ever for one that the end of the file cuts short
    over->size += kReadAhead;
    return over;
}

// ---- the folder and the list

struct Known { fs::file_time_type time; uint64_t size; std::shared_ptr<const Mod> mod; };
std::mutex g_lock;
std::map<fs::path, Known> g_known;
List g_list;                      // this game's, by name
uint32_t g_others = 0;
std::chrono::steady_clock::time_point g_looked;
List g_wanted;                    // chosen as the game started
bool g_built = false;
std::shared_ptr<const kernel::FileOverlay> g_over;
std::vector<std::string> g_running;
std::string g_path;               // the archive, as the game opened it
std::map<std::shared_ptr<const Mod>, Result> g_alone;  // each mod by itself
Problems g_problems;              // of the chosen ones, from the last check
std::string g_checked;            // what that check was of

std::vector<std::string> Chosen() {
    std::vector<std::string> out;
    for (size_t s = 0; s <= g_enabled.size();) {
        const size_t e = std::min(g_enabled.find('|', s), g_enabled.size());
        if (e > s) out.push_back(g_enabled.substr(s, e - s));
        s = e + 1;
    }
    return out;
}
bool Has(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

std::vector<fs::path> Folders() {
    std::vector<fs::path> f{app::DataDir() / "mods"};
    if (app::ExeDir() != app::DataDir()) f.push_back(app::ExeDir() / "mods");
    return f;
}

void Look() {  // g_lock held
    g_looked = std::chrono::steady_clock::now();
    g_list.clear();
    g_others = 0;
    std::vector<std::string> seen;
    for (const fs::path& folder : Folders()) {
        std::error_code ec;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            std::string ext = Utf8(it->path().extension());
            for (char& c : ext) c = char(std::tolower(uint8_t(c)));
            std::error_code e2, e3;
            const auto time = it->last_write_time(e2);
            const uint64_t size = it->file_size(e3);
            const std::string name = Utf8(it->path().filename());
            if (ext != ".jtmod" || e2 || e3 || Has(seen, name) || name.find('|') != std::string::npos) continue;
            seen.push_back(name);
            Known& k = g_known[it->path()];
            if (!k.mod || k.time != time || k.size != size) {
                k = {time, size, Load(it->path())};
                LOGR("mods: %s: \"%s\" %s by %s, for %s%s%s", name.c_str(), k.mod->name.c_str(), k.mod->version.c_str(),
                     k.mod->author.c_str(), k.mod->game.empty() ? "?" : k.mod->game.c_str(), k.mod->problem.empty() ? "" : ": ", k.mod->problem.c_str());
            }
            if (!k.mod->game.empty() && k.mod->game != kGame.name) g_others++;
            else g_list.push_back(k.mod);
        }
    }
    std::stable_sort(g_list.begin(), g_list.end(), [](auto& a, auto& b) { return a->name < b->name; });
}

List ChosenMods() {  // g_lock held
    const std::vector<std::string> want = Chosen();
    List out;
    for (auto& m : g_list)
        if (m->problem.empty() && Has(want, m->file)) out.push_back(m);
    return out;
}

// Every mod tried against the game's archive, then the chosen ones together, away from the game's threads: the menu says
// what is wrong with one before the next start.
void Recheck() {  // g_lock held
    static bool busy = false;
    std::string now = g_enabled;
    for (auto& m : g_list) now += "\n" + m->file + std::to_string(reinterpret_cast<uintptr_t>(m.get()));
    if (busy || g_path.empty() || now == g_checked) return;
    g_checked = now;
    List fresh, mods = ChosenMods();
    for (auto& m : g_list)
        if (m->problem.empty() && !g_alone.count(m)) fresh.push_back(m);
    busy = true;
    std::thread([fresh = std::move(fresh), mods = std::move(mods), path = g_path] {
        const Archive a(path);
        for (auto& m : fresh) {
            Entries entries;
            Edits edits;
            Result r = Add(a, *m, entries, edits);
            std::lock_guard<std::mutex> l(g_lock);
            g_alone[m] = std::move(r);
        }
        Problems bad;
        Entries entries;
        Edits edits;
        for (auto& m : mods)
            if (const Result r = Add(a, *m, entries, edits); !r.problem.empty()) bad[m->file] = r.problem;
        std::lock_guard<std::mutex> l(g_lock);
        g_problems = std::move(bad);
        busy = false;
    }).detach();
}

std::shared_ptr<const kernel::FileOverlay> Overlay(const std::string& name) {
    const size_t n = std::strlen(kGame.archive);
    if (name.size() < n || name.compare(name.size() - n, n, kGame.archive) || (name.size() > n && name[name.size() - n - 1] != '\\')) return nullptr;
    std::lock_guard<std::mutex> l(g_lock);
    g_path = name;
    if (!g_built) {
        g_built = true;
        if (g_wanted.empty()) return nullptr;
        const auto t = std::chrono::steady_clock::now();
        Problems bad;
        std::vector<bool*> effects;
        g_over = Build(name, g_wanted, bad, effects);
        for (bool* e : effects) *e = true;
        for (auto& m : g_wanted) {
            auto b = bad.find(m->file);
            if (b == bad.end()) g_running.push_back(m->file);
            LOGR("mods: \"%s\" %s%s", m->name.c_str(), b == bad.end() ? "is on" : "left out: ", b == bad.end() ? "" : b->second.c_str());
        }
        LOGR("mods: ready in %d ms", int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t).count()));
    }
    return g_over;
}
}  // namespace

void Init() {
    std::lock_guard<std::mutex> l(g_lock);
    Look();
    g_wanted = ChosenMods();
    kernel::SetFileOverlay(Overlay);
}

std::vector<Row> Rows() {
    std::lock_guard<std::mutex> l(g_lock);
    if (std::chrono::steady_clock::now() - g_looked > std::chrono::seconds(2)) Look();  // files put in the folder show up
    Recheck();
    const std::vector<std::string> on = Chosen();
    std::vector<Row> out;
    for (auto& m : g_list) {
        Row r{m->file, m->name, m->author, m->version, m->about, m->problem, ""};
        r.on = Has(on, m->file);
        r.running = Has(g_running, m->file);
        if (auto a = g_alone.find(m); a != g_alone.end()) {
            if (r.problem.empty()) r.problem = a->second.problem;
            if (r.problem.empty() && a->second.left_out)
                r.note = "Used in part: " + std::to_string(a->second.left_out) + " of its " + std::to_string(a->second.left_out + a->second.used) +
                         " changes are for the PC version only.";
        }
        r.usable = r.problem.empty();
        if (r.on && r.usable)
            if (auto p = g_problems.find(m->file); p != g_problems.end()) r.problem = p->second;
        out.push_back(std::move(r));
    }
    std::stable_partition(out.begin(), out.end(), [](const Row& r) { return r.usable; });
    return out;
}

void Set(const std::string& file, bool on) {
    std::lock_guard<std::mutex> l(g_lock);
    std::vector<std::string> v = Chosen();
    std::erase(v, file);
    if (on) v.push_back(file);
    g_enabled.clear();
    for (auto& s : v) g_enabled += (g_enabled.empty() ? "" : "|") + s;
    LOGR("mods: %s turned %s (at the next start)", file.c_str(), on ? "on" : "off");
}

fs::path Folder() {
    const fs::path f = Folders().front();
    std::error_code ec;
    fs::create_directories(f, ec);
    return f;
}
}  // namespace mods
