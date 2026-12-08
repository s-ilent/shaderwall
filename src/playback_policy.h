#pragma once
// Portable playback timing. The controller owns wallpaper identities, loading
// and presentation. An attempted switch is not a committed selection.
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <random>
#include <stdexcept>
#include <vector>
#include <utility>

namespace swplayback {
using Clock = std::chrono::steady_clock;
using Duration = std::chrono::milliseconds;
enum class Order { Sequential,
    Shuffle };
class Policy {
    std::vector<Duration> durations;
    std::vector<bool> visited, failed, allowed;
    std::vector<size_t> history;
    std::optional<size_t> previousPosition;
    std::optional<size_t> current, pending;
    Order order;
    std::mt19937 random;
    Clock::duration remaining{};
    std::optional<Clock::time_point> last;
    bool wasEligible = false, manual = false, backwards = false;
    bool republish = false;

    bool valid(size_t index) const { return index < durations.size(); }
    bool candidate(size_t i) const { return i != current && allowed[i] && !failed[i]; }
    bool has_candidate() const {
        for (size_t i = 0; i < durations.size(); ++i)
            if (candidate(i)) return true;
        return false;
    }
    bool active_allowed() const { return current && allowed[*current]; }
    void account(Clock::time_point now, bool eligible) {
        // Do not charge across eligibility changes or while a switch is in
        // flight. The host must report system suspend/resume as ineligible.
        if (last && now >= *last && eligible && wasEligible && !pending && active_allowed())
            remaining -= std::min(remaining, now - *last);
        last = now;
        wasEligible = eligible;
    }
    std::optional<size_t> choose() {
        if (!has_candidate()) return {};
        if (order == Order::Sequential) {
            for (size_t offset = 0; offset < durations.size(); ++offset) {
                const auto index = current ? (*current + 1 + offset) % durations.size() : offset;
                if (candidate(index)) return index;
            }
            return {};
        }
        std::vector<size_t> candidates;
        auto collect = [&] {
            for (size_t i = 0; i < durations.size(); ++i)
                if (candidate(i) && !visited[i]) candidates.push_back(i);
        };
        collect();
        if (candidates.empty()) {
            std::fill(visited.begin(), visited.end(), false);
            collect();
        }
        if (candidates.empty()) return {};
        return candidates[std::uniform_int_distribution<size_t>(0, candidates.size() - 1)(random)];
    }

  public:
    // One policy per output; the caller replaces it when the list changes and
    // may supply the index of the already presented item in the new list.
    Policy(std::vector<Duration> items, Order mode, unsigned seed, std::optional<size_t> active = {})
        : durations(std::move(items)), visited(durations.size()), failed(durations.size()), allowed(durations.size(), true), current(active), order(mode), random(seed) {
        if (durations.size() > 128 || (order != Order::Sequential && order != Order::Shuffle)) throw std::invalid_argument("Invalid playback configuration");
        for (auto d : durations)
            if (d <= Duration::zero() || d > std::chrono::hours(24)) throw std::invalid_argument("Playback duration must be positive and at most 24 hours");
        if (current) {
            if (!valid(*current)) throw std::invalid_argument("Invalid active playback index");
            remaining = durations[*current];
            visited[*current] = true;
        }
    }
    // Remap only unchanged occurrences. Duration edits preserve elapsed eligible
    // time, rather than resetting the timer or charging suspended time.
    Policy remapped(std::vector<Duration> items, Order mode,
        const std::vector<std::optional<size_t>>& mapping, Clock::time_point now) const {
        if (pending || mapping.size() != durations.size()) throw std::logic_error("Cannot remap pending playback");
        auto old = *this;
        old.account(now, old.wasEligible);
        std::vector<bool> used(items.size());
        for (auto i : mapping) {
            if (!i) continue;
            if (*i >= items.size() || used[*i]) throw std::invalid_argument("Invalid playback remap");
            used[*i] = true;
        }
        const auto active = current ? mapping[*current] : std::nullopt;
        Policy next(std::move(items), mode, 0, active);
        next.random = old.random;
        for (size_t i = 0; i < mapping.size(); ++i) {
            if (!mapping[i]) continue;
            next.failed[*mapping[i]] = failed[i];
            next.allowed[*mapping[i]] = allowed[i];
            if (mode == order) next.visited[*mapping[i]] = visited[i];
        }
        for (auto i : history)
            if (mapping[i]) next.history.push_back(*mapping[i]);
        if (active) {
            const auto elapsed = std::chrono::duration_cast<Clock::duration>(durations[*current]) - old.remaining;
            const auto length = std::chrono::duration_cast<Clock::duration>(next.durations[*active]);
            next.remaining = length - std::min(length, elapsed);
            next.visited[*active] = true;
        }
        next.last = now;
        next.wasEligible = old.wasEligible;
        next.republish = active.has_value() && old.republish;
        return next;
    }
    std::optional<size_t> active() const { return current; }
    std::optional<size_t> requested() const { return pending; }
    // True once when an occurrence was restarted because its appearance changed.
    // The host republishes that occurrence; the ordinary chooser is not consulted,
    // because an appearance edit is not a request to pick a different entry.
    bool take_republish() {
        const bool due = republish;
        republish = false;
        return due;
    }
    // Restart the active occurrence after its appearance changed without changing
    // which occurrence is active. The deadline is due immediately: the host still
    // has to publish the new appearance, and the fresh interval starts when that
    // publication succeeds.
    void restart(size_t index, Clock::time_point now) {
        if (!valid(index)) throw std::out_of_range("Invalid playback index");
        if (pending) throw std::logic_error("Cannot restart pending playback");
        current = index;
        remaining = Clock::duration::zero();
        visited[index] = true;
        last = now;
        wasEligible = false;
        manual = false;
        backwards = false;
        republish = true;
    }
    // Includes explicit retry after all candidates failed. No automatic retry
    // loop: the controller may call this on a relevant source/profile change.
    void retry() { std::fill(failed.begin(), failed.end(), false); }
    void retry(size_t index) {
        if (!valid(index)) throw std::out_of_range("Invalid playback index");
        failed[index] = false;
    }
    // A republished appearance that could not be shown quarantines the occurrence,
    // exactly as a rejected switch would. The host keeps the last good output.
    void fail_active(Clock::time_point now) {
        if (current) failed[*current] = true;
        last = now;
        wasEligible = false;
        republish = false;
        remaining = Clock::duration::zero();
    }
    // A restarted occurrence published successfully: the fresh interval starts now.
    // There is no chooser request to satisfy, so this is not complete().
    void republished(Clock::time_point now) {
        republish = false;
        // Set the start point and the full interval together. Leaving remaining at
        // zero and relying on the next observe would charge the publication gap
        // against the new appearance.
        last = now;
        wasEligible = true;
        remaining = current ? durations[*current] : Clock::duration::zero();
    }
    void set_allowed(const std::vector<bool>& mask, Clock::time_point now) {
        if (mask.size() != durations.size() || pending) throw std::logic_error("Invalid or pending eligibility update");
        account(now, wasEligible);
        allowed = mask;
    }
    bool can_next() const {
        if (pending) return false;
        for (size_t i = 0; i < durations.size(); ++i)
            if (i != current && allowed[i]) return true;
        return false;
    }
    bool can_previous() const {
        return !pending && std::any_of(history.begin(), history.end(), [&](size_t i) { return candidate(i); });
    }
    void next() {
        if (!pending) {
            if (!has_candidate())
                for (size_t i = 0; i < durations.size(); ++i)
                    if (allowed[i]) failed[i] = false;
            manual = true;
            backwards = false;
        }
    }
    void previous() {
        if (!pending) {
            manual = true;
            backwards = true;
        }
    }
    void observe(Clock::time_point now, bool eligible) { account(now, eligible); }
    std::optional<size_t> poll(Clock::time_point now, bool eligible, bool manualOnly = false) {
        account(now, eligible && !manualOnly);
        if (!eligible || pending || (manualOnly && !manual) || (!manual && active_allowed() && remaining > Clock::duration::zero())) return {};
        if (manual && backwards) {
            manual = false;
            backwards = false;
            for (size_t i = history.size(); i > 0; --i) {
                auto candidate = history[i - 1];
                if (this->candidate(candidate)) {
                    previousPosition = i - 1;
                    pending = candidate;
                    return pending;
                }
            }
            // No previous item: do not silently turn Previous into Next.
            return {};
        }
        // The manual intent survives a rejected candidate. Clearing it here made a
        // Next press die with the first quarantine while automatic cycling was
        // paused, so the user had to press again for every rejected entry. It is
        // cleared by complete() once something publishes, and by cancel().
        pending = choose();
        return pending;
    }
    // Report success only after the controller has published the new content.
    // A failure quarantines that candidate until explicit retry or replacement.
    void complete(size_t index, bool success, Clock::time_point now) {
        if (!pending || *pending != index) throw std::logic_error("Unexpected playback completion");
        pending.reset();
        last = now;
        if (success) {
            republish = false;
            if (previousPosition)
                history.resize(*previousPosition);
            else if (current && *current != index) {
                if (history.size() == 128) history.erase(history.begin());
                history.push_back(*current);
            }
            current = index;
            visited[index] = true;
            remaining = durations[index];
            // A published candidate satisfies the manual request.
            manual = false;
            backwards = false;
        } else {
            failed[index] = true;
            // A manually requested switch should also try other candidates.
            if (!previousPosition) remaining = Clock::duration::zero();
        }
        previousPosition.reset();
    }
    // A cancelled request is neither a publication nor a failed asset. A cancel
    // ends the manual request: the host cancelled it deliberately (a drained
    // switch, a suspension), which is not a cue to try the next entry.
    void cancel(Clock::time_point now) {
        if (!pending) throw std::logic_error("No pending playback request");
        pending.reset();
        previousPosition.reset();
        manual = false;
        backwards = false;
        last = now;
        wasEligible = false;
    }
    // No deadline when paused, switching, or with no eligible alternative.
    // Use the existing controller wait rather than a new polling thread.
    std::optional<Clock::time_point> deadline() const {
        if (!wasEligible || !last || pending) return {};
        if (manual && backwards) return *last;
        if (!has_candidate()) return {};
        return *last + (manual || !active_allowed() ? Clock::duration::zero() : remaining);
    }
};
}
