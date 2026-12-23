// SPDX-License-Identifier: GPL-2.0-or-later
// arena_slab.h: how EnsureResident carves arena blocks from slabs. No game or Vulkan device.
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#include "video_core/buffer_cache/arena_slab.h"

using namespace VideoCore::ArenaSlab;
/* No assert() here: on Windows a failed one can raise a modal dialog. */
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)

// Every block of every range is bound exactly once, pieces are in range order, no slot holds
// more than it has, and pieces of one slot never overlap.
static void Validate(const std::vector<Range>& ranges, u64 current_free, u64 slab, const Plan& p) {
    std::vector<u64> used(p.allocations.size() + 1, 0);
    size_t piece = 0;
    for (const Range& r : ranges) {
        u64 at = r.start;
        while (at < r.end) {
            CHECK(piece < p.pieces.size());
            const Piece& x = p.pieces[piece++];
            CHECK(x.start == at && x.end > x.start && x.end <= r.end);
            CHECK(x.offset == used[x.slot]); // each slot is filled front to back, no gaps
            used[x.slot] += x.end - x.start;
            at = x.end;
        }
    }
    CHECK(piece == p.pieces.size());
    CHECK(used[0] == p.used_from_current);
    CHECK(used[0] <= (slab ? current_free : 0));
    for (size_t k = 0; k < p.allocations.size(); ++k) {
        CHECK(used[k + 1] <= p.allocations[k]);
        CHECK(used[k + 1] > 0);
        if (slab) {
            CHECK(p.allocations[k] >= slab);
        }
    }
    const u64 last_free = p.allocations.empty() ? (slab ? current_free : 0) - used[0]
                                                : p.allocations.back() - used.back();
    CHECK(p.free_after == (slab ? last_free : 0));
    // Only the last allocation may have room left: earlier ones were filled before a new one.
    for (size_t k = 0; k + 1 < p.allocations.size(); ++k) {
        CHECK(used[k + 1] == p.allocations[k]);
    }
}

int main() {
    // Slabs off: one exact allocation per call, one piece per range, offsets back to back (as
    // EnsureResident did before slabs).
    {
        const std::vector<Range> r = {{10, 14}, {20, 21}, {30, 40}};
        const Plan p = Carve(r, 99, 0);
        CHECK(p.allocations.size() == 1 && p.allocations[0] == 15);
        CHECK(p.pieces.size() == 3);
        CHECK(p.pieces[0].slot == 1 && p.pieces[0].offset == 0);
        CHECK(p.pieces[1].slot == 1 && p.pieces[1].offset == 4);
        CHECK(p.pieces[2].slot == 1 && p.pieces[2].offset == 5);
        CHECK(p.used_from_current == 0 && p.free_after == 0);
        Validate(r, 99, 0, p);
    }
    // Small requests come out of the current slab without an allocation.
    {
        const std::vector<Range> r = {{0, 3}, {8, 9}};
        const Plan p = Carve(r, 256, 256);
        CHECK(p.allocations.empty());
        CHECK(p.used_from_current == 4 && p.free_after == 252);
        Validate(r, 256, 256, p);
    }
    // The tail of the slab first, then a new slab for the rest (a range split across both).
    {
        const std::vector<Range> r = {{100, 110}};
        const Plan p = Carve(r, 4, 256);
        CHECK(p.allocations.size() == 1 && p.allocations[0] == 256);
        CHECK(p.pieces.size() == 2);
        CHECK(p.pieces[0].slot == 0 && p.pieces[0].start == 100 && p.pieces[0].end == 104);
        CHECK(p.pieces[1].slot == 1 && p.pieces[1].start == 104 && p.pieces[1].offset == 0);
        CHECK(p.free_after == 250);
        Validate(r, 4, 256, p);
    }
    // A request of a slab or more: exactly what is missing, no tail left over.
    {
        const std::vector<Range> r = {{0, 1000}};
        const Plan p = Carve(r, 0, 256);
        CHECK(p.allocations.size() == 1 && p.allocations[0] == 1000);
        CHECK(p.free_after == 0);
        Validate(r, 0, 256, p);
    }
    // No current slab: one slab for a small request.
    {
        const std::vector<Range> r = {{5, 6}};
        const Plan p = Carve(r, 0, 256);
        CHECK(p.allocations.size() == 1 && p.allocations[0] == 256 && p.free_after == 255);
        Validate(r, 0, 256, p);
    }
    // Random requests, a session of calls: the state carried from call to call as
    // EnsureResident carries it, no block bound twice within its memory, and the waste (unused
    // slab tails) never above one slab per new allocation that left room.
    {
        std::mt19937_64 rng(131);
        for (const u64 slab : {u64{0}, u64{1}, u64{16}, u64{256}}) {
            u64 current_free = 0, total = 0, allocated = 0;
            for (int call = 0; call < 20000; ++call) {
                std::vector<Range> r;
                u64 at = rng() % 1000;
                const int n = 1 + int(rng() % 4);
                for (int i = 0; i < n; ++i) {
                    const u64 len = 1 + (rng() % 8 == 0 ? rng() % 600 : rng() % 12);
                    r.push_back({at, at + len});
                    at += len + 1 + rng() % 5;
                    total += len;
                }
                const Plan p = Carve(r, current_free, slab);
                Validate(r, current_free, slab, p);
                for (const u64 a : p.allocations) {
                    allocated += a;
                }
                current_free = p.free_after;
            }
            CHECK(allocated - total == current_free); // all waste is the current tail
            CHECK(current_free < (slab ? slab : 1));
        }
    }
    std::printf("arena slab: ok\n");
    return 0;
}
