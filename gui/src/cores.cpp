#include "cores.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>

#include <fmt/format.h>
#include <core/globals/globals.hpp>
#ifdef __APPLE__
#    include <engine/process/process_posix.hpp>  // fastchess::process_list
#endif

#include "i18n.hpp"

#ifdef _WIN32
#    include <windows.h>
#elif defined(__APPLE__)
#    include <sys/resource.h>
#else
#    include <sched.h>
#    include <unistd.h>
#endif

namespace fcg {

std::string coreChoiceName(CoreChoice choice) {
    switch (choice) {
        case CoreChoice::Performance:
            return "p";
        case CoreChoice::Efficiency:
            return "e";
        case CoreChoice::Chosen:
            return "chosen";
        case CoreChoice::All:
            break;
    }
    return "all";
}

CoreChoice coreChoiceFrom(std::string_view name) {
    if (name == "p") return CoreChoice::Performance;
    if (name == "e") return CoreChoice::Efficiency;
    if (name == "chosen") return CoreChoice::Chosen;
    return CoreChoice::All;
}

ProcessorList parseProcessorList(std::string_view text) {
    ProcessorList out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto comma = std::min(text.find(',', start), text.size());
        auto part        = text.substr(start, comma - start);
        while (!part.empty() && (part.front() == ' ' || part.front() == '\t')) part.remove_prefix(1);
        while (!part.empty() && (part.back() == ' ' || part.back() == '\t')) part.remove_suffix(1);
        start = comma + 1;
        if (part.empty()) continue;
        // A number, or two joined by a dash.
        const auto number = [](std::string_view s, int& value) {
            if (s.empty() || s.size() > 6 ||
                !std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }))
                return false;
            value = std::stoi(std::string(s));
            return true;
        };
        const auto dash = part.find('-');
        int a = 0, b = 0;
        const bool ok = dash == std::string_view::npos
                            ? number(part, a) && number(part, b)
                            : number(part.substr(0, dash), a) && number(part.substr(dash + 1), b);
        if (!ok) {
            if (out.bad.empty()) out.bad = std::string(part);
            continue;
        }
        if (a > b) std::swap(a, b);
        for (int p = a; p <= b && p < 65536; ++p) out.processors.insert(p);
    }
    return out;
}

std::string processorList(const std::set<int>& processors) {
    std::string out;
    for (auto it = processors.begin(); it != processors.end();) {
        int first = *it, last = *it;
        auto next = std::next(it);
        while (next != processors.end() && *next == last + 1) last = *next++;
        if (!out.empty()) out += ',';
        out += first == last ? std::to_string(first) : fmt::format("{}-{}", first, last);
        it = next;
    }
    return out;
}

namespace {

// The cores of a topology that does not say them (a system without the files): each processor a core of its own.
std::vector<CpuCore> knownCores(const CpuTopology& topology) {
    if (!topology.cores.empty()) return topology.cores;
    std::vector<CpuCore> cores;
    for (int p = 0; p < topology.logical; ++p) cores.push_back({{p}, CoreClass::Same, 0});
    return cores;
}

// The chosen processors of the cores, the first of each core first.
CoreSet setOf(const std::vector<CpuCore>& cores, const std::set<int>& chosen) {
    CoreSet set;
    set.whole = false;
    std::vector<std::vector<int>> per_core;
    for (const auto& c : cores) {
        std::vector<int> in;
        for (const int p : c.processors) {
            if (chosen.count(p)) in.push_back(p);
        }
        if (!in.empty()) per_core.push_back(std::move(in));
    }
    for (std::size_t round = 0;; ++round) {
        bool any = false;
        for (const auto& in : per_core) {
            if (round < in.size()) set.processors.push_back(in[round]), any = true;
        }
        if (!any) break;
    }
    set.cores   = static_cast<int>(per_core.size());
    set.threads = static_cast<int>(set.processors.size());
    return set;
}

CoreSet everyCore(std::string note) {
    CoreSet set;
    set.note = std::move(note);
    return set;
}

}  // namespace

CoreSet resolveCores(const CpuTopology& topology, CoreChoice choice, const std::string& list) {
    if (choice == CoreChoice::All) return {};
#ifdef __APPLE__
    // macOS keeps no program on given cores: the efficiency cores alone, through the background policy.
    if (choice == CoreChoice::Efficiency && topology.hybrid()) {
        CoreSet set;
        set.whole      = false;
        set.background = true;
        set.cores = set.threads = topology.count(CoreClass::Efficiency);
        return set;
    }
    if (choice == CoreChoice::Performance && topology.hybrid()) {
        return everyCore(
            TR("P-cores were chosen, but macOS cannot keep a program on them: the engines use every core."));
    }
    if (choice == CoreChoice::Chosen) {
        return everyCore(
            TR("Processors were chosen, but macOS cannot keep a program on them: the engines use every core."));
    }
#endif
    const auto cores = knownCores(topology);
    if (choice == CoreChoice::Performance || choice == CoreChoice::Efficiency) {
        const auto kind = choice == CoreChoice::Performance ? CoreClass::Performance : CoreClass::Efficiency;
        if (!topology.hybrid()) {
            return everyCore(kind == CoreClass::Performance
                                 ? TR("P-cores were chosen, but this computer has one kind of core: the engines use "
                                      "them all.")
                                 : TR("E-cores were chosen, but this computer has one kind of core: the engines use "
                                      "them all."));
        }
        std::set<int> chosen;
        for (const auto& c : cores) {
            if (c.kind == kind) chosen.insert(c.processors.begin(), c.processors.end());
        }
        return setOf(cores, chosen);
    }

    // Processors chosen by their numbers.
    const auto parsed = parseProcessorList(list);
    if (!parsed.bad.empty()) {
        return everyCore(
            trf("“{}” is not a processor number or a range (0-7): the engines use every core.", parsed.bad));
    }
    if (parsed.processors.empty()) return everyCore(TR("No processor is chosen: the engines use every core."));
    std::set<int> here;
    for (const auto& c : cores) here.insert(c.processors.begin(), c.processors.end());
    std::set<int> kept;
    int missing = -1;
    for (const int p : parsed.processors) {
        if (here.count(p))
            kept.insert(p);
        else if (missing < 0)
            missing = p;
    }
    if (kept.empty()) {
        return everyCore(
            trf("None of the processors chosen exists here (this computer has processors {}): the "
                "engines use every core.",
                processorList(here)));
    }
    auto set = setOf(cores, kept);
    if (kept.size() == here.size()) set = {};
    if (missing >= 0) {
        set.note = trf("Processor {} does not exist here: this computer has processors {}. The engines use {}.",
                       missing, processorList(here), processorList(kept));
    }
    return set;
}

std::string specCores(CoreChoice choice, const std::string& list) {
    switch (choice) {
        case CoreChoice::Performance:
            return "p";
        case CoreChoice::Efficiency:
            return "e";
        case CoreChoice::Chosen: {
            const auto parsed = parseProcessorList(list);
            return parsed.bad.empty() ? processorList(parsed.processors) : list;
        }
        case CoreChoice::All:
            break;
    }
    return {};
}

CoreSet resolveSpecCores(const CpuTopology& topology, const std::string& spec_cores) {
    if (spec_cores.empty()) return {};
    if (spec_cores == "p") return resolveCores(topology, CoreChoice::Performance, {});
    if (spec_cores == "e") return resolveCores(topology, CoreChoice::Efficiency, {});
    return resolveCores(topology, CoreChoice::Chosen, spec_cores);
}

std::string coresLabel(const std::string& spec_cores) {
    if (spec_cores.empty()) return {};
    if (spec_cores == "p") return TR("P-cores");
    if (spec_cores == "e") return TR("E-cores");
    return trf("processors {}", spec_cores);
}

int autoConcurrency(const CpuTopology& topology, const CoreSet& set, bool fixed_nodes) {
    if (set.whole) return topology.defaultConcurrency(fixed_nodes);
    return std::max(1, fixed_nodes ? set.threads : set.cores);
}

int maxConcurrency(const CpuTopology& topology, const CoreSet& set) {
    return set.whole ? std::max(1, topology.logical) : std::max(1, set.threads);
}

std::string restrictProcess(int64_t pid, const CoreSet& set) {
#ifdef __APPLE__
    if (!set.background) return {};
    // 0 is this process.
    if (setpriority(PRIO_DARWIN_PROCESS, static_cast<id_t>(pid), PRIO_DARWIN_BG) != 0) return std::strerror(errno);
    return {};
#elif defined(_WIN32)
    if (set.whole || set.processors.empty()) return {};
    // A process stays within one group of 64 processors: the group that has the most of the set.
    std::map<int, int> per_group;
    for (const int p : set.processors) ++per_group[p / 64];
    const int group = std::max_element(per_group.begin(), per_group.end(), [](const auto& a, const auto& b) {
                          return a.second < b.second;
                      })->first;
    DWORD_PTR mask  = 0;
    for (const int p : set.processors) {
        if (p / 64 == group) mask |= DWORD_PTR{1} << (p % 64);
    }
    HANDLE process = pid == 0 ? GetCurrentProcess()
                              : OpenProcess(PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                            static_cast<DWORD>(pid));
    if (!process) return fmt::format("cannot open the process (error {})", GetLastError());
    const bool done  = SetProcessAffinityMask(process, mask) != 0;
    const auto error = GetLastError();
    if (pid != 0) CloseHandle(process);
    if (!done) return fmt::format("error {}", error);
    if (per_group.size() > 1) {
        return trf("Windows keeps a program within one group of 64 processors: the engines use those of group {} only.",
                   group);
    }
    return {};
#else
    if (set.whole || set.processors.empty()) return {};
    cpu_set_t mask;
    CPU_ZERO(&mask);
    for (const int p : set.processors) {
        if (p >= 0 && p < CPU_SETSIZE) CPU_SET(p, &mask);
    }
    // Every thread it has; those it starts later inherit their starter's.
    const auto who = pid == 0 ? static_cast<int64_t>(getpid()) : pid;
    std::error_code ec;
    int done = 0, error = 0;
    for (const auto& entry : std::filesystem::directory_iterator("/proc/" + std::to_string(who) + "/task", ec)) {
        const auto name = entry.path().filename().string();
        if (name.empty() || !std::all_of(name.begin(), name.end(), [](char c) { return c >= '0' && c <= '9'; }))
            continue;
        if (sched_setaffinity(static_cast<pid_t>(std::stol(name)), sizeof(mask), &mask) == 0)
            ++done;
        else
            error = errno;
    }
    if (done > 0) return {};
    if (sched_setaffinity(static_cast<pid_t>(who), sizeof(mask), &mask) == 0) return {};
    return std::strerror(error ? error : errno);
#endif
}

BackgroundEngines::BackgroundEngines() {
#ifdef __APPLE__
    thread_ = std::thread([this] {
        std::set<int> done;
        while (!stop_) {
            std::set<int> listed;
            fastchess::process_list.lock();
            for (const auto& p : fastchess::process_list) listed.insert(p.identifier);
            fastchess::process_list.unlock();
            for (const int pid : listed) {
                if (done.insert(pid).second) setpriority(PRIO_DARWIN_PROCESS, static_cast<id_t>(pid), PRIO_DARWIN_BG);
            }
            // A number no longer listed may come back for another process.
            for (auto it = done.begin(); it != done.end();) it = listed.count(*it) ? std::next(it) : done.erase(it);
            for (int i = 0; i < 5 && !stop_; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    });
#endif
}

BackgroundEngines::~BackgroundEngines() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

namespace {
std::mutex outside_mutex;
CoreSet outside;
}  // namespace

void setOutsideCores(const CoreSet& set) {
    std::lock_guard lock(outside_mutex);
    outside = set;
}

CoreSet outsideCores() {
    std::lock_guard lock(outside_mutex);
    return outside;
}

const char* outsideCoresText() {
    return TR(
        "The engine console, the suites, and the analysis and games of the Board page. An engine already "
        "running keeps its cores.");
}

}  // namespace fcg
