// sampler — statistical profiler for Windows executables built with -g.
//
// Usage:
//   sampler [--top N] [--folded FILE] -- <exe> [args...]
//
// Starts <exe>, samples the instruction pointer of its main thread about
// 1000 times per second until it exits, then symbolizes the samples with
// `addr2line -f -i -C` (inline frames included, so header-only code inlined
// into one big function is still attributed to the right functions/lines).
//
// Reports:
//   self       - innermost (inlined) function the sample landed in
//   inclusive  - every function on the inline chain of the sample
//   lines      - source lines (file:line of the innermost frame)
// --folded FILE writes inline chains in "a;b;c count" format for flame graphs.

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct Frame { std::string func, line; };

std::string quote(const std::string& s) { return "\"" + s + "\""; }

uint64_t preferredImageBase(const std::string& exe) {
    std::ifstream f(exe, std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    f.read(reinterpret_cast<char*>(&dos), sizeof(dos));
    f.seekg(dos.e_lfanew);
    IMAGE_NT_HEADERS64 nt{};
    f.read(reinterpret_cast<char*>(&nt), sizeof(nt));
    return nt.OptionalHeader.ImageBase;
}

uint64_t loadedImageBase(HANDLE process) {
    HMODULE mod{};
    DWORD needed = 0;
    if (!EnumProcessModules(process, &mod, sizeof(mod), &needed)) return 0;
    return reinterpret_cast<uint64_t>(mod);
}

std::string shortPath(const std::string& p) {
    const auto pos = p.find_last_of("/\\");
    return pos == std::string::npos ? p : p.substr(pos + 1);
}

std::string shortFunc(std::string f) {
    if (const auto paren = f.find('('); paren != std::string::npos) f.resize(paren);
    return f;
}

std::unordered_map<uint64_t, std::vector<Frame>> symbolize(const std::string& exe,
                                                           const std::vector<uint64_t>& addrs) {
    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    const std::string in = std::string(tmp) + "sampler_addrs.txt";
    const std::string out = std::string(tmp) + "sampler_syms.txt";
    {
        std::ofstream f(in);
        for (auto a : addrs) f << "0x" << std::hex << a << "\n";
    }
    const std::string cmd = "addr2line -a -f -i -C -e " + quote(exe) + " < " + quote(in) + " > " + quote(out);
    std::system(quote(cmd).c_str());

    std::unordered_map<uint64_t, std::vector<Frame>> result;
    std::ifstream f(out);
    std::string l;
    uint64_t cur = 0;
    while (std::getline(f, l)) {
        if (l.rfind("0x", 0) == 0) { cur = std::stoull(l, nullptr, 16); result[cur]; continue; }
        std::string loc;
        std::getline(f, loc);
        if (const auto d = loc.find(" (discriminator"); d != std::string::npos) loc.resize(d);
        result[cur].push_back({shortFunc(l), shortPath(loc)});
    }
    return result;
}

void printTop(const char* title, const std::map<std::string, uint64_t>& m, uint64_t total, int top) {
    std::vector<std::pair<std::string, uint64_t>> v(m.begin(), m.end());
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
    std::printf("\n=== %s ===\n", title);
    for (int i = 0; i < top && i < (int)v.size(); ++i)
        std::printf("%6.2f%%  %8llu  %s\n", 100.0 * v[i].second / total,
                    (unsigned long long)v[i].second, v[i].first.c_str());
}

}

int main(int argc, char* argv[]) {
    int top = 40;
    std::string folded;
    int i = 1;
    for (; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--top" && i + 1 < argc) top = std::atoi(argv[++i]);
        else if (a == "--folded" && i + 1 < argc) folded = argv[++i];
        else if (a == "--") { ++i; break; }
        else break;
    }
    if (i >= argc) {
        std::fprintf(stderr, "usage: sampler [--top N] [--folded FILE] -- <exe> [args...]\n");
        return 1;
    }

    char full[MAX_PATH];
    GetFullPathNameA(argv[i], MAX_PATH, full, nullptr);
    const std::string exe = full;
    std::string cmdline = quote(exe);
    for (int j = i + 1; j < argc; ++j) cmdline += " " + quote(argv[j]);

    STARTUPINFOA si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(nullptr, cmdline.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED,
                        nullptr, nullptr, &si, &pi)) {
        std::fprintf(stderr, "CreateProcess failed: %lu\n", GetLastError());
        return 1;
    }
    timeBeginPeriod(1);
    ResumeThread(pi.hThread);

    std::unordered_map<uint64_t, uint64_t> hits;
    uint64_t imageBase = 0;
    while (WaitForSingleObject(pi.hProcess, 1) == WAIT_TIMEOUT) {
        if (!imageBase) imageBase = loadedImageBase(pi.hProcess);
        if (SuspendThread(pi.hThread) == DWORD(-1)) break;
        CONTEXT ctx{};
        ctx.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(pi.hThread, &ctx)) ++hits[ctx.Rip];
        ResumeThread(pi.hThread);
    }
    timeEndPeriod(1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    const uint64_t pref = preferredImageBase(exe);
    std::vector<uint64_t> addrs;
    std::unordered_map<uint64_t, uint64_t> fileHits;
    uint64_t total = 0, outside = 0;
    for (auto [rip, n] : hits) {
        total += n;
        const uint64_t a = rip - imageBase + pref;
        if (rip < imageBase || rip - imageBase > 0x10000000) { outside += n; continue; }
        fileHits[a] += n;
        addrs.push_back(a);
    }
    if (!total) { std::fprintf(stderr, "no samples\n"); return 1; }

    const auto syms = symbolize(exe, addrs);
    std::map<std::string, uint64_t> self, incl, lines, chains;
    for (auto [a, n] : fileHits) {
        const auto it = syms.find(a);
        if (it == syms.end() || it->second.empty() || it->second[0].func == "??") {
            self["??"] += n;
            continue;
        }
        const auto& frames = it->second;
        self[frames[0].func] += n;
        lines[frames[0].line + "  " + frames[0].func] += n;
        std::set<std::string> seen;
        std::string chain;
        for (auto f = frames.rbegin(); f != frames.rend(); ++f) {
            if (seen.insert(f->func).second) incl[f->func] += n;
            chain += (chain.empty() ? "" : ";") + f->func;
        }
        chains[chain] += n;
    }
    if (outside) self["(outside exe: system/DLL)"] += outside;

    std::printf("samples: %llu\n", (unsigned long long)total);
    printTop("self", self, total, top);
    printTop("inclusive", incl, total, top);
    printTop("lines", lines, total, top);

    if (!folded.empty()) {
        std::ofstream f(folded);
        for (auto& [c, n] : chains) f << c << " " << n << "\n";
    }
    return 0;
}
