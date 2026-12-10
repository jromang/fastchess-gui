#include "keep_awake.hpp"

#include <cstdlib>
#include <mutex>
#include <type_traits>
#include <utility>

#ifdef _WIN32
#    include <windows.h>
#elif defined(__APPLE__)
#    include <CoreFoundation/CoreFoundation.h>
#    include <IOKit/pwr_mgt/IOPMLib.h>
#else
#    include <dlfcn.h>

#    include <cstdint>
#endif

namespace fcg {

namespace {

// The name the desktop shows beside the reason (Linux).
[[maybe_unused]] constexpr const char* kProgram = "fastchess-gui";

#ifdef _WIN32

HANDLE g_request = nullptr;

bool holdSystem(const std::string& why) {
    std::wstring reason(MultiByteToWideChar(CP_UTF8, 0, why.c_str(), -1, nullptr, 0), L'\0');
    if (reason.empty()) return false;
    MultiByteToWideChar(CP_UTF8, 0, why.c_str(), -1, reason.data(), static_cast<int>(reason.size()));
    REASON_CONTEXT context{};
    context.Version                   = POWER_REQUEST_CONTEXT_VERSION;
    context.Flags                     = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
    context.Reason.SimpleReasonString = reason.data();
    const HANDLE request              = PowerCreateRequest(&context);
    if (request == INVALID_HANDLE_VALUE) return false;
    if (!PowerSetRequest(request, PowerRequestSystemRequired)) {
        CloseHandle(request);
        return false;
    }
    g_request = request;
    return true;
}

void releaseSystem() {
    PowerClearRequest(g_request, PowerRequestSystemRequired);
    CloseHandle(g_request);
    g_request = nullptr;
}

#elif defined(__APPLE__)

IOPMAssertionID g_assertion = kIOPMNullAssertionID;

bool holdSystem(const std::string& why) {
    const CFStringRef name = CFStringCreateWithCString(kCFAllocatorDefault, why.c_str(), kCFStringEncodingUTF8);
    if (!name) return false;
    const IOReturn r =
        IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleSystemSleep, kIOPMAssertionLevelOn, name, &g_assertion);
    CFRelease(name);
    return r == kIOReturnSuccess;
}

void releaseSystem() {
    IOPMAssertionRelease(g_assertion);
    g_assertion = kIOPMNullAssertionID;
}

#else

// libdbus, loaded when first needed as SDL loads it: no build dependency, and a system without it runs all the same.
// Its errors are not read (a null DBusError* is allowed): a call that fails asks nothing.
struct DBus {
    using Bool                    = uint32_t;
    static constexpr int kSession = 0;  // DBUS_BUS_SESSION
    static constexpr int kString  = 's';
    static constexpr int kUint32  = 'u';
    static constexpr int kEnd     = 0;  // DBUS_TYPE_INVALID

    Bool (*threads_init_default)();
    void* (*bus_get_private)(int, void*);
    void (*set_exit_on_disconnect)(void*, Bool);
    void* (*new_method_call)(const char*, const char*, const char*, const char*);
    Bool (*append_args)(void*, int, ...);
    void* (*send_with_reply_and_block)(void*, void*, int, void*);
    Bool (*get_args)(void*, void*, int, ...);
    void (*message_unref)(void*);
    void (*connection_close)(void*);
    void (*connection_unref)(void*);

    // Loads it once; false without it.
    static DBus* get() {
        static DBus* dbus = []() -> DBus* {
            void* lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
            if (!lib) return nullptr;
            auto* d    = new DBus{};
            bool found = true;
            auto take  = [&](auto& fn, const char* name) {
                fn    = reinterpret_cast<std::remove_reference_t<decltype(fn)> >(dlsym(lib, name));
                found = found && fn != nullptr;
            };
            take(d->threads_init_default, "dbus_threads_init_default");
            take(d->bus_get_private, "dbus_bus_get_private");
            take(d->set_exit_on_disconnect, "dbus_connection_set_exit_on_disconnect");
            take(d->new_method_call, "dbus_message_new_method_call");
            take(d->append_args, "dbus_message_append_args");
            take(d->send_with_reply_and_block, "dbus_connection_send_with_reply_and_block");
            take(d->get_args, "dbus_message_get_args");
            take(d->message_unref, "dbus_message_unref");
            take(d->connection_close, "dbus_connection_close");
            take(d->connection_unref, "dbus_connection_unref");
            if (!found) {
                delete d;
                dlclose(lib);
                return nullptr;
            }
            d->threads_init_default();
            return d;
        }();
        return dbus;
    }
};

// A service that keeps the machine awake for a cookie, as long as the cookie is not given back or the connection that
// asked is not closed.
struct Inhibitor {
    const char* service;
    const char* path;
    const char* interface;
    const char* release;  // the method that gives the cookie back
    bool gnome;           // GNOME's Inhibit: (app id, toplevel window, reason, flags); the others': (app, reason)
};

constexpr Inhibitor kInhibitors[] = {
    {"org.freedesktop.PowerManagement", "/org/freedesktop/PowerManagement/Inhibit",
     "org.freedesktop.PowerManagement.Inhibit", "UnInhibit", false},
    {"org.gnome.SessionManager", "/org/gnome/SessionManager", "org.gnome.SessionManager", "Uninhibit", true},
};

constexpr int kCallTimeoutMs = 2000;

void* g_connection           = nullptr;
const Inhibitor* g_inhibitor = nullptr;
uint32_t g_cookie            = 0;

// Calls `method` of `inhibitor` with what `append` appends; the reply, or nullptr.
template <typename Append>
void* call(DBus& d, const Inhibitor& inhibitor, const char* method, Append&& append) {
    void* message = d.new_method_call(inhibitor.service, inhibitor.path, inhibitor.interface, method);
    if (!message) return nullptr;
    void* reply =
        append(message) ? d.send_with_reply_and_block(g_connection, message, kCallTimeoutMs, nullptr) : nullptr;
    d.message_unref(message);
    return reply;
}

bool holdSystem(const std::string& why) {
    DBus* d = DBus::get();
    if (!d) return false;
    g_connection = d->bus_get_private(DBus::kSession, nullptr);
    if (!g_connection) return false;
    // A connection of libdbus ends the process when it is lost, unless told otherwise.
    d->set_exit_on_disconnect(g_connection, 0);
    const char* program = kProgram;
    const char* reason  = why.c_str();
    for (const auto& inhibitor : kInhibitors) {
        void* reply = call(*d, inhibitor, "Inhibit", [&](void* message) {
            if (!inhibitor.gnome)
                return d->append_args(message, DBus::kString, &program, DBus::kString, &reason, DBus::kEnd) != 0;
            const uint32_t window = 0;
            const uint32_t flags  = 4;  // suspending the session or the computer
            return d->append_args(message, DBus::kString, &program, DBus::kUint32, &window, DBus::kString, &reason,
                                  DBus::kUint32, &flags, DBus::kEnd) != 0;
        });
        if (!reply) continue;
        uint32_t cookie = 0;
        const bool read = d->get_args(reply, nullptr, DBus::kUint32, &cookie, DBus::kEnd) != 0;
        d->message_unref(reply);
        if (read) {
            g_inhibitor = &inhibitor;
            g_cookie    = cookie;
            return true;
        }
    }
    d->connection_close(g_connection);
    d->connection_unref(g_connection);
    g_connection = nullptr;
    return false;
}

void releaseSystem() {
    DBus* d = DBus::get();
    if (void* reply = call(*d, *g_inhibitor, g_inhibitor->release, [&](void* message) {
            return d->append_args(message, DBus::kUint32, &g_cookie, DBus::kEnd) != 0;
        }))
        d->message_unref(reply);
    // Closed, the connection lets go of the cookie in any case.
    d->connection_close(g_connection);
    d->connection_unref(g_connection);
    g_connection = nullptr;
    g_inhibitor  = nullptr;
}

#endif

KeepAwakeSystem systemOwnWay() {
    return {[](const std::string& why) { return !std::getenv("FCG_NO_KEEP_AWAKE") && holdSystem(why); },
            [] { releaseSystem(); }};
}

struct Shared {
    std::mutex mutex;
    int alive              = 0;      // KeepAwakes living
    bool held              = false;  // the system was asked, and said yes
    KeepAwakeSystem system = systemOwnWay();
};

// Never destroyed: a KeepAwake of a thread still running at exit may go after the statics.
Shared& shared() {
    static auto* s = new Shared;
    return *s;
}

}  // namespace

KeepAwake::KeepAwake(const std::string& why) {
    auto& s = shared();
    std::lock_guard lock(s.mutex);
    if (s.alive++ == 0) s.held = s.system.hold(why);
}

KeepAwake::~KeepAwake() {
    auto& s = shared();
    std::lock_guard lock(s.mutex);
    if (--s.alive == 0 && s.held) {
        s.system.release();
        s.held = false;
    }
}

KeepAwakeSystem setKeepAwakeSystem(KeepAwakeSystem system) {
    auto& s = shared();
    std::lock_guard lock(s.mutex);
    if (!system.hold) system = systemOwnWay();
    return std::exchange(s.system, std::move(system));
}

bool keptAwake() {
    auto& s = shared();
    std::lock_guard lock(s.mutex);
    return s.held;
}

}  // namespace fcg
