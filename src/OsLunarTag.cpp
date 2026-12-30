#include <charconv>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <link.h>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

#include <pl/Mod.hpp>
#include <pl/memory/Hook.hpp>

namespace {

// UTF-8 encoding of U+E900 (mapped to the Lunar icon in font/glyph_E9.png)
constexpr const char* kLunarPrefix = "\xEE\xA4\x80 ";
constexpr const char* kTargetIgn = "NxIoxq";
constexpr const char* kLogFile = "/sdcard/Download/os_lunar_tag_native.log";

// Verified signatures from bt_ref/src/sdk/memory/Signatures.cpp
constexpr std::string_view kSigActorGetNameTag =
    "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? 91 "
    "55 D0 3B D5 F3 03 08 AA F4 03 00 AA ? ? ? F9 "
    "? ? ? F8 E8 03 00 91 ? ? ? ? E0 03 00 91 ? ? ? ?";

constexpr std::string_view kSigThirdPersonPatch =
    "? ? ? B2 ? ? ? A9 ? ? ? F9 7F 03 1A EB "
    "? ? ? 54 ? ? ? F9 ? ? ? F9 E0 03 1B AA";
constexpr std::size_t kThirdPersonPatchOffset = 16;

struct SigByte {
    std::uint8_t value = 0;
    bool any = true;
};

std::vector<SigByte> compileSig(std::string_view sig) {
    std::vector<SigByte> out;
    while (!sig.empty()) {
        const auto sp = sig.find(' ');
        const auto tok = sig.substr(0, sp);
        if (tok == "?" || tok == "??") {
            out.push_back({0, true});
        } else {
            unsigned v = 0;
            const auto r = std::from_chars(tok.data(), tok.data() + tok.size(), v, 16);
            if (r.ec != std::errc{} || r.ptr != tok.data() + tok.size() || v > 0xFF) {
                return {};
            }
            out.push_back({static_cast<std::uint8_t>(v), false});
        }
        if (sp == std::string_view::npos) break;
        sig.remove_prefix(sp + 1);
    }
    return out;
}

struct ScanState {
    std::vector<SigByte> sig;
    std::uintptr_t address = 0;
    std::size_t count = 0;
};

int onPhdr(dl_phdr_info* info, std::size_t, void* user) {
    auto& st = *static_cast<ScanState*>(user);
    const std::string_view full = info->dlpi_name ? info->dlpi_name : "";
    const auto slash = full.find_last_of('/');
    const auto name = (slash == std::string_view::npos) ? full : full.substr(slash + 1);
    if (name != "libminecraftpe.so") return 0;

    for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i) {
        const auto& seg = info->dlpi_phdr[i];
        if (seg.p_type != PT_LOAD || (seg.p_flags & (PF_R | PF_X)) != (PF_R | PF_X)) {
            continue;
        }
        const auto* base = reinterpret_cast<const std::uint8_t*>(info->dlpi_addr + seg.p_vaddr);
        const std::size_t len = seg.p_filesz;
        const std::size_t n = st.sig.size();
        if (n == 0 || n > len) continue;

        for (std::size_t off = 0; off + n <= len; off += 4) {
            bool matched = true;
            for (std::size_t j = 0; j < n; ++j) {
                if (!st.sig[j].any && base[off + j] != st.sig[j].value) {
                    matched = false;
                    break;
                }
            }
            if (matched) {
                st.address = reinterpret_cast<std::uintptr_t>(base + off);
                ++st.count;
            }
        }
    }
    return 1;
}

bool patchArm64Nop(std::uintptr_t addr) {
    const long page = sysconf(_SC_PAGESIZE);
    if (page <= 0) return false;
    const std::uintptr_t aligned = addr & ~(static_cast<std::uintptr_t>(page) - 1);
    if (mprotect(reinterpret_cast<void*>(aligned), static_cast<std::size_t>(page),
                 PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        return false;
    }
    constexpr std::uint32_t kNop = 0xD503201F;
    std::memcpy(reinterpret_cast<void*>(addr), &kNop, sizeof(kNop));
    __builtin___clear_cache(reinterpret_cast<char*>(addr),
                            reinterpret_cast<char*>(addr + sizeof(kNop)));
    return true;
}

using ActorGetNameTagFn = std::string (*)(void*);
ActorGetNameTagFn gOrigGetNameTag = nullptr;

std::string detourGetNameTag(void* self) {
    std::string tag = gOrigGetNameTag(self);
    if (tag.find(kTargetIgn) != std::string::npos &&
        tag.rfind(kLunarPrefix, 0) != 0) {
        return std::string(kLunarPrefix) + tag;
    }
    return tag;
}

} // namespace

class OsLunarTagMod {
public:
    static OsLunarTagMod& instance() {
        static OsLunarTagMod mod;
        return mod;
    }

    OsLunarTagMod() : mSelf(*ll::mod::NativeMod::current()) {}
    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }

    bool load() { return true; }

    bool enable() {
        std::ofstream log(kLogFile, std::ios::trunc);

        ScanState nameScan{compileSig(kSigActorGetNameTag)};
        dl_iterate_phdr(onPhdr, &nameScan);
        int hookStatus = -1;
        if (nameScan.count == 1 && nameScan.address != 0) {
            hookStatus = pl::memory::hook(
                reinterpret_cast<void*>(nameScan.address),
                reinterpret_cast<void*>(&detourGetNameTag),
                reinterpret_cast<void**>(&gOrigGetNameTag),
                pl::memory::HookPriority::Normal
            );
        }
        log << "ActorGetNameTag hits=" << nameScan.count
            << " addr=0x" << std::hex << nameScan.address << std::dec
            << " hook=" << hookStatus << "\n";

        ScanState tpScan{compileSig(kSigThirdPersonPatch)};
        dl_iterate_phdr(onPhdr, &tpScan);
        const std::uintptr_t patchAddr =
            (tpScan.count == 1 && tpScan.address != 0) ? (tpScan.address + kThirdPersonPatchOffset) : 0;
        const bool nopOk = patchAddr != 0 ? patchArm64Nop(patchAddr) : false;
        log << "NameTagThirdPersonPatch hits=" << tpScan.count
            << " addr=0x" << std::hex << patchAddr << std::dec
            << " nop=" << (nopOk ? 1 : 0) << "\n";

        return true;
    }

    bool disable() { return true; }
    bool unload() { return true; }

private:
    ll::mod::NativeMod& mSelf;
};

PL_REGISTER_MOD(OsLunarTagMod, OsLunarTagMod::instance())
