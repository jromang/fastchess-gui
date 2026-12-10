#pragma once

// Keeps the machine from going to sleep for want of a user while a KeepAwake lives (#209): a tournament plays on
// through the night. The display still goes dark and the screen saver still starts, as with any other program, and a
// sleep the user asks for (the lid, the menu) still happens. The system is asked once, by the first KeepAwake, and let
// go of by the last:
// - macOS: an IOKit assertion, PreventUserIdleSystemSleep (`pmset -g assertions` lists it);
// - Windows: a power request, SystemRequired (`powercfg /requests`);
// - Linux: the desktop's power manager, through D-Bus: org.freedesktop.PowerManagement (KDE Plasma, Xfce, LXQt), else
//   GNOME's session manager. libdbus is loaded when it is needed; without it, or without either service, nothing is
//   asked.
// With FCG_NO_KEEP_AWAKE in the environment nothing is asked: the tests set it, so that their tournaments leave the
// machine they run on be.

#include <functional>
#include <string>

namespace fcg {

class KeepAwake {
   public:
    // `why` is what the system shows of it: a sentence, translated.
    explicit KeepAwake(const std::string& why);
    ~KeepAwake();
    KeepAwake(const KeepAwake&)            = delete;
    KeepAwake& operator=(const KeepAwake&) = delete;
};

// How the system is asked: `hold` asks it (false when it was not asked), `release` lets it go after a hold that
// returned true. Called under a lock, one at a time.
struct KeepAwakeSystem {
    std::function<bool(const std::string& why)> hold;
    std::function<void()> release;
};

// Replaces how the system is asked, for the tests (empty: the system's own way again); returns the one before. Only
// while no KeepAwake lives.
KeepAwakeSystem setKeepAwakeSystem(KeepAwakeSystem system);

// Whether the system is asked now: a KeepAwake lives, and asking it worked.
[[nodiscard]] bool keptAwake();

}  // namespace fcg
