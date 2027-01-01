#include "Platform.h"

#include <CoreAudio/HostTime.h>
#include <CoreMIDI/CoreMIDI.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace {
volatile std::sig_atomic_t finished = 0;
void stop(int) { finished = 1; }

struct Event {
    UInt64 when, arrival;
    UInt32 word;
};

// One CoreMIDI input thread and one console consumer. Keep formatting, file
// I/O and clock conversions off the callback. Any overrun invalidates the run.
std::array<Event, 4096> ring;
std::atomic<unsigned> written{0}, readCount{0};
std::atomic<bool> overflow{false};

void receive(const MIDIEventList* events) {
    const auto now = AudioGetCurrentHostTime();
    const auto* packet = &events->packet[0];
    auto next = written.load();
    for (UInt32 p = 0; p < events->numPackets; ++p) {
        for (UInt32 i = 0; i < packet->wordCount; ++i) {
            if (next - readCount.load() >= ring.size()) {
                overflow.store(true);
                return;
            }
            ring[next++ % ring.size()] = {packet->timeStamp, now, packet->words[i]};
        }
        packet = MIDIEventPacketNext(packet);
    }
    written.store(next);
}

bool drain(bool selftest) {
    constexpr UInt32 expected[]{0x10FA0000, 0x10F80000, 0x10FC0000,
                                0x10F20102, 0x10FB0000, 0x10F80000, 0x10FC0000};
    unsigned i = readCount.load();
    const unsigned end = written.load();
    for (; i != end; ++i) {
        const auto e = ring[i % ring.size()];
        if (selftest && (i >= std::size(expected) || expected[i] != e.word)) return false;
        std::printf("%llu,%llu,", AudioConvertHostTimeToNanos(e.when), AudioConvertHostTimeToNanos(e.arrival));
        const auto status = (e.word >> 16) & 255u;
        if (e.word >> 28 != kMIDIMessageTypeSystem)
            std::printf("UMP %08X", e.word);
        else if (status == 0xF2)
            std::printf("F2 %02X %02X", (e.word >> 8) & 255u, e.word & 255u);
        else
            std::printf("%02X", status);
        std::putchar('\n');
    }
    readCount.store(i);
    return std::fflush(stdout) == 0 && !overflow.load();
}

bool testOutput(MIDIUniqueID uid, MIDIEndpointRef endpoint) {
    const auto key = std::to_string(uid);
    std::string error;
    const auto ports = syncthia::midiPorts(error);
    if (std::none_of(ports.begin(), ports.end(), [&](const auto& port) { return port.id == key; })) {
        std::fprintf(stderr, "Missing virtual MIDI destination. %s\n", error.c_str());
        return false;
    }
    if (syncthia::openMidi("0", error) || syncthia::openMidi(key + "x", error)) return false;

    auto out = syncthia::openMidi(key, error);
    if (!out || !out->connected()) return false;
    const uint8_t start[]{0xFA, 0xF8}, stopByte[]{0xFC}, resume[]{0xF2, 1, 2, 0xFB, 0xF8};
    const uint8_t malformed[]{0xF2, 0x80, 1};
    if (out->send(malformed, sizeof(malformed), 0) || out->send(resume, 2, 0)) return false;
    const auto target = AudioConvertHostTimeToNanos(AudioGetCurrentHostTime()) + 30000000;
    if (!out->send(start, 2, 0) || !out->send(stopByte, 1, 0)
        || !out->send(resume, 5, target) || !out->send(stopByte, 1, target + 10000000)) return false;
    for (unsigned i = 0; i < 1000 && written.load() < 7; ++i) usleep(1000);
    if (!drain(true) || readCount.load() != 7) return false;
    const auto observed = AudioConvertHostTimeToNanos(ring[3].when);
    if (observed + 1000 < target || observed > target + 1000) return false;
    if (MIDIEndpointDispose(endpoint) != noErr) return false;
    for (unsigned i = 0; i < 1000 && out->connected(); ++i) usleep(1000);
    return !out->connected() && !out->send(start, 2, 0) && !syncthia::openMidi(key, error);
}
} // namespace

int main(int argc, char** argv) {
    const bool selftest = argc == 2 && !std::strcmp(argv[1], "--selftest");
    MIDIUniqueID requested = 0;
    if (argc == 3 && !std::strcmp(argv[1], "--id")) {
        const auto end = argv[2] + std::strlen(argv[2]);
        const auto parsed = std::from_chars(argv[2], end, requested);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !requested) return 2;
    } else if (argc != 1 && !selftest) {
        std::fprintf(stderr, "usage: midi_monitor [--selftest | --id <signed decimal unique ID>]\n");
        return 2;
    }
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    MIDIClientRef client = 0;
    MIDIEndpointRef endpoint = 0;
    auto result = MIDIClientCreate(CFSTR("Syncthia Test Monitor"), nullptr, nullptr, &client);
    if (result == noErr) {
        result = MIDIDestinationCreateWithProtocol(client, CFSTR("Syncthia Test"), kMIDIProtocol_1_0,
            &endpoint, ^(const MIDIEventList* events, void*) { receive(events); });
    }
    if (result == noErr && requested)
        result = MIDIObjectSetIntegerProperty(endpoint, kMIDIPropertyUniqueID, requested);
    MIDIUniqueID uid = 0;
    if (result == noErr) result = MIDIObjectGetIntegerProperty(endpoint, kMIDIPropertyUniqueID, &uid);
    if (result != noErr || !uid || (requested && uid != requested)) {
        std::fprintf(stderr, "Virtual MIDI setup failed (%d)\n", result);
        return 1;
    }
    std::puts("host_ns,arrival_ns,bytes");
    std::fflush(stdout);
    std::fprintf(stderr, "READY %d Syncthia Test\n", uid);
    if (selftest) {
        const bool passed = testOutput(uid, endpoint);
        std::fprintf(stderr, "%s CoreMIDI loopback\n", passed ? "PASS" : "FAIL");
        return passed ? 0 : 1;
    }
    while (!finished) {
        if (!drain(false)) {
            std::fprintf(stderr, "Capture dropped events or output failed. Discard this run.\n");
            return 1;
        }
        usleep(5000);
    }
    if (MIDIEndpointDispose(endpoint) != noErr) return 1;
    return drain(false) ? 0 : 1;
}
