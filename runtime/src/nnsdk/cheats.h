#pragma once
// Atmosphere-style cheat files (the subset of the cheat VM that the Resonance codes use). Present thread only.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <unistd.h>

#include <map>
#include <string>
#include <vector>

namespace cheats {
using Op = std::vector<uint32_t>;
struct Cheat {
    std::string name;
    std::vector<Op> ops;
    bool master = false, on = false;
};

// Length in words of the instruction starting with w; 0 = not supported.
inline int length(uint32_t w) {
    const int type = w >> 28, width = (w >> 24) & 15;
    const int value = width == 8 ? 2 : 1;
    if ((type <= 1 || type == 6 || type == 7 || type == 9) && width != 1 && width != 2 && width != 4 && width != 8) return 0;
    switch (type) {
        case 0: case 1: return 2 + value;
        case 2: case 8: return 1;
        case 3: return (w >> 24 & 1) ? 1 : 2;
        case 5: return 2;
        case 6: return 3;
        case 7: return 2;
        case 9: return (w >> 8 & 15) ? 1 + value : 1;
        case 12: return (w >> 24) == 0xC0 && (w >> 8 & 15) == 4 ? 1 + ((w >> 20 & 15) == 8 ? 2 : 1) : 0;
        default: return 0;
    }
}

inline std::vector<Cheat> load(const std::string& path) {
    std::vector<Cheat> out;
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return out;
    Cheat cur;
    std::vector<uint32_t> words;
    const auto finish = [&] {
        bool real = false, ok = true;
        for (size_t i = 0; i < words.size();) {
            const size_t n = length(words[i]);
            if (!n || i + n > words.size()) { ok = false; break; }
            cur.ops.emplace_back(words.begin() + i, words.begin() + i + n);
            real |= words[i] >> 28 != 2;  // section titles only hold 2000000x
            i += n;
        }
        if (ok && real) out.push_back(cur);
        cur = {}, words.clear();
    };
    char line[256];
    while (fgets(line, sizeof line, f)) {
        std::vector<uint32_t> here;
        bool code = true;
        std::string copy = line;
        for (char* t = strtok(copy.data(), " \t\r\n"); t; t = strtok(nullptr, " \t\r\n")) {
            unsigned v;
            if (strlen(t) != 8 || strspn(t, "0123456789abcdefABCDEF") != 8 || sscanf(t, "%x", &v) != 1) code = false;
            else here.push_back(v);
        }
        if (code) {
            words.insert(words.end(), here.begin(), here.end());
            continue;
        }
        finish();
        for (const char* p = line; *p; p++) {  // the panel font has capitals only
            const unsigned char c = *p;
            if (c >= 32 && c < 127 && !strchr("[]{}", c)) cur.name += static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
        }
        while (!cur.name.empty() && cur.name[0] == ' ') cur.name.erase(0, 1);
        cur.master = cur.name.find("MASTER CODE") != std::string::npos;
    }
    finish();
    fclose(f);
    return out;
}

class Engine {
public:
    std::vector<Cheat> list;  // master codes included; they run while anything else is on

    void toggle(size_t i) {
        list[i].on = !list[i].on;
        // Undo every patch over real code (lowest addresses, the hooks, first); what stays on is applied again
        // next frame. Code written into empty space is left there, in case a thread is still inside it.
        for (const auto& [address, old] : originals_)
            if (old.second) write_main(address, old.first, old.second);
        originals_.clear();
    }
    void tick(uint8_t* base, size_t size, uint64_t buttons) {
        base_ = reinterpret_cast<uint64_t>(base), size_ = size;
        bool any = false;
        for (const Cheat& c : list) any |= c.on;
        if (!any || !base) return;
        pending_.clear();
        for (const Cheat& c : list)
            if (c.on || c.master) run(c, buttons);
        // Highest first: the code in empty space exists before the branch that jumps to it.
        for (auto it = pending_.rbegin(); it != pending_.rend(); ++it) {
            const auto [value, width] = it->second;
            uint64_t old = 0;
            if (!read(it->first, &old, width) || old == value) continue;
            originals_.try_emplace(it->first, old, old ? width : 0);
            write_main(it->first, value, width);
        }
    }

private:
    using Value = std::pair<uint64_t, int>;  // value, width in bytes
    std::map<uint64_t, Value> pending_, originals_;
    uint64_t base_ = 0, reg_[16] = {};
    size_t size_ = 0;

    // Bad pointers must not crash the game: the kernel copies and reports the failure.
    static bool read(uint64_t address, void* out, int n) {
        iovec local{out, static_cast<size_t>(n)}, remote{reinterpret_cast<void*>(address), static_cast<size_t>(n)};
        return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == n;
    }
    static bool write(uint64_t address, uint64_t value, int n) {
        iovec local{&value, static_cast<size_t>(n)}, remote{reinterpret_cast<void*>(address), static_cast<size_t>(n)};
        return process_vm_writev(getpid(), &local, 1, &remote, 1, 0) == n;
    }
    void write_main(uint64_t address, uint64_t value, int n) {
        if (!write(address, value, n)) {  // read-only: program code
            const uint64_t page = sysconf(_SC_PAGESIZE), first = address & ~(page - 1);
            if (mprotect(reinterpret_cast<void*>(first), address + n - first, PROT_READ | PROT_WRITE | PROT_EXEC)) return;
            write(address, value, n);
        }
        __builtin___clear_cache(reinterpret_cast<char*>(address), reinterpret_cast<char*>(address + n));
    }
    static uint64_t cut(uint64_t v, int width) { return width >= 8 ? v : v & ((1ull << 8 * width) - 1); }
    static uint64_t value_at(const Op& o, int i, int width) {
        return width == 8 ? static_cast<uint64_t>(o[i]) << 32 | o[i + 1] : o[i];
    }
    static bool compare(uint64_t a, int c, uint64_t b) {
        return c == 1 ? a > b : c == 2 ? a >= b : c == 3 ? a < b : c == 4 ? a <= b : c == 5 ? a == b : c == 6 && a != b;
    }
    // Index after the end that closes the block opened before i.
    static size_t skip(const Cheat& c, size_t i) {
        for (int depth = 1; i < c.ops.size(); i++) {
            const int type = c.ops[i][0] >> 28;
            if (type == 1 || type == 8 || type == 12) depth++;
            else if (type == 2 && !--depth) return i + 1;
        }
        return i;
    }
    void run(const Cheat& c, uint64_t buttons) {
        memset(reg_, 0, sizeof reg_);
        size_t loop_start = 0;
        uint32_t loops = 0;
        for (size_t i = 0; i < c.ops.size();) {
            const Op& o = c.ops[i++];
            const uint32_t w = o[0];
            const int type = w >> 28, width = (w >> 24) & 15;
            const uint64_t address = o.size() > 1 ? (static_cast<uint64_t>(w & 0xff) << 32 | o[1]) : 0;
            if (type == 0 || type == 1) {
                const bool main = ((w >> 20) & 15) == 0;  // region 0 = main, the only one these codes use
                const uint64_t offset = address + (type == 0 ? reg_[(w >> 16) & 15] : 0);
                const bool inside = main && offset + width <= size_;
                if (type == 0) {
                    if (inside) pending_[base_ + offset] = {value_at(o, 2, width), width};
                } else {
                    uint64_t v = 0;
                    if (!inside || !read(base_ + offset, &v, width) || !compare(v, (w >> 16) & 15, value_at(o, 2, width)))
                        i = skip(c, i);
                }
            } else if (type == 3) {
                if (!((w >> 24) & 1)) loop_start = i, loops = o[1] < 4096 ? o[1] : 4096;
                else if (loops > 1) loops--, i = loop_start;
            } else if (type == 5) {
                uint64_t& r = reg_[(w >> 16) & 15];
                const uint64_t from = ((w >> 12) & 15) ? r + address : base_ + address;
                uint64_t v = 0;
                if (!read(from, &v, width)) return;  // the data is not there (yet): stop this cheat
                r = v;
            } else if (type == 6) {
                uint64_t& r = reg_[(w >> 16) & 15];
                if (r < 0x10000 || !write(r, static_cast<uint64_t>(o[1]) << 32 | o[2], width)) return;
                if ((w >> 12) & 15) r += width;
            } else if (type == 7) {
                uint64_t& r = reg_[(w >> 16) & 15];
                const int op = (w >> 12) & 15;
                const uint64_t v = o[1];
                r = cut(op == 0 ? r + v : op == 1 ? r - v : op == 2 ? r * v : op == 3 ? r << v : r >> v, width);
            } else if (type == 8) {
                const uint64_t mask = w & 0x0fffffff;
                if ((buttons & mask) != mask) i = skip(c, i);
            } else if (type == 9) {
                const int op = (w >> 20) & 15;
                const uint64_t a = reg_[(w >> 12) & 15];
                const uint64_t b = ((w >> 8) & 15) ? value_at(o, 1, width) : reg_[(w >> 4) & 15];
                const uint64_t res = op == 0 ? a + b : op == 1 ? a - b : op == 2 ? a * b : op == 3 ? a << b : op == 4 ? a >> b
                                     : op == 5 ? (a & b) : op == 6 ? (a | b) : op == 7 ? ~a : op == 8 ? (a ^ b) : a;
                reg_[(w >> 16) & 15] = cut(res, width);
            } else if (type == 12) {
                const int size = (w >> 20) & 15;  // C0 keeps its width lower than the other codes
                if (!compare(cut(reg_[(w >> 12) & 15], size), (w >> 16) & 15, value_at(o, 1, size))) i = skip(c, i);
            }
        }
    }
};
}  // namespace cheats
