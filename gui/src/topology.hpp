#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fcg {

// The kind of a core on a machine with two kinds (Intel's P-cores and E-cores, Apple's performance and efficiency
// cores, ARM's big and LITTLE); Same on the others.
enum class CoreClass { Same, Performance, Efficiency };

// A physical core: its processors, the numbers the system gives its hardware threads (as taskset -c, start /affinity
// and fastchess' CPU affinity count them), its kind, and its group by the last-level cache it shares.
struct CpuCore {
    std::vector<int> processors;  // empty on macOS, which does not number them for programs
    CoreClass kind = CoreClass::Same;
    int cache      = 0;  // its group in CpuTopology::caches
};

// Processor counts of the machine the GUI runs on, measured at startup.
struct CpuTopology {
    int logical  = 1;  // hardware threads the process may use
    int physical = 1;  // distinct cores among them

    // Each physical core, by its first processor; empty when the system does not say.
    std::vector<CpuCore> cores;
    // The cores' groups by the last-level cache they share, as "96 MB L3"; empty when unknown.
    std::vector<std::string> caches;

    // Default concurrency: every hardware thread at fixed nodes, since SMT does not change a node count;
    // one game per physical core minus one with a clock, since SMT siblings slow each other down.
    [[nodiscard]] int defaultConcurrency(bool fixed_nodes) const noexcept {
        if (fixed_nodes) return logical;
        return physical > 1 ? physical - 1 : 1;
    }

    [[nodiscard]] int count(CoreClass kind) const noexcept;
    // P-cores and E-cores, or their like.
    [[nodiscard]] bool hybrid() const noexcept {
        return count(CoreClass::Performance) > 0 && count(CoreClass::Efficiency) > 0;
    }
    // Every processor, in order.
    [[nodiscard]] std::vector<int> processors() const;
};

// Whether a game can be pinned to a processor (CPU affinity): not on macOS, which has no such thing, and where
// fastchess ignores it. The setting is hidden there, and never given to a tournament.
#ifdef __APPLE__
inline constexpr bool AFFINITY_SUPPORTED = false;
#else
inline constexpr bool AFFINITY_SUPPORTED = true;
#endif

// Builds a topology from (package id, core id) pairs, one per logical processor.
[[nodiscard]] CpuTopology topologyFromCores(const std::vector<std::pair<int, int>>& package_core);

// Linux: the topology of `processors` as the files under `sys` (/sys) tell it. The kinds come from
// devices/cpu_core/cpus and devices/cpu_atom/cpus (Intel), or else from each processor's cpu_capacity (ARM: the
// lowest is the efficiency cores'); the groups from the level 3 cache each processor shares.
[[nodiscard]] CpuTopology topologyFromSysfs(const std::filesystem::path& sys, const std::vector<int>& processors);

// A cache's size as Linux writes it ("32768K") or in bytes, said as people do: "32 MB L3".
[[nodiscard]] std::string cacheLabel(uint64_t bytes, int level);

// Queries the operating system.
[[nodiscard]] CpuTopology detectTopology();

}  // namespace fcg
