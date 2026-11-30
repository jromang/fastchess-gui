#pragma once

// Which processors the engines may use (fastchess-gui #181): a tournament's choice, in its Concurrency section, and
// the one of the engines started outside tournaments, in Settings. A choice is resolved on the machine at hand, then
// applied to a process, whose children inherit it.

#include <atomic>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "topology.hpp"

namespace fcg {

enum class CoreChoice { All, Performance, Efficiency, Chosen };

// As the setup and the settings keep it: "all", "p", "e", "chosen"; anything else is All.
[[nodiscard]] std::string coreChoiceName(CoreChoice choice);
[[nodiscard]] CoreChoice coreChoiceFrom(std::string_view name);

// taskset -c's processor list ("0-7,16-23", spaces allowed). `bad`: the first part that is neither a number nor a
// range, empty when there is none.
struct ProcessorList {
    std::set<int> processors;
    std::string bad;
};
[[nodiscard]] ProcessorList parseProcessorList(std::string_view text);
[[nodiscard]] std::string processorList(const std::set<int>& processors);

// What a choice gives on a machine.
struct CoreSet {
    bool whole      = true;   // every processor: nothing to restrict
    bool background = false;  // macOS: the efficiency cores, by the background policy (taskpolicy -b)
    // The processors, the first thread of each core first, then the second ones: CPU affinity pins the games to them
    // in this order, one core each before any core gets two games.
    std::vector<int> processors;
    int cores   = 0;   // physical cores among them (macOS: its efficiency cores)
    int threads = 0;   // hardware threads among them
    std::string note;  // why the choice is not followed as made, here; empty when it is
};
[[nodiscard]] CoreSet resolveCores(const CpuTopology& topology, CoreChoice choice, const std::string& list);

// A tournament keeps its choice as one string: "" for every core, "p", "e", or a processor list.
[[nodiscard]] std::string specCores(CoreChoice choice, const std::string& list);
[[nodiscard]] CoreSet resolveSpecCores(const CpuTopology& topology, const std::string& spec_cores);
// The words of a tournament's line: "P-cores", "E-cores", "processors 0-7"; empty for every core.
[[nodiscard]] std::string coresLabel(const std::string& spec_cores);

// The automatic concurrency on a set: the topology's rule on every core; on some cores, one game per core chosen
// with a clock (the program and the system keep the others), one per thread chosen at fixed nodes or depth.
[[nodiscard]] int autoConcurrency(const CpuTopology& topology, const CoreSet& set, bool fixed_nodes);
// The most games at a time: the threads chosen.
[[nodiscard]] int maxConcurrency(const CpuTopology& topology, const CoreSet& set);

// Keeps a running process on a set: on Linux every thread's affinity, on Windows the process's affinity mask, on
// macOS the background policy. 0: this process. The children it starts afterwards inherit it. Empty when done, or
// why not.
[[nodiscard]] std::string restrictProcess(int64_t pid, const CoreSet& set);

// macOS: keeps in the background every engine this process starts through fastchess, while it lives. The policy a
// process sets on itself does not show on its children from outside: each engine gets its own, found on fastchess'
// list of processes four times a second. Elsewhere it does nothing (the children inherit the affinity).
class BackgroundEngines {
   public:
    BackgroundEngines();
    ~BackgroundEngines();
    BackgroundEngines(const BackgroundEngines&)            = delete;
    BackgroundEngines& operator=(const BackgroundEngines&) = delete;

   private:
    std::atomic_bool stop_{false};
    std::thread thread_;
};

// The engines started outside tournaments (the console, the suites, the Board page): the window sets it from
// Settings, and each engine takes it as it starts.
void setOutsideCores(const CoreSet& set);
[[nodiscard]] CoreSet outsideCores();
// The engines Settings' choice covers, as Settings says it under the choice.
[[nodiscard]] const char* outsideCoresText();

}  // namespace fcg
