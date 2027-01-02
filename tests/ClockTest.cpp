#include "Clock.h"
#include "PlaybackJump.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace syncthia;

namespace {
constexpr uint64_t ms = 1000000;
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "ClockTest line %d failed: %s\n", __LINE__, #condition); \
    std::exit(1); } } while(false)

struct Packet {
    uint64_t time, submitted;
    std::array<uint8_t, 5> bytes;
    size_t length;
    bool is(std::initializer_list<uint8_t> expected) const {
        return length == expected.size() && std::equal(expected.begin(), expected.end(), bytes.begin());
    }
};

struct Capture final : MidiOutput {
    std::array<Packet, 128> packets{};
    std::atomic<size_t> count{0};
    bool refuse = false;
    uint64_t lead = 0;
    uint64_t submissionLeadNs() const noexcept override { return lead; }
    bool send(const uint8_t* data, size_t length, uint64_t time) noexcept override {
        const auto i = count.load();
        if (refuse || i >= packets.size() || length > 5) return false;
        auto& p = packets[i];
        p.submitted = hostNowNs();
        p.time = time;
        p.length = length;
        std::copy_n(data, length, p.bytes.begin());
        count.store(i + 1);
        return true;
    }
    const Packet& operator[](size_t index) const { CHECK(index < count.load()); return packets[index]; }
};

template<class Condition>
void await(Condition condition) {
    const auto end = hostNowNs() + 2'000 * ms;
    while (!condition() && hostNowNs() < end) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(condition());
}

void verifyDrain(const Clock& clock, const Capture& capture, uint64_t start) {
    if (!clock.failed()) return;
    std::fprintf(stderr, "Clock fault while draining after %.3f ms, %zu packets captured.\n",
                 (hostNowNs()-start)/1e6, capture.count.load());
    const auto count = capture.count.load();
    for (auto i = count > 5 ? count - 5 : 0; i < count; ++i)
        std::fprintf(stderr, "packet %zu %02x submitted at %.3f ms, timestamp %.3f ms\n",
                     i, capture[i].bytes[0], (capture[i].submitted-start)/1e6, (capture[i].time-start)/1e6);
    CHECK(!clock.failed());
}

void checkDeadline(const Packet& p, uint64_t expected) {
    // The deadline must be correct. Permit OS scheduling jitter, but never an
    // early timestamp or a packet submitted a whole transport delay in advance.
    CHECK(p.time >= expected && p.time < expected + 6 * ms);
    CHECK(p.submitted + ms >= p.time);
}

void freeRun() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(0));
    const auto t = hostNowNs();
    CHECK(clock.push({EventType::Start, t, 0, 120}));
    PlaybackJump jump;
    jump.start(t, 0);
    // No fresh playhead samples for the first 100 ms, then a 60 Hz
    // stream quantised down to 10 ms, just like an Audacity overdub.
    for (int elapsed = 108; elapsed < 500; elapsed += 16)
        CHECK(!jump.position(t + elapsed * ms, (elapsed / 10) * .01));
    CHECK(clock.push({EventType::Stop, t + 510 * ms, .51, 120}));
    await([&]{ return clock.transmitting(); });
    CHECK(clock.pending()); // Start consumed, delayed Stop outstanding.
    await([&]{ return !clock.transmitting(); });
    await([&]{ return !clock.pending(); });
    verifyDrain(clock, output, t);
    clock.shutdown();
    CHECK(output.count == 26);
    CHECK(output[0].is({0xfa, 0xf8}));
    for (size_t i = 1; i <= 24; ++i) {
        CHECK(output[i].is({0xf8}));
        const auto expected = t + i * (500.0 * ms / 24);
        if (std::abs(output[i].time - expected) >= 6 * ms)
            std::fprintf(stderr, "Pulse %zu timestamp error %.3f ms\n", i, (output[i].time - expected) / 1e6);
        CHECK(std::abs(output[i].time - expected) < 6 * ms);
    }
    CHECK(output[25].is({0xfc}));
    checkDeadline(output[25], t + 510 * ms);
}

void delayedShortTake() {
    Capture output;
    Clock clock(output);
    CHECK(!clock.start(-1) && !clock.start(2501));
    CHECK(clock.start(1251) && !clock.start(0));
    const auto t = hostNowNs();
    CHECK(!clock.pending());
    CHECK(clock.push({EventType::Start, t, 16.375, 120}));
    CHECK(clock.push({EventType::Pause, t + 7 * ms, 16.382, 120}));
    CHECK(clock.push({EventType::Resume, t + 11 * ms, 16.382, 120}));
    CHECK(clock.push({EventType::Stop, t + 19 * ms, 16.390, 120}));
    CHECK(clock.pending() && !clock.transmitting());
    await([&]{ return output.count >= 4; });
    await([&]{ return !clock.pending(); });
    verifyDrain(clock, output, t);
    clock.shutdown();
    CHECK(output.count == 4);
    CHECK(output[0].is({0xf2, 3, 1, 0xfb, 0xf8}));
    CHECK(output[1].is({0xfc}));
    CHECK(output[2].is({0xfb, 0xf8}));
    CHECK(output[3].is({0xfc}));
    const auto start = t + 125100000;
    checkDeadline(output[0], start);
    checkDeadline(output[1], start + 7 * ms);
    checkDeadline(output[2], start + 11 * ms);
    checkDeadline(output[3], start + 19 * ms);
}

void nonzeroStart() {
    Capture output;
    output.lead = ms;
    Clock clock(output);
    CHECK(clock.start(100));
    const auto t = hostNowNs();
    // One millisecond before 8 seconds, then one millisecond after.
    CHECK(clock.push({EventType::Start, t, 7.999, 120}));
    CHECK(clock.push({EventType::Stop, t + 30 * ms, 8.029, 120}));
    CHECK(clock.push({EventType::Start, t + 40 * ms, 8.001, 120}));
    CHECK(clock.push({EventType::Stop, t + 193 * ms, 8.154, 120}));
    await([&]{ return !clock.pending(); });
    verifyDrain(clock, output, t);
    clock.shutdown();
    CHECK(output.count == 6);
    CHECK(output[0].is({0xf2, 64, 0, 0xfb, 0xf8}));
    CHECK(output[1].is({0xf8}) && output[2].is({0xfc}));
    CHECK(output[3].is({0xf2, 65, 0, 0xfb, 0xf8}));
    CHECK(output[4].is({0xf8}) && output[5].is({0xfc}));
    checkDeadline(output[0], t + 11 * ms);
    checkDeadline(output[1], t + 11 * ms + 20833333);
    checkDeadline(output[3], t + 174 * ms);
    checkDeadline(output[4], t + 174 * ms + 20833333);
}

void cancelOrReplaceStart() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(0));
    const auto t = hostNowNs();
    CHECK(clock.push({EventType::Start, t, 2.030, 120})); // Due at 95 ms.
    CHECK(clock.pending() && !clock.transmitting());
    CHECK(clock.push({EventType::Stop, t + 20 * ms, 2.050, 120}));
    CHECK(clock.push({EventType::Start, t + 30 * ms, 2.001, 120}));
    CHECK(clock.push({EventType::Seek, t + 40 * ms, 4.100, 120}));
    CHECK(clock.push({EventType::Stop, t + 75 * ms, 4.135, 120}));
    // Pause before the pending sixteenth. The remaining 55 ms is still due
    // on resume even if the reported position or tempo has changed.
    CHECK(clock.push({EventType::Start, t + 90 * ms, 2.030, 120}));
    CHECK(clock.push({EventType::Pause, t + 130 * ms, 2.070, 120}));
    CHECK(clock.push({EventType::Resume, t + 170 * ms, 2.10, 60}));
    CHECK(clock.push({EventType::Stop, t + 235 * ms, 2.135, 120}));
    await([&]{ return !clock.pending(); });
    verifyDrain(clock, output, t);
    clock.shutdown();
    CHECK(output.count == 4);
    CHECK(output[0].is({0xf2, 33, 0, 0xfb, 0xf8}));
    CHECK(output[1].is({0xfc}));
    CHECK(output[2].is({0xf2, 17, 0, 0xfb, 0xf8}));
    CHECK(output[3].is({0xfc}));
    checkDeadline(output[0], t + 65 * ms);
    checkDeadline(output[2], t + 225 * ms);
}

void latchedTempoAndSeek() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(2500));
    const auto t = hostNowNs();
    CHECK(clock.push({EventType::Start, t, 0, 120}));
    // The input now says 60 BPM. Keep 120 for the seek and its new phase.
    CHECK(clock.push({EventType::Seek, t + 30 * ms, 4.10, 60}));
    CHECK(clock.push({EventType::Stop, t + 85 * ms, 4.155, 60}));
    CHECK(clock.push({EventType::Start, t + 100 * ms, 2.0, 60}));
    CHECK(clock.push({EventType::Stop, t + 156 * ms, 2.056, 60}));
    await([&]{ return !clock.pending(); });
    verifyDrain(clock, output, t);
    clock.shutdown();
    CHECK(output.count == 9);
    CHECK(output[0].is({0xfa, 0xf8}));
    CHECK(output[1].is({0xf8}));
    CHECK(output[2].is({0xfc}));
    CHECK(output[3].is({0xf2, 33, 0, 0xfb, 0xf8}));
    CHECK(output[4].is({0xf8}));
    CHECK(output[5].is({0xfc}));
    checkDeadline(output[0], t + 250 * ms);
    checkDeadline(output[1], t + 250 * ms + 20833333);
    checkDeadline(output[2], t + 280 * ms);
    checkDeadline(output[3], t + 305 * ms);
    checkDeadline(output[4], t + 305 * ms + 20833333);
    checkDeadline(output[5], t + 335 * ms);
    CHECK(output[6].is({0xf2, 8, 0, 0xfb, 0xf8}));
    CHECK(output[7].is({0xf8}));
    CHECK(output[8].is({0xfc}));
    checkDeadline(output[6], t + 350 * ms);
    checkDeadline(output[7], t + 350 * ms + 41666667);
    checkDeadline(output[8], t + 406 * ms);
}

void alignedStartAndRange() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(0));
    const auto t = hostNowNs();
    // Rounding noise at an exact grid point must not cost a sixteenth.
    CHECK(clock.push({EventType::Start, t, std::nextafter(8.0, 9.0), 120}));
    CHECK(clock.push({EventType::Stop, t + 10 * ms, 8.01, 120}));
    CHECK(clock.push({EventType::Start, t + 20 * ms, 2047.874, 120}));
    CHECK(clock.push({EventType::Stop, t + 30 * ms, 2047.884, 120}));
    await([&]{ return !clock.pending(); });
    verifyDrain(clock, output, t);
    CHECK(output.count == 4);
    CHECK(output[0].is({0xf2, 64, 0, 0xfb, 0xf8}));
    CHECK(output[2].is({0xf2, 127, 127, 0xfb, 0xf8}));
    checkDeadline(output[0], t);
    checkDeadline(output[2], t + 21 * ms);
    CHECK(clock.push({EventType::Start, hostNowNs(), 2047.876, 120}));
    await([&]{ return clock.failed(); });
    clock.shutdown();
    CHECK(output.count == 4);
}

void confirmPlaybackJump() {
    PlaybackJump jump;
    jump.start(0, 0);
    // The measured 60 ms advance in 16.3 ms is not a seek.
    CHECK(!jump.position(202040542, .190));
    CHECK(!jump.position(218357375, .250));
    CHECK(!jump.position(233602958, .260));
    CHECK(!jump.cursor(240 * ms, 8.0)); // Return cursor only.
    CHECK(!jump.position(249452292, .280));
    CHECK(!jump.position(265503333, .300));
    // A stale sample followed by catch-up cannot confirm a new position.
    CHECK(!jump.position(480 * ms, .305));
    CHECK(!jump.position(496 * ms, .530));
    CHECK(!jump.position(512 * ms, .540));
    // A genuine move can reach either model first.
    CHECK(!jump.position(528 * ms, 2.030));
    CHECK(jump.cursor(529 * ms, 2.030));
    CHECK(jump.positionTime() == 528 * ms);
    CHECK(!jump.position(544 * ms, 2.046));
    CHECK(!jump.cursor(559 * ms, 4.030));
    CHECK(jump.position(560 * ms, 4.030));
    CHECK(!jump.position(576 * ms, 4.046));
    // A large discontinuity without a seek signal needs another report.
    CHECK(!jump.position(592 * ms, 0));
    CHECK(jump.position(608 * ms, .016));
    CHECK(!jump.position(624 * ms, .032));
    CHECK(!jump.position(640 * ms, 4.030));
    CHECK(jump.position(656 * ms, 4.046));
    CHECK(!jump.position(672 * ms, 4.062));
    // A cursor notification cannot cross a new transport edge.
    CHECK(!jump.cursor(690 * ms, 8.0));
    jump.start(700 * ms, 0);
    CHECK(!jump.position(716 * ms, 8.0));

    // Never pair stale notifications after a stalled UI, in either order.
    CHECK(!jump.cursor(820 * ms, 8.0));
    CHECK(!jump.position(836 * ms, 8.120));
    CHECK(!jump.cursor(850 * ms, 9.0));
    CHECK(!jump.position(953 * ms, 9.0));
    // The confirmation report can be 14 ms away from the new trajectory.
    CHECK(jump.position(969 * ms, 9.030));
    // A 156 ms move followed by 7 ms of jitter still confirms a jump.
    CHECK(!jump.position(985 * ms, 9.202));
    CHECK(jump.position(1001 * ms, 9.211));
    // A repeated value and a matching cursor still show no playhead move.
    CHECK(!jump.cursor(1200 * ms, 9.211));
    CHECK(!jump.position(1201 * ms, 9.211));
    // The catch-up can itself include a 40 ms reporting offset.
    CHECK(!jump.position(1217 * ms, 9.467));
    CHECK(!jump.position(1233 * ms, 9.483));
}

void positionBiasAndJump() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(0));
    const auto t = hostNowNs();
    CHECK(clock.push({EventType::Start, t, 0, 120}));
    PlaybackJump jump;
    jump.start(t, 0);
    // A cold start can already be late when the first position arrives.
    // The 4.0.2 time display can also step forward about 40 ms at ~220 ms.
    for (int elapsed = 120; elapsed < 840; elapsed += 16) {
        const double bias = elapsed < 220 ? 0.12 : 0.16;
        CHECK(!jump.position(t + elapsed * ms, elapsed / 1000.0 + bias));
    }
    // A single stalled display sample followed by a catch-up is not a seek.
    CHECK(!jump.position(t + 1050 * ms, 1.01));
    CHECK(!jump.position(t + 1066 * ms, 1.226));
    CHECK(!jump.position(t + 1082 * ms, 1.242));
    // The announced and confirmed backward seek restarts at zero.
    CHECK(!jump.cursor(t + 1098 * ms, 0));
    CHECK(jump.position(t + 1098 * ms, 0));
    CHECK(clock.push({EventType::Seek, t + 1098 * ms, 0, 120}));
    CHECK(clock.push({EventType::Stop, t + 1104 * ms, .006, 120}));
    await([&]{ return !clock.pending(); });
    verifyDrain(clock, output, t);
    clock.shutdown();
    CHECK(output.count == 56);
    CHECK(output[0].is({0xfa, 0xf8}));
    for (size_t i = 1; i < 53; ++i) CHECK(output[i].is({0xf8}));
    CHECK(output[53].is({0xfc}));
    CHECK(output[54].is({0xfa, 0xf8}));
    CHECK(output[55].is({0xfc}));
}

void lateFirstReport() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(0));
    const auto t = hostNowNs();
    CHECK(clock.push({EventType::Start, t, 0, 120}));
    PlaybackJump jump;
    jump.start(t, 0);
    // Reproduce the 14-sixteenth position range seen on a cold overdub.
    CHECK(!jump.position(t + 1448 * ms, 1.80));
    CHECK(!jump.position(t + 1464 * ms, 1.82));
    CHECK(clock.push({EventType::Stop, t + 1470 * ms, 1.82, 120}));
    await([&]{ return !clock.pending(); });
    verifyDrain(clock, output, t);
    clock.shutdown();
    CHECK(output.count == 72);
    CHECK(output[0].is({0xfa, 0xf8}));
    for (size_t i = 1; i < 71; ++i) CHECK(output[i].is({0xf8}));
    CHECK(output[71].is({0xfc}));
}

void faultsAndShutdown() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(0));
    CHECK(clock.push({EventType::Start, hostNowNs(), 0, 120}));
    await([&]{ return clock.transmitting(); });
    clock.shutdown();
    clock.shutdown();
    CHECK(output[output.count - 1].is({0xfc}));
    const auto count = output.count.load();
    CHECK(clock.start(2500));
    CHECK(clock.push({EventType::Start, hostNowNs(), 0, 120}));
    clock.shutdown();
    CHECK(output.count == count);
    CHECK(clock.start(0));
    CHECK(clock.push({EventType::Start, hostNowNs(), 2048, 120})); // SPP 16384
    await([&]{ return clock.failed(); });
    clock.shutdown();
    CHECK(output.count == count);
    CHECK(clock.start(0));
    CHECK(clock.push({EventType::Start, hostNowNs(), 0, 0}));
    await([&]{ return clock.failed(); });
    clock.shutdown();
    CHECK(output.count == count);
    CHECK(clock.start(2500));
    auto t = hostNowNs();
    for (int i = 0; i < 1024 && !clock.failed(); ++i)
        clock.push({EventType::Seek, t, 0, 120});
    CHECK(clock.failed());
    CHECK(!clock.push({EventType::Start, t, 0, 120}));
    clock.shutdown();
    output.refuse = true;
    CHECK(clock.start(0));
    CHECK(clock.push({EventType::Start, hostNowNs(), 0, 120}));
    await([&]{ return clock.failed(); });
    clock.shutdown();
    CHECK(output.count == count);
}
} // namespace

int main() {
    freeRun();
    delayedShortTake();
    confirmPlaybackJump();
    nonzeroStart();
    cancelOrReplaceStart();
    latchedTempoAndSeek();
    alignedStartAndRange();
    positionBiasAndJump();
    lateFirstReport();
    faultsAndShutdown();
    std::puts("24 PPQN, delayed transport, pause/resume, next SPP, fixed tempo, confirmed seek, overflow, port failure and shutdown passed");
}
