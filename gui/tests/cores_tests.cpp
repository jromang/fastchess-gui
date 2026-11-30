// The processors the engines may use (fastchess-gui #181): the processor lists, the machine's cores as the system
// tells them, a choice resolved on a machine, the automatic concurrency on it, and a process kept on a set.

#include <doctest/doctest.hpp>

#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>
#include <vector>

#include <core/globals/globals.hpp>
#ifdef __APPLE__
#    include <engine/process/process_posix.hpp>  // fastchess::process_list
#endif
#include <json.hpp>
#include <tour/model.hpp>

#include "cores.hpp"
#include "model.hpp"
#include "run.hpp"
#include "setup_checks.hpp"
#include "topology.hpp"

#ifdef __linux__
#    include <sched.h>
#    include <signal.h>
#    include <spawn.h>
#    include <sys/wait.h>
#    include <unistd.h>
extern char** environ;
#elif defined(__APPLE__)
#    include <libproc.h>
#    include <signal.h>
#    include <spawn.h>
#    include <sys/proc_info.h>
#    include <sys/resource.h>
#    include <sys/wait.h>
#    include <unistd.h>
extern char** environ;
#elif defined(_WIN32)
#    include <windows.h>
#endif

using namespace fcg;
namespace fs = std::filesystem;

namespace {

// A /sys of our own: each file written with its line.
class FakeSys {
   public:
    explicit FakeSys(const std::string& name) : root_(fs::temp_directory_path() / ("fcg-tests-sysfs-" + name)) {
        fs::remove_all(root_);
    }
    ~FakeSys() {
        std::error_code ec;
        fs::remove_all(root_, ec);
    }
    void write(const std::string& path, const std::string& line) const {
        const auto file = root_ / path;
        fs::create_directories(file.parent_path());
        std::ofstream(file) << line << "\n";
    }
    void processor(int p, int core, int package = 0) const {
        const auto base = "devices/system/cpu/cpu" + std::to_string(p) + "/topology/";
        write(base + "physical_package_id", std::to_string(package));
        write(base + "core_id", std::to_string(core));
    }
    void l3(int p, const std::string& shared, const std::string& size) const {
        const auto base = "devices/system/cpu/cpu" + std::to_string(p) + "/cache/";
        write(base + "index0/level", "1");
        write(base + "index3/level", "3");
        write(base + "index3/shared_cpu_list", shared);
        write(base + "index3/size", size);
    }
    [[nodiscard]] const fs::path& root() const { return root_; }

   private:
    fs::path root_;
};

std::vector<int> range(int from, int to) {
    std::vector<int> out(static_cast<std::size_t>(to - from));
    std::iota(out.begin(), out.end(), from);
    return out;
}

// An Intel Core i7-13700K: 8 P-cores with two threads each (0-15), 8 E-cores (16-23), one L3.
CpuTopology intel() {
    static const auto topology = [] {
        FakeSys sys("intel");
        for (int p = 0; p < 16; ++p) sys.processor(p, p / 2 * 4);
        for (int p = 16; p < 24; ++p) sys.processor(p, 32 + p);
        for (int p = 0; p < 24; ++p) sys.l3(p, "0-23", "30720K");
        sys.write("devices/cpu_core/cpus", "0-15");
        sys.write("devices/cpu_atom/cpus", "16-23");
        return topologyFromSysfs(sys.root(), range(0, 24));
    }();
    return topology;
}

// An AMD Ryzen 9 9950X3D: 16 cores of one kind, core i on processors i and i + 16; the first eight share 96 MB of
// L3, the others 32 MB.
CpuTopology ryzen() {
    static const auto topology = [] {
        FakeSys sys("ryzen");
        for (int p = 0; p < 32; ++p) {
            sys.processor(p, p % 16);
            const bool first = p % 16 < 8;
            sys.l3(p, first ? "0-7,16-23" : "8-15,24-31", first ? "98304K" : "32768K");
        }
        return topologyFromSysfs(sys.root(), range(0, 32));
    }();
    return topology;
}

}  // namespace

TEST_CASE("cores: processor lists written and read as taskset -c does") {
    CHECK(parseProcessorList("0-7,16-23").processors.size() == 16);
    CHECK(processorList(parseProcessorList(" 16-23 , 0-7 ").processors) == "0-7,16-23");
    CHECK(processorList(parseProcessorList("7-5,3").processors) == "3,5-7");
    CHECK(processorList(parseProcessorList("1,2,3,5").processors) == "1-3,5");
    CHECK(parseProcessorList("").processors.empty());
    CHECK(parseProcessorList("0-3,x,1-").bad == "x");
    CHECK(parseProcessorList("0-3,x,1-").processors.size() == 4);
    CHECK(parseProcessorList("2-").bad == "2-");
    CHECK(processorList({}).empty());
}

TEST_CASE("cores: the machine's cores, their kinds and their caches, from /sys") {
    SUBCASE("Intel: P-cores and E-cores from cpu_core and cpu_atom") {
        const auto t = intel();
        CHECK(t.logical == 24);
        CHECK(t.physical == 16);
        CHECK(t.hybrid());
        CHECK(t.count(CoreClass::Performance) == 8);
        CHECK(t.count(CoreClass::Efficiency) == 8);
        REQUIRE(t.cores.size() == 16);
        CHECK(t.cores[0].processors == std::vector<int>{0, 1});
        CHECK(t.cores[8].processors == std::vector<int>{16});
        CHECK(t.cores[8].kind == CoreClass::Efficiency);
        CHECK(t.caches == std::vector<std::string>{"30 MB L3"});
    }
    SUBCASE("AMD with two caches: one kind, two groups") {
        const auto t = ryzen();
        CHECK(t.logical == 32);
        CHECK(t.physical == 16);
        CHECK_FALSE(t.hybrid());
        CHECK(t.caches == std::vector<std::string>{"96 MB L3", "32 MB L3"});
        CHECK(t.cores[0].processors == std::vector<int>{0, 16});
        CHECK(t.cores[0].cache == 0);
        CHECK(t.cores[15].cache == 1);
    }
    SUBCASE("ARM: the lowest capacity is the efficiency cores'") {
        FakeSys sys("arm");
        for (int p = 0; p < 8; ++p) {
            sys.processor(p, p);
            sys.write("devices/system/cpu/cpu" + std::to_string(p) + "/cpu_capacity", p < 4 ? "446" : "1024");
        }
        const auto t = topologyFromSysfs(sys.root(), range(0, 8));
        CHECK(t.hybrid());
        CHECK(t.cores[0].kind == CoreClass::Efficiency);
        CHECK(t.cores[7].kind == CoreClass::Performance);
        CHECK(t.caches.empty());
    }
    SUBCASE("without the files: every processor a core of its own, all alike") {
        FakeSys sys("bare");
        const auto t = topologyFromSysfs(sys.root(), {0, 1, 2, 3});
        CHECK(t.logical == 4);
        CHECK(t.physical == 4);
        CHECK_FALSE(t.hybrid());
        CHECK(t.cores.size() == 4);
    }
    CHECK(cacheLabel(32768 * 1024ULL, 3) == "32 MB L3");
    CHECK(cacheLabel(512 * 1024ULL, 2) == "512 KB L2");
}

TEST_CASE("cores: a choice resolved on a machine, the first thread of each core first") {
    const auto t = intel();
    CHECK(resolveCores(t, CoreChoice::All, "").whole);

#ifndef __APPLE__
    const auto p = resolveCores(t, CoreChoice::Performance, "");
    CHECK_FALSE(p.whole);
    CHECK(p.note.empty());
    CHECK(p.cores == 8);
    CHECK(p.threads == 16);
    CHECK(p.processors == std::vector<int>{0, 2, 4, 6, 8, 10, 12, 14, 1, 3, 5, 7, 9, 11, 13, 15});

    const auto e = resolveCores(t, CoreChoice::Efficiency, "");
    CHECK(e.cores == 8);
    CHECK(e.threads == 8);
    CHECK(e.processors == range(16, 24));

    // The CCD with the large cache of a Ryzen.
    const auto ccd = resolveCores(ryzen(), CoreChoice::Chosen, "0-7,16-23");
    CHECK(ccd.cores == 8);
    CHECK(ccd.threads == 16);
    CHECK(ccd.processors.front() == 0);
    CHECK(ccd.processors[8] == 16);

    // One thread of a core: the core counts.
    const auto half = resolveCores(t, CoreChoice::Chosen, "0,2,3");
    CHECK(half.cores == 2);
    CHECK(half.threads == 3);
    CHECK(half.processors == std::vector<int>{0, 2, 3});

    // Every processor: nothing to restrict.
    CHECK(resolveCores(t, CoreChoice::Chosen, "0-23").whole);

    // What the machine does not have is said, and the engines use what it has.
    const auto missing = resolveCores(t, CoreChoice::Chosen, "0-3,40");
    CHECK(missing.processors.size() == 4);
    CHECK(missing.note.find("40") != std::string::npos);
    CHECK(missing.note.find("0-23") != std::string::npos);
    const auto none = resolveCores(t, CoreChoice::Chosen, "40-41");
    CHECK(none.whole);
    CHECK_FALSE(none.note.empty());
    const auto bad = resolveCores(t, CoreChoice::Chosen, "0-3,x");
    CHECK(bad.whole);
    CHECK(bad.note.find("“x”") != std::string::npos);
    CHECK_FALSE(resolveCores(t, CoreChoice::Chosen, "").note.empty());
#endif

    // P-cores on a machine with one kind of core: every core, and why.
    const auto one_kind = resolveCores(ryzen(), CoreChoice::Performance, "");
    CHECK(one_kind.whole);
    CHECK_FALSE(one_kind.note.empty());
}

TEST_CASE("cores: the automatic concurrency follows the cores chosen") {
    const auto t = intel();
    // Every core: the rule of before.
    CHECK(autoConcurrency(t, {}, false) == 15);
    CHECK(autoConcurrency(t, {}, true) == 24);
    CHECK(maxConcurrency(t, {}) == 24);
#ifndef __APPLE__
    // Some cores: one game per core chosen with a clock, per thread at fixed nodes; no more than their threads.
    const auto p = resolveCores(t, CoreChoice::Performance, "");
    CHECK(autoConcurrency(t, p, false) == 8);
    CHECK(autoConcurrency(t, p, true) == 16);
    CHECK(maxConcurrency(t, p) == 16);

    MatchSetup setup;
    setup.limit = LimitKind::Time;
    setup.cores = "e";
    CHECK(setupConcurrency(setup, t) == 8);
    setup.concurrency_auto = false;
    setup.concurrency      = 20;
    CHECK(setupConcurrency(setup, t) == 8);  // within the threads chosen
    // On a machine of Settings, which has its own cores: this computer's choice is not used.
    setup.machine          = "m1";
    setup.concurrency_auto = true;
    CHECK(setupCores(setup, t).whole);
    CHECK(setupConcurrency(setup, t) == 15);
#endif
}

TEST_CASE("cores: the choice as a tournament and a setup keep it") {
    CHECK(specCores(CoreChoice::All, "0-3").empty());
    CHECK(specCores(CoreChoice::Performance, "") == "p");
    CHECK(specCores(CoreChoice::Efficiency, "") == "e");
    CHECK(specCores(CoreChoice::Chosen, " 16-23, 0-7") == "0-7,16-23");
    CHECK(coresLabel("").empty());
    CHECK(coresLabel("p") == "P-cores");
    CHECK(coresLabel("0-7") == "processors 0-7");
    CHECK(resolveSpecCores(intel(), "").whole);
#ifndef __APPLE__
    CHECK(resolveSpecCores(intel(), "e").processors == range(16, 24));
    CHECK(resolveSpecCores(intel(), "0-3").threads == 4);
#endif
    CHECK(coreChoiceFrom(coreChoiceName(CoreChoice::Chosen)) == CoreChoice::Chosen);
    CHECK(coreChoiceFrom("anything") == CoreChoice::All);

    // The tournament's spec: written only when some cores are chosen, read back.
    tour::TournamentSpec spec;
    CHECK_FALSE(nlohmann::json(spec).contains("cores"));
    spec.cores = "0-7,16-23";
    CHECK(nlohmann::json(spec).get<tour::TournamentSpec>().cores == "0-7,16-23");

    // The setup: every core by default, and in a setup saved before.
    MatchSetup setup;
    CHECK(setup.cores == "all");
    auto j = nlohmann::json(setup);
    j.erase("cores");
    j.erase("cores_list");
    CHECK(j.get<MatchSetup>().cores == "all");
    setup.cores      = "chosen";
    setup.cores_list = "0-3";
    const auto back  = nlohmann::json(setup).get<MatchSetup>();
    CHECK(back.cores == "chosen");
    CHECK(back.cores_list == "0-3");

    MachineBudget budget;
    CHECK(budget.outside_cores == "all");
}

TEST_CASE("cores: a running process kept on a set, with the engines it starts afterwards") {
#ifdef __linux__
    // A processor this process may use.
    cpu_set_t mine;
    CPU_ZERO(&mine);
    REQUIRE(sched_getaffinity(0, sizeof(mine), &mine) == 0);
    int processor = -1;
    for (int p = 0; p < CPU_SETSIZE && processor < 0; ++p) {
        if (CPU_ISSET(p, &mine)) processor = p;
    }
    REQUIRE(processor >= 0);

    // A shell that starts its child after we kept it on the set: the child inherits it.
    pid_t pid                   = 0;
    const auto child_file       = fs::temp_directory_path() / "fcg-tests-cores-child";
    const std::string file_text = child_file.string();
    const char* full[] = {"sh", "-c", "sleep 0.3; sleep 5 & echo $! > \"$0\"; wait", file_text.c_str(), nullptr};
    fs::remove(child_file);
    REQUIRE(posix_spawnp(&pid, "sh", nullptr, nullptr, const_cast<char**>(full), environ) == 0);

    CoreSet set;
    set.whole      = false;
    set.processors = {processor};
    set.cores = set.threads = 1;
    CHECK(restrictProcess(pid, set).empty());
    cpu_set_t got;
    CPU_ZERO(&got);
    REQUIRE(sched_getaffinity(pid, sizeof(got), &got) == 0);
    CHECK(CPU_COUNT(&got) == 1);
    CHECK(CPU_ISSET(processor, &got));

    // Its child, started after.
    pid_t grandchild = 0;
    for (int i = 0; i < 200 && grandchild == 0; ++i) {
        std::ifstream in(child_file);
        in >> grandchild;
        if (grandchild == 0) usleep(20000);
    }
    REQUIRE(grandchild > 0);
    CPU_ZERO(&got);
    REQUIRE(sched_getaffinity(grandchild, sizeof(got), &got) == 0);
    CHECK(CPU_COUNT(&got) == 1);
    CHECK(CPU_ISSET(processor, &got));

    kill(grandchild, SIGKILL);
    kill(pid, SIGKILL);
    int status = 0;
    waitpid(pid, &status, 0);
    fs::remove(child_file);
#elif defined(__APPLE__)
    // The background policy (taskpolicy -b), given to a running process, as the kernel reports it on the process
    // (ps's flags); a moment may pass before it shows.
    const auto flags = [](pid_t p) -> uint32_t {
        proc_bsdinfo info{};
        return proc_pidinfo(p, PROC_PIDTBSDINFO, 0, &info, PROC_PIDTBSDINFO_SIZE) == PROC_PIDTBSDINFO_SIZE
                   ? info.pbi_flags
                   : 0;
    };
    const auto inBackground = [&](pid_t p) {
        for (int i = 0; i < 1000; ++i) {
            if (flags(p) & (PROC_FLAG_DARWINBG | PROC_FLAG_EXT_DARWINBG)) return true;
            usleep(10000);
        }
        return false;
    };
    pid_t pid          = 0;
    const char* argv[] = {"/bin/sleep", "60", nullptr};
    REQUIRE(posix_spawn(&pid, "/bin/sleep", nullptr, nullptr, const_cast<char**>(argv), environ) == 0);
    CHECK((flags(pid) & (PROC_FLAG_DARWINBG | PROC_FLAG_EXT_DARWINBG)) == 0);
    CoreSet set;
    set.whole      = false;
    set.background = true;
    CHECK(restrictProcess(pid, set).empty());
    CHECK_MESSAGE(inBackground(pid), "flags ", flags(pid));
    kill(pid, SIGKILL);
    int status = 0;
    waitpid(pid, &status, 0);

    // The engines a tournament's process starts, found on fastchess' list: each gets it.
    pid_t engine = 0;
    REQUIRE(posix_spawn(&engine, "/bin/sleep", nullptr, nullptr, const_cast<char**>(argv), environ) == 0);
    fastchess::process_list.push(fastchess::ProcessInformation{engine, -1});
    {
        BackgroundEngines background;
        CHECK_MESSAGE(inBackground(engine), "flags ", flags(engine));
    }
    fastchess::process_list.remove_if(
        [engine](const fastchess::ProcessInformation& p) { return p.identifier == engine; });
    kill(engine, SIGKILL);
    waitpid(engine, &status, 0);
#elif defined(_WIN32)
    // This process kept on the processors of its group it already has: the mask asked is the mask it gets.
    DWORD_PTR process_mask = 0, system_mask = 0;
    REQUIRE(GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask));
    CoreSet set;
    set.whole = false;
    for (int b = 0; b < 64; ++b) {
        if (process_mask & (DWORD_PTR{1} << b)) set.processors.push_back(b);
    }
    CHECK(restrictProcess(0, set).empty());
    DWORD_PTR after = 0;
    REQUIRE(GetProcessAffinityMask(GetCurrentProcess(), &after, &system_mask));
    CHECK(after == process_mask);
#endif
    // Every core: nothing done.
    CHECK(restrictProcess(0, CoreSet{}).empty());
}

TEST_CASE("cores: CPU affinity pins the games among the cores chosen") {
    // fastchess pins each game to one of `affinity_cpus`, in their order (none on macOS).
    const auto here = detectTopology().processors();
    if (!AFFINITY_SUPPORTED || here.size() < 2) return;
    tour::TournamentSpec spec;
    spec.conditions.affinity = true;
    spec.cores               = std::to_string(here.front());
    configureFastchess(spec);
    CHECK(fastchess::config::TournamentConfig->affinity_cpus == std::vector<int>{here.front()});
    // Every core: fastchess takes them all, as before.
    spec.cores.clear();
    configureFastchess(spec);
    CHECK(fastchess::config::TournamentConfig->affinity_cpus.empty());
}
