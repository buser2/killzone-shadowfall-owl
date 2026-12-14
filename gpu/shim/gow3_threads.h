// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: helper thread sizing. Counts follow the hardware threads this process may run on
// (the affinity mask, so `taskset` can emulate a Steam Deck), and speculative helpers run as
// SCHED_IDLE: they use cores the game leaves idle and never take time from its threads.

#pragma once

#include <algorithm>
#include <thread>
#ifdef _WIN32
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <vector>
#include <windows.h>
#else
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace Gow3Threads {
#ifdef _WIN32
/// Hardware threads available to the process (its affinity mask).
inline unsigned Available() {
    DWORD_PTR process = 0, system = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) && process) {
        return std::max(1, std::popcount(static_cast<unsigned long long>(process)));
    }
    return std::max(1u, std::thread::hardware_concurrency());
}

/// The calling thread only runs when cores are otherwise idle (lowest Windows priority).
inline void MakeBackground() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_IDLE);
}

/// OWL: one core as Windows' CPU sets describe it: its efficiency class (higher = faster cores on
/// Intel hybrid CPUs, all equal elsewhere) and its CPU set ids (two with SMT).
struct CoreInfo {
    unsigned key;
    unsigned efficiency;
    std::vector<ULONG> ids;
};

/// OWL: picks the hot cores for PinHot. Only the fastest cores count (P-cores on Intel hybrid
/// CPUs; before this, a 14900K's E-cores without SMT turned pinning off, and the "last cores" picked
/// would have been E-cores): it needs 6 of them with SMT. The last `slots` of them become the hot
/// ones; `rest` gets the other fast cores, plus the slower ones when `use_slow` (default; GOW3_PIN_ECORES=0
/// keeps the game off them). Returns false and a reason when pinning doesn't apply.
inline bool ChooseHotCores(const std::vector<CoreInfo>& cores, unsigned slots, bool use_slow,
                           std::vector<std::vector<ULONG>>& hot, std::vector<ULONG>& rest, char* why,
                           size_t why_size) {
    unsigned top = 0;
    for (const auto& core : cores) {
        top = std::max(top, core.efficiency);
    }
    std::vector<const CoreInfo*> fast;
    unsigned fast_logical = 0, slow = 0;
    for (const auto& core : cores) {
        if (core.efficiency == top) {
            fast.push_back(&core);
            fast_logical += unsigned(core.ids.size());
        } else {
            ++slow;
        }
    }
    if (fast.size() < 6 || fast_logical < fast.size() * 2) {
        std::snprintf(why, why_size, "needs SMT and 6 %scores (%u cores, %u threads)", slow ? "performance " : "",
                      unsigned(fast.size()), fast_logical);
        return false;
    }
    hot.assign(slots, {});
    rest.clear();
    const unsigned first_hot = unsigned(fast.size()) - slots;
    for (unsigned i = 0; i < fast.size(); ++i) {
        if (i >= first_hot) {
            hot[i - first_hot] = fast[i]->ids;
        } else {
            rest.insert(rest.end(), fast[i]->ids.begin(), fast[i]->ids.end());
        }
    }
    if (use_slow) {
        for (const auto& core : cores) {
            if (core.efficiency != top) {
                rest.insert(rest.end(), core.ids.begin(), core.ids.end());
            }
        }
    }
    std::snprintf(why, why_size, "GPU threads on %u %scores of their own, the rest on %u of %u%s", slots,
                  slow ? "performance " : "", first_hot, unsigned(fast.size()),
                  !slow ? "" : use_slow ? " plus the efficiency cores" : " (efficiency cores left out)");
    return true;
}

/// gow3: GOW3_PIN (OWL: default on, 0 = off): the GPU pipeline's three busy threads (command processor, draw recorder,
/// Vulkan recorder: slots 0..2) each get a physical core of their own, and every other thread of
/// the process stays off those cores (Windows CPU sets). They spin while waiting for each other,
/// and anything sharing a core's second hardware thread slowed them: restricting the whole
/// process to one thread per core gave +7% draws per second in Killzone (5800X3D).
/// Needs SMT and at least 6 cores; otherwise nothing changes.
inline void PinHot(unsigned slot) {
    struct CpuSet { // SYSTEM_CPU_SET_INFORMATION (own copy: older SDK headers lack it)
        DWORD size, type, id;
        WORD group;
        BYTE logical_index, core_index, llc_index, numa_index, efficiency, flags;
        DWORD reserved;
        DWORD64 tag;
    };
    using GetInfo = BOOL(WINAPI*)(void*, ULONG, ULONG*, HANDLE, ULONG);
    using SetDefault = BOOL(WINAPI*)(HANDLE, const ULONG*, ULONG);
    using SetThread = BOOL(WINAPI*)(HANDLE, const ULONG*, ULONG);
    static constexpr unsigned Slots = 3;
    static std::vector<ULONG> hot[Slots];
    static SetThread set_thread = nullptr;
    static std::once_flag once;
    std::call_once(once, [] {
        // OWL: on by default (5800X3D, 4K DLSS: +3-4% on top of the step 13 changes);
        // GOW3_PIN=0 turns it off.
        const char* env = std::getenv("GOW3_PIN");
        if (env && env[0] == '0') {
            return;
        }
        const HMODULE kernel = GetModuleHandleA("kernel32.dll");
        const auto get_info = reinterpret_cast<GetInfo>(
            reinterpret_cast<void*>(GetProcAddress(kernel, "GetSystemCpuSetInformation")));
        const auto set_default = reinterpret_cast<SetDefault>(
            reinterpret_cast<void*>(GetProcAddress(kernel, "SetProcessDefaultCpuSets")));
        const auto thread_sets = reinterpret_cast<SetThread>(
            reinterpret_cast<void*>(GetProcAddress(kernel, "SetThreadSelectedCpuSets")));
        if (!get_info || !set_default || !thread_sets) {
            return;
        }
        ULONG bytes = 0;
        get_info(nullptr, 0, &bytes, GetCurrentProcess(), 0);
        std::vector<unsigned char> buffer(bytes);
        if (!bytes || !get_info(buffer.data(), bytes, &bytes, GetCurrentProcess(), 0)) {
            return;
        }
        std::map<unsigned, CoreInfo> by_core; // (group, core) -> its CPU sets
        for (ULONG at = 0; at + sizeof(CpuSet) <= bytes;) {
            const auto* set = reinterpret_cast<const CpuSet*>(buffer.data() + at);
            if (set->size < sizeof(CpuSet)) {
                break;
            }
            if (set->type == 0) {
                const unsigned key = (unsigned(set->group) << 8) | set->core_index;
                auto& core = by_core[key];
                core.key = key;
                core.efficiency = set->efficiency;
                core.ids.push_back(set->id);
            }
            at += set->size;
        }
        std::vector<CoreInfo> cores;
        for (auto& [key, core] : by_core) {
            cores.push_back(std::move(core));
        }
        const char* slow_env = std::getenv("GOW3_PIN_ECORES");
        std::vector<std::vector<ULONG>> chosen;
        std::vector<ULONG> rest;
        char why[160];
        if (!ChooseHotCores(cores, Slots, !(slow_env && slow_env[0] == '0'), chosen, rest, why, sizeof(why))) {
            std::printf("Threads: GOW3_PIN %s\n", why);
            return;
        }
        for (unsigned i = 0; i < Slots; ++i) {
            hot[i] = chosen[i];
        }
        if (!set_default(GetCurrentProcess(), rest.data(), ULONG(rest.size()))) {
            for (auto& ids : hot) {
                ids.clear();
            }
            return;
        }
        set_thread = thread_sets;
        std::printf("Threads: %s (GOW3_PIN)\n", why);
    });
    if (set_thread && slot < Slots && !hot[slot].empty()) {
        set_thread(GetCurrentThread(), hot[slot].data(), ULONG(hot[slot].size()));
    }
}
#else

inline void PinHot(unsigned) {}


/// Hardware threads available to the process.
inline unsigned Available() {
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        return std::max(1, CPU_COUNT(&set));
    }
    return std::max(1u, std::thread::hardware_concurrency());
}

/// The calling thread only runs on otherwise idle cores (falls back to the lowest nice level).
inline void MakeBackground() {
    sched_param param{};
    if (sched_setscheduler(0, SCHED_IDLE, &param) != 0) {
        setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 19);
    }
}
#endif

} // namespace Gow3Threads
