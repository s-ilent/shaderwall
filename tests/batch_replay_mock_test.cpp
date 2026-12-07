// Compile the actual production member implementation against tiny API doubles.
#include <array>
#include <cassert>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <iostream>
using UINT = unsigned;
struct ID3D12CommandList {};
struct List {
    ID3D12CommandList value;
    ID3D12CommandList* Get() { return &value; }
};
struct Resource {
    int value;
    int* Get() { return &value; }
    int const* Get() const { return &value; }
};
struct Queue {
    unsigned calls = 0, width = 0;
    void ExecuteCommandLists(UINT n, ID3D12CommandList* const* p) {
        assert(n > 1 && p[0] != p[1]);
        ++calls;
        width = n;
    }
};
struct Owner {
    Queue storage;
    Queue* queue = &storage;
    bool poisoned = false, fail = false;
    uint64_t next = 1, done = 0;
    uint64_t signal() {
        if (fail) throw std::runtime_error("signal");
        return next++;
    }
    uint64_t completed() const { return done; }
};
struct Frame {
    uint64_t last = 0;
    bool executable = true, recording = false, dead = false;
    List list;
};
struct Constants {
    uint32_t frame = 0;
};
struct Profile {
    bool on = true;
    unsigned hits = 0;
    double execHitUs = 0, signalHitUs = 0;
    static uint64_t now() {
        static uint64_t t = 0;
        return t += 1000;
    }
};
struct Timing {
    bool valid = true, occupied = false;
    unsigned n = 0;
    uint64_t fence = 0;
    bool available(UINT) const { return !occupied; }
    void submitted(int, uint64_t f, uint32_t, int) {
        occupied = true;
        ++n;
        fence = f;
    }
};
struct ReplayKey {
    const void* pipeline;
    const void* lut;
    const void* timing;
    const void* target;
};
struct Policy {
    bool good = true;
    bool matches(ReplayKey) const { return good; }
};
bool replay_ready(uint64_t c, uint64_t f, bool rec, bool dead) { return c != UINT64_MAX && c >= f && !rec && !dead; }
struct Lut {
    bool baked = true;
};
struct Offscreen {
    bool sampleOnly = false;
    Resource texture;
};
struct Swap {
    int Present(int, int) { return 0; }
};
struct Chain {
    std::array<Resource, 2> buffers;
    Swap s;
    Swap* swap = &s;
};
struct Cadence {
    unsigned count = 0;
    void presented_ok() { ++count; }
};
constexpr int S_OK = 0;
void check(int hr, const char*) {
    if (hr) throw std::runtime_error("present");
}
namespace swbench {
bool active = false;
}
struct SingleRenderer {
    std::shared_ptr<Owner> shared;
    Owner& gpu;
    bool replayEnabled = true, unread = false, submittedWork = false;
    std::unique_ptr<int> graph, pipeline = std::make_unique<int>(0);
    std::unique_ptr<Lut> lut;
    std::unique_ptr<Timing> timing = std::make_unique<Timing>();
    std::unique_ptr<Offscreen> offscreen = std::make_unique<Offscreen>();
    std::unique_ptr<Chain> chain;
    std::array<std::unique_ptr<Frame>, 2> frames{std::make_unique<Frame>(), std::make_unique<Frame>()};
    struct Cache {
        Policy policy;
    };
    std::array<Cache, 2> recorded;
    UINT frame_index() const { return 0; }
    unsigned updates = 0;
    uint64_t last = 0, replayHits = 0;
    Profile profile;
    Cadence cadence;
    explicit SingleRenderer(std::shared_ptr<Owner> o) : shared(o), gpu(*o) {}
    void update_native_constants(UINT, const Constants&) { ++updates; }
#include "d3d12_batch_replay.inl"
};
int main() {
    auto owner = std::make_shared<Owner>();
    SingleRenderer a(owner), b(owner), other(std::make_shared<Owner>());
    using Item = SingleRenderer::BatchItem;
    std::array<Item, 2> items{{{&a, {1}, 0}, {&b, {2}, 0}}};
    auto rejects = [&](auto candidate) {bool rejected=false;try{SingleRenderer::submit_batch(candidate,2);}catch(const std::exception&){rejected=true;}assert(rejected); };
    auto bad = items;
    bad[1].renderer = &a;
    rejects(bad);
    bad[1].renderer = &other;
    rejects(bad);
    b.frames[0]->last = 3;
    rejects(items);
    b.frames[0]->last = 0;
    assert(owner->storage.calls == 0 && a.updates == 0 && b.updates == 0);
    auto cost = SingleRenderer::submit_batch(items, 2);
    assert(cost.executeUs == 1 && cost.signalUs == 1);
    assert(owner->storage.calls == 1 && owner->storage.width == 2 && a.last == 1 && b.last == 1 && a.frames[0]->last == b.frames[0]->last);
    assert(a.profile.execHitUs == .5 && b.profile.signalHitUs == .5 && a.replayHits == 1 && b.replayHits == 1 && a.timing->n == 1 && b.timing->n == 1);
    assert(a.cadence.count == 0 && b.cadence.count == 0);
    a.present_batch_item();
    b.present_batch_item();
    assert(a.unread && b.unread && a.cadence.count == 1 && b.cadence.count == 1);
    owner->done = 1;
    a.unread = b.unread = false;
    rejects(items);
    a.timing->occupied = b.timing->occupied = false;
    owner->fail = true;
    rejects(items);
    assert(owner->storage.calls == 2 && owner->poisoned && a.frames[0]->dead && b.frames[0]->dead && a.replayHits == 1 && b.replayHits == 1);
    assert(!a.batch_candidate(0) && !b.batch_candidate(0));
    std::cout << "PASS: actual batch member implementation with API doubles; preflight, fences, timestamps, signal failure\n";
}
