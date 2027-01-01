#include "Clock.h"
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
    // No fresh playhead samples for the first 100 ms, then a 60 Hz
    // stream quantised down to 10 ms, just like an Audacity overdub.
    for (int elapsed = 108; elapsed < 500; elapsed += 16)
        CHECK(clock.push({EventType::Position, t + elapsed * ms, (elapsed / 10) * .01, 120}));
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
    CHECK(clock.push({EventType::Position, t, 16.375, 120}));
    CHECK(clock.push({EventType::Tempo, t, 16.375, 120}));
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

void tempoAndSeek() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(2500));
    const auto t = hostNowNs();
    CHECK(clock.push({EventType::Start, t, 0, 120}));
    // Halving BPM halfway through a tick doubles the remaining half.
    CHECK(clock.push({EventType::Tempo, t + 10416667, 0.01, 60}));
    CHECK(clock.push({EventType::Position, t + 50 * ms, 4, 60}));
    CHECK(clock.push({EventType::Stop, t + 60 * ms, 4.01, 60}));
    await([&]{ return output.count >= 5; });
    clock.shutdown();
    CHECK(output.count == 5);
    CHECK(output[0].is({0xfa, 0xf8}));
    CHECK(output[1].is({0xf8}));
    CHECK(output[2].is({0xfc}));
    CHECK(output[3].is({0xf2, 16, 0, 0xfb, 0xf8}));
    CHECK(output[4].is({0xfc}));
    checkDeadline(output[0], t + 250 * ms);
    checkDeadline(output[1], t + 250 * ms + 31249999);
}

void positionBiasAndJump() {
    Capture output;
    Clock clock(output);
    CHECK(clock.start(0));
    const auto t = hostNowNs();
    CHECK(clock.push({EventType::Start, t, 0, 120}));
    // A cold start can already be late when the first position arrives.
    // The 4.0.2 time display can also step forward about 40 ms at ~220 ms.
    for (int elapsed = 120; elapsed < 840; elapsed += 16) {
        const double bias = elapsed < 220 ? 0.12 : 0.16;
        CHECK(clock.push({EventType::Position, t + elapsed * ms, elapsed / 1000.0 + bias, 120}));
    }
    // A single stalled display sample followed by a catch-up is not a seek.
    CHECK(clock.push({EventType::Position, t + 1050 * ms, 1.01, 120}));
    CHECK(clock.push({EventType::Position, t + 1066 * ms, 1.226, 120}));
    CHECK(clock.push({EventType::Position, t + 1082 * ms, 1.242, 120}));
    // A real backward loop wrap must immediately restart from zero.
    CHECK(clock.push({EventType::Position, t + 1098 * ms, 0, 120}));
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
    // Reproduce the 14-sixteenth position range seen on a cold overdub.
    CHECK(clock.push({EventType::Position, t + 1448 * ms, 1.80, 120}));
    CHECK(clock.push({EventType::Position, t + 1464 * ms, 1.82, 120}));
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
        clock.push({EventType::Position, t, 0, 120});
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
    tempoAndSeek();
    positionBiasAndJump();
    lateFirstReport();
    faultsAndShutdown();
    std::puts("24 PPQN, delayed transport, pause/resume, SPP, tempo, seek, overflow, port failure and shutdown passed");
}
