#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.hpp>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#    include <windows.h>
#else
#    include <csignal>
#endif

#include <tour/book_adapter.hpp>
#include <tour/files.hpp>

#include "../../tournament/tests/own_temp.hpp"
#include "engine_relay.hpp"
#include "wb2uci.hpp"

namespace fastchess {
const char* version = "gui-tests ";
}

int main(int argc, char** argv) {
#ifndef _WIN32
    // As in fastchess-gui: a write to an engine that just died must not end the tests.
    std::signal(SIGPIPE, SIG_IGN);
#endif
    // The tournaments of the tests, and of the programs they start, leave the machine's sleep be (keep_awake.hpp).
#ifdef _WIN32
    _putenv_s("FCG_NO_KEEP_AWAKE", "1");
#else
    setenv("FCG_NO_KEEP_AWAKE", "1", 1);
#endif

    // The WinBoard adapter: the tests start their WinBoard engines through this program, as fastchess-gui does.
    if (argc >= 2 && std::string_view(argv[1]) == "--wb2uci") {
        return fcg::wb2uci::run(std::vector<std::string>(argv + 2, argv + argc));
    }
    // And the book adapter, for the engines with a book of their own.
    if (argc >= 2 && std::string_view(argv[1]) == "--book-adapter") {
        return fcg::tour::runBookAdapter(std::vector<std::string>(argv + 2, argv + argc));
    }
    // A child of a test, as a WinBoard adapter is fastchess': it writes the id of the process that started it, as a
    // relay tells it (engine_hub_tests.cpp), whole by a rename, and ends.
    if (argc >= 3 && std::string_view(argv[1]) == "--parent-id") {
        const std::string file = argv[2];
        {
            std::ofstream(file + ".tmp") << fcg::relay::parentProcessId();
        }
        std::rename((file + ".tmp").c_str(), file.c_str());
        return 0;
    }
#ifdef _WIN32
    // What an engine starts, for the test of the engine's job (run_tests.cpp): it reads nothing and leaves the console
    // it was given, so that only its job can end it. Once it runs, it writes its id to the file given (whole, by a
    // rename), and it ends on its own after a minute.
    if (argc >= 3 && std::string_view(argv[1]) == "--job-child") {
        FreeConsole();
        const std::string file = argv[2];
        std::ofstream(file + ".tmp") << GetCurrentProcessId();
        MoveFileExA((file + ".tmp").c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
        Sleep(60000);
        return 0;
    }
#endif
    // Each run, each process, with a temporary folder of its own (own_temp.hpp).
    const fcg::test::OwnTempDir temp;
    fcg::tour::setSyncToDisk(false);  // tour/files.hpp
    return doctest::Context(argc, argv).run();
}
