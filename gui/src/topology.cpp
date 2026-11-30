#include "topology.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <thread>

#include <fmt/format.h>

#include "cores.hpp"

#ifdef _WIN32
#    include <windows.h>
#elif defined(__APPLE__)
#    include <sys/sysctl.h>
#    include <sys/types.h>
#else
#    include <sched.h>
#endif

namespace fcg {

namespace fs = std::filesystem;

int CpuTopology::count(CoreClass kind) const noexcept {
    return static_cast<int>(
        std::count_if(cores.begin(), cores.end(), [&](const CpuCore& c) { return c.kind == kind; }));
}

std::vector<int> CpuTopology::processors() const {
    std::vector<int> out;
    for (const auto& c : cores) out.insert(out.end(), c.processors.begin(), c.processors.end());
    std::sort(out.begin(), out.end());
    return out;
}

CpuTopology topologyFromCores(const std::vector<std::pair<int, int>>& package_core) {
    CpuTopology topology;
    if (package_core.empty()) return topology;

    const std::set<std::pair<int, int>> cores(package_core.begin(), package_core.end());

    topology.logical  = static_cast<int>(package_core.size());
    topology.physical = static_cast<int>(cores.size());
    return topology;
}

std::string cacheLabel(uint64_t bytes, int level) {
    const auto mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (mb >= 1) return fmt::format("{:g} MB L{}", std::round(mb * 10) / 10, level);
    return fmt::format("{} KB L{}", bytes / 1024, level);
}

namespace {

std::string readLine(const fs::path& path) {
    std::ifstream file(path);
    std::string line;
    std::getline(file, line);
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return line;
}

int readInt(const fs::path& path) {
    const auto text = readLine(path);
    try {
        return text.empty() ? -1 : std::stoi(text);
    } catch (...) {
        return -1;
    }
}

// "32768K", "8M", or bytes.
uint64_t readSize(const fs::path& path) {
    const auto text = readLine(path);
    if (text.empty()) return 0;
    try {
        std::size_t used = 0;
        const auto n     = std::stoull(text, &used);
        const char unit  = used < text.size() ? text[used] : ' ';
        return unit == 'K' ? n * 1024 : unit == 'M' ? n * 1024 * 1024 : unit == 'G' ? n * 1024 * 1024 * 1024 : n;
    } catch (...) {
        return 0;
    }
}

std::set<int> readList(const fs::path& path) {
    std::error_code ec;
    if (!fs::exists(path, ec)) return {};
    return parseProcessorList(readLine(path)).processors;
}

CpuTopology fallback() {
    CpuTopology topology;
    topology.logical  = std::max(1u, std::thread::hardware_concurrency());
    topology.physical = topology.logical;
    return topology;
}

}  // namespace

CpuTopology topologyFromSysfs(const fs::path& sys, const std::vector<int>& processors) {
    const auto cpu = sys / "devices" / "system" / "cpu";

    // Physical cores, by (package, core id), in the order of their first processor.
    std::map<std::pair<int, int>, std::size_t> index;
    std::vector<CpuCore> cores;
    std::vector<std::pair<int, int>> package_core;
    for (const int p : processors) {
        const auto base   = cpu / ("cpu" + std::to_string(p)) / "topology";
        const int package = readInt(base / "physical_package_id");
        const int core_id = readInt(base / "core_id");
        // Without topology information, every processor is a core of its own.
        const std::pair<int, int> key{package, core_id < 0 ? 100000 + p : core_id};
        package_core.push_back(key);
        const auto [at, added] = index.emplace(key, cores.size());
        if (added) cores.emplace_back();
        cores[at->second].processors.push_back(p);
    }
    auto topology = topologyFromCores(package_core);
    if (cores.empty()) return topology;

    // The kinds: Intel's lists, or the capacities.
    const auto big    = readList(sys / "devices" / "cpu_core" / "cpus");
    const auto little = readList(sys / "devices" / "cpu_atom" / "cpus");
    if (!big.empty() && !little.empty()) {
        for (auto& c : cores) {
            const int first = c.processors.front();
            c.kind          = little.count(first) ? CoreClass::Efficiency
                              : big.count(first)  ? CoreClass::Performance
                                                  : CoreClass::Same;
        }
    } else {
        std::vector<int> capacity;
        for (const auto& c : cores)
            capacity.push_back(readInt(cpu / ("cpu" + std::to_string(c.processors.front())) / "cpu_capacity"));
        const auto [low, high] = std::minmax_element(capacity.begin(), capacity.end());
        if (*low > 0 && *low != *high) {
            for (std::size_t i = 0; i < cores.size(); ++i) {
                cores[i].kind = capacity[i] == *low ? CoreClass::Efficiency : CoreClass::Performance;
            }
        }
    }

    // The groups: the processors that share a level 3 cache.
    std::map<std::string, int> groups;
    for (auto& c : cores) {
        const auto cache = cpu / ("cpu" + std::to_string(c.processors.front())) / "cache";
        for (int i = 0; i < 10; ++i) {
            const auto dir = cache / ("index" + std::to_string(i));
            if (readInt(dir / "level") != 3) continue;
            const auto shared      = readLine(dir / "shared_cpu_list");
            const auto [at, added] = groups.emplace(shared, static_cast<int>(topology.caches.size()));
            if (added) topology.caches.push_back(cacheLabel(readSize(dir / "size"), 3));
            c.cache = at->second;
            break;
        }
    }
    topology.cores = std::move(cores);
    return topology;
}

namespace {

#ifdef _WIN32

CpuTopology detect() {
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
    if (length == 0) return fallback();

    std::vector<char> buffer(length);
    auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data());
    if (!GetLogicalProcessorInformationEx(RelationAll, info, &length)) return fallback();

    const auto bits = [](const GROUP_AFFINITY& mask) {
        std::vector<int> out;
        for (int b = 0; b < 64; ++b) {
            if (mask.Mask & (KAFFINITY{1} << b)) out.push_back(static_cast<int>(mask.Group) * 64 + b);
        }
        return out;
    };

    std::vector<std::pair<int, int>> package_core;
    std::vector<CpuCore> cores;
    std::vector<int> classes;
    struct Cache {
        std::vector<int> processors;
        uint64_t size = 0;
    };
    std::vector<Cache> caches;
    for (DWORD offset = 0; offset < length;) {
        auto* entry = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset);
        if (entry->Relationship == RelationProcessorCore) {
            CpuCore core;
            for (WORD g = 0; g < entry->Processor.GroupCount; ++g) {
                for (const int p : bits(entry->Processor.GroupMask[g])) {
                    core.processors.push_back(p);
                    package_core.emplace_back(0, static_cast<int>(cores.size()));
                }
            }
            if (!core.processors.empty()) {
                // EfficiencyClass, the byte after Flags: older headers call it Reserved[0].
                classes.push_back(reinterpret_cast<const BYTE*>(&entry->Processor)[1]);
                cores.push_back(std::move(core));
            }
        } else if (entry->Relationship == RelationCache && entry->Cache.Level == 3) {
            caches.push_back({bits(entry->Cache.GroupMask), entry->Cache.CacheSize});
        }
        offset += entry->Size;
    }
    if (cores.empty()) return fallback();

    auto topology = topologyFromCores(package_core);
    // A higher efficiency class is a faster core: the lowest is the E-cores'.
    const auto [low, high] = std::minmax_element(classes.begin(), classes.end());
    for (std::size_t i = 0; i < cores.size(); ++i) {
        if (*low != *high) cores[i].kind = classes[i] == *low ? CoreClass::Efficiency : CoreClass::Performance;
        for (std::size_t c = 0; c < caches.size(); ++c) {
            const auto& in = caches[c].processors;
            if (std::find(in.begin(), in.end(), cores[i].processors.front()) != in.end())
                cores[i].cache = static_cast<int>(c);
        }
    }
    for (const auto& c : caches) topology.caches.push_back(cacheLabel(c.size, 3));
    std::sort(cores.begin(), cores.end(),
              [](const CpuCore& a, const CpuCore& b) { return a.processors.front() < b.processors.front(); });
    topology.cores = std::move(cores);
    return topology;
}

#elif defined(__APPLE__)

int sysctlInt(const char* name) {
    int value          = 0;
    std::size_t length = sizeof(value);
    return sysctlbyname(name, &value, &length, nullptr, 0) == 0 ? value : -1;
}

CpuTopology detect() {
    // Apple silicon has one hardware thread per core, Intel Macs two.
    const int logical  = sysctlInt("hw.logicalcpu");
    const int physical = sysctlInt("hw.physicalcpu");
    if (logical <= 0 || physical <= 0) return fallback();
    CpuTopology topology;
    topology.logical  = logical;
    topology.physical = physical;
    // Apple silicon: level 0 the performance cores, level 1 the efficiency cores. macOS numbers no processor.
    if (sysctlInt("hw.nperflevels") >= 2) {
        const int p = sysctlInt("hw.perflevel0.physicalcpu");
        const int e = sysctlInt("hw.perflevel1.physicalcpu");
        if (p > 0 && e > 0) {
            for (int i = 0; i < e; ++i) topology.cores.push_back({{}, CoreClass::Efficiency, 0});
            for (int i = 0; i < p; ++i) topology.cores.push_back({{}, CoreClass::Performance, 0});
        }
    }
    return topology;
}

#else

CpuTopology detect() {
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) != 0) return fallback();

    std::vector<int> processors;
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if (CPU_ISSET(cpu, &set)) processors.push_back(cpu);
    }
    if (processors.empty()) return fallback();
    return topologyFromSysfs("/sys", processors);
}

#endif

}  // namespace

CpuTopology detectTopology() {
    auto topology = detect();

    // fastchess rejects a concurrency above hardware_concurrency(), so never offer more.
    const int hw      = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    topology.logical  = std::clamp(topology.logical, 1, hw);
    topology.physical = std::clamp(topology.physical, 1, topology.logical);
    return topology;
}

}  // namespace fcg
