#pragma once

// A new version of fastchess-gui as the window follows it (#233, view_update.cpp): what is under way, and what main()
// does once the window is closed.

#include <atomic>
#include <future>
#include <optional>
#include <string>
#include <vector>

#include "self_update.hpp"

namespace fcg {

// Where the version coming is, which the notice shows.
enum class UpdateStage {
    None,
    Offered,       // known, nothing done yet
    Downloading,   // or being checked and unpacked
    Failed,        // the download, or the check
    Ready,         // installed when the program closes
    Installed,     // this version is new here
    NotInstalled,  // the install failed, everything as it was
};

// What main() does with the program's files once the window is closed.
struct UpdateAtQuit {
    bool install = false;
    bool back    = false;  // the version before, rather
    bool restart = false;
    update::Place place;
};

struct ProgramUpdate {
    ~ProgramUpdate();

    update::Place place;
    update::State state;              // as state.json has it
    update::InUse* in_use = nullptr;  // main()'s
    // The version being prepared.
    std::string version;
    bool by_hand = false;  // cancelled: it does not begin by itself again in this session
    bool forget  = false;  // cancelled: what came is deleted once the task has stopped
    std::optional<update::Prepared> failed;
    DownloadProgress progress;
    std::atomic<bool> cancel{false};
    // Whether another process of this program runs, asked every two seconds.
    bool alone        = true;
    double alone_next = 0;
    double back_until = 0;  // "Go back" clicked once: a second click before then does it
    UpdateAtQuit at_quit;
    // Its notes, read once.
    bool notes_open = false;
    std::future<update::Prepared> job;  // last: it uses the members above
};

}  // namespace fcg
