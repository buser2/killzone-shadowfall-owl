// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.1): frame pacing. The flip pacer (frame_pacer=on|off), the loading screen detector
// (fast_loading=on|off) and the interval statistics of the "Pacing:" lines in game.log.
//
// The flip pacer follows tabnul's flip pacer of the Shadow of the Colossus PC port
// (github.com/AjncSystem/ShadowOfTheColossus-PC, GPL-2.0): a flip is released one average
// production interval after the previous one instead of as soon as it arrives, and never held
// longer than one display refresh. Here it also keeps the frame limit on its own timeline, so a
// late frame is not followed by one right behind it.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <vector>

namespace Gow3Pacing {

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;
using std::chrono::microseconds;

/// A loading screen is up and fast_loading lifted the limits: the present thread takes flips as
/// they come, Reflex does not sleep, frame generation presents only the game's frame.
inline std::atomic<bool> loading_uncapped{false};

/// Flips since a loading screen started, while no 3D scene has been shown since (every flip with
/// fewer draws than LoadingDetector::max_draws: the loading screen, the video after it); 0 once a
/// scene is up and outside loads (menus). The staging pool fills its rings meanwhile, for the
/// first frame of the level (vk_staging_buffer_pool.cpp).
inline std::atomic<std::uint32_t> scene_free_flips{0};

/// Every flip (the staging pool releases at most one big prewarm block per ring and flip).
inline std::atomic<std::uint32_t> flips{0};

/// Present thread only.
class FlipPacer {
public:
    /// When the flip that arrived at `arrival` goes out. `cap` is the frame limit's period (0:
    /// none), `max_hold` the longest the evening-out may delay a flip.
    Clock::time_point ReleaseAt(Clock::time_point arrival, Clock::duration cap,
                                Clock::duration max_hold) const {
        Clock::time_point at = arrival;
        if (average.count() > 0) {
            // A little under the average: following it exactly could settle on a slower rate than
            // the game can do, since the game waits for its flips.
            at = std::max(arrival, std::min(last_release + average * 31 / 32, arrival + max_hold));
        }
        if (cap.count() > 0) {
            at = std::max(at, next_slot);
        }
        return at;
    }

    void Released(Clock::time_point arrival, Clock::time_point now, Clock::duration cap) {
        const auto delta = arrival - last_arrival;
        // The game waits for its flips, so the time the last one was held is inside `delta`:
        // counted as the game's own time, every hold would raise the average and the next hold.
        const auto own = delta - held;
        last_arrival = arrival;
        held = std::max(now - arrival, Clock::duration::zero());
        // A stall (loading, pause menu, the first flip) says nothing about the frame rate.
        if (own > Clock::duration::zero() && delta < milliseconds(100)) {
            average = average.count() > 0 ? average + (own - average) / 8 : own;
        }
        last_release = now;
        if (cap.count() > 0) {
            // On time: the slots stay on their grid (no drift). Late: the grid starts again here.
            next_slot = (now - next_slot < microseconds(1500) ? next_slot : now) + cap;
        }
    }

    void Reset() {
        *this = {};
    }

private:
    Clock::duration average{}, held{};
    Clock::time_point last_arrival{}, last_release{}, next_slot{};
};

/// Killzone has no loading flag the port knows of. A loading screen is seen from outside: the
/// frames have almost no draws (no 3D scene) while the game reads from disk. Fed once per flip.
class LoadingDetector {
public:
    enum class Change { None, Started, Ended };

    std::uint32_t max_draws = 150;       ///< a frame with fewer draws has no 3D scene
    double enter_bytes_per_s = 12e6;     ///< reading this much starts a loading screen
    double stay_bytes_per_s = 3e6;       ///< and this much keeps it going

    bool Active() const {
        return active;
    }

    /// `bytes`: all bytes the game has read from files so far.
    Change Flip(Clock::time_point now, std::uint32_t draws, std::uint64_t bytes) {
        if (bucket_start == Clock::time_point{}) {
            bucket_start = now;
            bucket_bytes = bytes;
        }
        const bool low = draws < max_draws;
        if (low) {
            scene_frames = 0;
            if (low_since == Clock::time_point{}) {
                low_since = now;
                low_bytes = bytes;
                busy_buckets = 0;
            }
        } else {
            ++scene_frames;
        }
        // Disk activity in half-second steps.
        if (const auto span = now - bucket_start; span >= milliseconds(500)) {
            const double rate =
                double(bytes - bucket_bytes) / std::chrono::duration<double>(span).count();
            busy_buckets = rate >= enter_bytes_per_s ? busy_buckets + 1 : 0;
            if (rate >= (active ? stay_bytes_per_s : enter_bytes_per_s)) {
                last_read = now;
            }
            bucket_start = now;
            bucket_bytes = bytes;
        }
        if (!active) {
            // Three scene frames in a row end the low-draw stretch (a stray one does not).
            if (scene_frames >= 3) {
                low_since = {};
            }
            if (low && low_since != Clock::time_point{} && now - low_since >= milliseconds(750) &&
                busy_buckets >= 2) {
                active = true;
                started = low_since;
                start_bytes = low_bytes;
                last_read = now;
                frames = 0;
                return Change::Started;
            }
            return Change::None;
        }
        ++frames;
        const bool scene_back = scene_frames >= 3;
        const bool quiet = now - last_read >= std::chrono::seconds(2);
        if (!scene_back && !quiet) {
            return Change::None;
        }
        active = false;
        // Ended by silence (a "press a button" screen): the loading ended with the last read.
        seconds = std::chrono::duration<double>((scene_back ? now : last_read) - started).count();
        megabytes = double(bytes - start_bytes) / 1e6;
        by_scene = scene_back;
        low_since = {};
        busy_buckets = 0;
        return Change::Ended;
    }

    // Of the last loading screen (valid after Change::Ended).
    double seconds = 0, megabytes = 0;
    bool by_scene = false;
    std::uint32_t frames = 0; ///< flips since it was detected

private:
    bool active = false;
    Clock::time_point bucket_start{}, low_since{}, started{}, last_read{};
    std::uint64_t bucket_bytes = 0, low_bytes = 0, start_bytes = 0;
    std::uint32_t scene_frames = 0, busy_buckets = 0;
};

/// Spread of the intervals between events of one kind; gaps over 200 ms (loading, stalls, a
/// minimized window) are not intervals. Thread-safe.
class Intervals {
public:
    struct Summary {
        std::size_t count = 0;
        double mean = 0, stdev = 0, p99 = 0, max = 0; ///< ms
    };

    void Add(Clock::time_point now) {
        std::scoped_lock lock{mutex};
        const double ms = std::chrono::duration<double, std::milli>(now - last).count();
        if (last != Clock::time_point{} && ms < 200.0 && values.size() < 8192) {
            values.push_back(ms);
        }
        last = now;
    }

    /// The next event starts anew (after a stretch that must not count).
    void Break() {
        std::scoped_lock lock{mutex};
        last = {};
    }

    Summary Take() {
        std::vector<double> taken;
        {
            std::scoped_lock lock{mutex};
            taken.swap(values);
        }
        Summary out;
        out.count = taken.size();
        if (taken.empty()) {
            return out;
        }
        double sum = 0, squares = 0;
        for (const double ms : taken) {
            sum += ms;
            squares += ms * ms;
        }
        out.mean = sum / out.count;
        out.stdev = std::sqrt(std::max(0.0, squares / out.count - out.mean * out.mean));
        std::sort(taken.begin(), taken.end());
        out.p99 = taken[std::min(out.count - 1, out.count * 99 / 100)];
        out.max = taken.back();
        return out;
    }

private:
    std::mutex mutex;
    std::vector<double> values;
    Clock::time_point last{};
};

/// Presents of game frames (generated ones included), filled by the presenter.
inline Intervals presents;

} // namespace Gow3Pacing
