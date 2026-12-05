// nes_bench — measures emulation speed of the NES core.
//
// Usage:
//   nes_bench [--frames N] [--runs R] [--warmup W] [--system ntsc|pal|dendy] [rom...]
//
// Each ROM is warmed up for W frames, then its state is saved and R runs of N
// frames are measured, each starting from the same saved state (identical
// workload). Audio goes through the real AudioStream resampler.
//
// Time is measured in cycles of the emulation thread (QueryThreadCycleTime),
// converted to seconds with the clock rate derived from the thread CPU time
// (GetThreadTimes) of all runs, so other processes stealing the core mostly
// do not distort the result. The best run is reported (least disturbed),
// with the median for reference.
//
// After timing, the same N frames are replayed once more from the saved state
// and hashed (every framebuffer, CPU RAM, audio output) - the hash must not
// change when optimizing without changing behavior.
//
// Output: one line per ROM plus a TOTAL line with the geometric mean of fps.

#include "../src/core/NESSystem.h"
#include "../src/core/AudioStream.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

class SinkAudio : public AudioStream {
public:
    explicit SinkAudio(AudioSettings& s) : AudioStream(s) { init(48000); }
    float sink = 0.0f;
protected:
    void submitSample(float sample) override { sink += sample; }
};

class BenchSystem : public NESSystem {
public:
    BenchSystem(AudioSettings& settings, const std::string& path, SinkAudio& audio)
        : NESSystem(settings, path), audio(audio) {}

    uint64_t hashFrames(int frames) {
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](const void* p, size_t n) {
            auto* b = static_cast<const uint8_t*>(p);
            for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
        };
        for (int f = 0; f < frames; ++f) {
            tickFrame();
            mix(getFramebuffer(), 256 * 240 * sizeof(uint32_t));
        }
        mix(cpuRam.data(), cpuRam.size());
        mix(&audio.sink, sizeof(audio.sink));
        return h;
    }
protected:
    uint8_t readController(int) override { return 0; }
    void pushAudioSample(float sample, double dt) override { audio.addNESSample(sample, dt); }
private:
    SinkAudio& audio;
};

struct Sample {
    double cpuSec;
    double wallSec;
    uint64_t cycles;
};

double threadCpuSeconds() {
    FILETIME c, e, k, u;
    GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u);
    auto toU64 = [](FILETIME f) { return (uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    return double(toU64(k) + toU64(u)) * 1e-7;
}

uint64_t threadCycles() {
    ULONG64 c = 0;
    QueryThreadCycleTime(GetCurrentThread(), &c);
    return c;
}

Sample measure(BenchSystem& nes, int frames) {
    const auto w0 = std::chrono::steady_clock::now();
    const double c0 = threadCpuSeconds();
    const uint64_t y0 = threadCycles();
    nes.tickFrames(frames);
    const uint64_t y1 = threadCycles();
    const double c1 = threadCpuSeconds();
    const auto w1 = std::chrono::steady_clock::now();
    return { c1 - c0, std::chrono::duration<double>(w1 - w0).count(), y1 - y0 };
}

NESStandard parseSystem(const std::string& s) {
    if (s == "pal") return NESStandard::PAL;
    if (s == "dendy") return NESStandard::DENDY;
    return NESStandard::NTSC;
}

std::vector<std::string> defaultRoms() {
    const fs::path root = fs::path(__FILE__).parent_path().parent_path() / "nes-test-roms-master";
    return {
        (root / "other" / "Streemerz_bundle.nes").string(),
        (root / "other" / "BladeBuster.nes").string(),
        (root / "other" / "SimpleParallaxDemo.nes").string(),
        (root / "nes15-1.0.0" / "nes15-NTSC.nes").string(),
        (root / "AccuracyCoin-main" / "AccuracyCoin.nes").string(),
    };
}

}

int main(int argc, char* argv[]) {
    int frames = 1200, runs = 5, warmup = 300;
    NESStandard system = NESStandard::NTSC;
    std::vector<std::string> roms;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--frames") frames = std::stoi(next());
        else if (a == "--runs") runs = std::stoi(next());
        else if (a == "--warmup") warmup = std::stoi(next());
        else if (a == "--system") system = parseSystem(next());
        else roms.push_back(a);
    }
    if (roms.empty()) roms = defaultRoms();

    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);

    std::printf("%-32s %10s %10s %10s %12s  %s\n", "rom", "fps best", "fps med", "ms/frame", "Mcyc/frame", "hash");
    double logSum = 0.0;
    int counted = 0;

    for (const auto& rom : roms) {
        AudioSettings settings;
        SinkAudio audio(settings);
        auto nes = std::make_unique<BenchSystem>(settings, rom, audio);
        nes->setSystem(system);
        nes->reset();
        nes->tickFrames(warmup);
        const auto state = nes->saveState();

        std::vector<Sample> samples;
        for (int r = 0; r < runs; ++r) {
            nes->loadState(state);
            samples.push_back(measure(*nes, frames));
        }
        std::sort(samples.begin(), samples.end(),
                  [](const Sample& a, const Sample& b) { return a.cycles < b.cycles; });
        double cpuSum = 0.0, cycSum = 0.0;
        for (const auto& s : samples) { cpuSum += s.cpuSec; cycSum += double(s.cycles); }
        const double hz = cycSum / std::max(cpuSum, 1e-9);
        const Sample& best = samples.front();
        const Sample& med = samples[samples.size() / 2];
        const double cpuBest = double(best.cycles) / hz;
        const double cpuMed = double(med.cycles) / hz;

        nes->loadState(state);
        audio.sink = 0.0f;
        const uint64_t hash = nes->hashFrames(frames);

        const double fpsBest = frames / cpuBest;
        std::printf("%-32.32s %10.1f %10.1f %10.4f %12.3f  %016llx\n",
                    fs::path(rom).filename().string().c_str(),
                    fpsBest, frames / cpuMed, 1000.0 * cpuBest / frames,
                    double(best.cycles) / frames / 1e6, (unsigned long long)hash);
        logSum += std::log(fpsBest);
        ++counted;
    }

    if (counted)
        std::printf("TOTAL geomean fps: %.1f\n", std::exp(logSum / counted));
    return 0;
}
