// Keeping the machine awake while a tournament plays (keep_awake.hpp), with the system's part replaced.

#include <doctest/doctest.hpp>

#include <string>
#include <vector>

#include "keep_awake.hpp"

using namespace fcg;

namespace {

// Counts what the system is asked; says yes unless told otherwise.
struct FakeSystem {
    std::vector<std::string> holds;
    int releases = 0;
    bool accept  = true;

    KeepAwakeSystem system() {
        return {[this](const std::string& why) {
                    holds.push_back(why);
                    return accept;
                },
                [this] { ++releases; }};
    }
};

// The fake for the time of a test, the system's own way back however the test ends.
struct Faked {
    explicit Faked(FakeSystem& fake) { setKeepAwakeSystem(fake.system()); }
    ~Faked() { setKeepAwakeSystem({}); }
    Faked(const Faked&)            = delete;
    Faked& operator=(const Faked&) = delete;
};

}  // namespace

TEST_CASE("keep awake: the system is asked by the first holder and let go of by the last") {
    FakeSystem fake;
    const Faked faked(fake);
    CHECK_FALSE(keptAwake());
    {
        const KeepAwake first("A tournament is running");
        CHECK(keptAwake());
        {
            const KeepAwake second("Another reason");
            CHECK(keptAwake());
        }
        CHECK(keptAwake());
        CHECK(fake.releases == 0);
    }
    CHECK_FALSE(keptAwake());
    CHECK(fake.holds == std::vector<std::string>{"A tournament is running"});
    CHECK(fake.releases == 1);

    // Asked again by the next one.
    {
        const KeepAwake again("Again");
        CHECK(keptAwake());
    }
    CHECK(fake.holds.size() == 2);
    CHECK(fake.releases == 2);
}

TEST_CASE("keep awake: a system that says no is not let go of, and is asked again by the next holder") {
    FakeSystem fake;
    fake.accept = false;
    const Faked faked(fake);
    {
        const KeepAwake refused("Refused");
        CHECK_FALSE(keptAwake());
    }
    CHECK(fake.releases == 0);
    fake.accept = true;
    {
        const KeepAwake granted("Granted");
        CHECK(keptAwake());
    }
    CHECK(fake.holds.size() == 2);
    CHECK(fake.releases == 1);
}

TEST_CASE("keep awake: with FCG_NO_KEEP_AWAKE, which the tests set, the system is not asked") {
    setKeepAwakeSystem({});
    const KeepAwake awake("The tests leave the machine be");
    CHECK_FALSE(keptAwake());
}
