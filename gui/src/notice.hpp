#pragma once

// An actionable message: what is wrong, naming the engine (and its option or file) and the resource (memory, cores,
// a folder), and the fixes, one button each. The setup summary, the home page and the tournament header show them.

#include <string>
#include <vector>

namespace fcg {

// What fixes a problem. The App carries it out (App::applyFix); the views only show its button.
struct Fix {
    enum class Kind {
        OpenEngine,               // `engine` selected on the Engines page
        LocateProgram,            // the file dialog for the program of `engine`
        LocateDir,                // the folder dialog for the working directory of `engine`
        LocateBook,               // the file dialog for the setup's opening book
        LocateTablebases,         // the folder dialog for the setup's tablebases (the adjudication's)
        LowerEngineThreads,       // the Threads option of `engine`, in the library, set to `value`
        LowerParticipantThreads,  // the Threads of participant `index` of the setup set to `value`
        LowerCommonThreads,       // the Threads of the setup's common settings set to `value`
        LowerTablebasePieces,     // the tablebase adjudication up to `value` pieces
        OpenLog,                  // the Log page
        OpenFolder,               // `path` in the file manager of the system
        ChangeTournamentsFolder,  // the folder dialog for where new tournaments are written
        CopyToMachine,            // the copy of `engine` to the machine whose id is `path` offered (Settings)
        TestMachine,              // the test of the connection to the machine whose id is `path`
        SetRunOn,                 // the setup's Run on set to the machine whose id is `path` (empty: this computer)
        SetMargin,                // the setup's time margin set to `value` milliseconds
        OneGameAtATime,           // the setup's concurrency set by hand to 1, its engines keeping their Threads (#152)
        PlayVariations,           // the setup's PGN book played with its variations as lines of their own (#154)
        EnterPassphrase,          // the passphrase of the key of the machine whose id is `path` asked
    };
    Kind kind;
    std::string label;    // the button's
    std::string tooltip;  // what it does, and where it applies (the library, this tournament); may be empty
    std::string engine;
    std::string path;
    int value = 0;
    int index = -1;

    bool operator==(const Fix&) const = default;
};

// The fixes, with their labels in the language of the interface.
[[nodiscard]] Fix openEngineFix(const std::string& engine);
[[nodiscard]] Fix locateProgramFix(const std::string& engine);
[[nodiscard]] Fix locateDirFix(const std::string& engine);
[[nodiscard]] Fix locateBookFix();
[[nodiscard]] Fix locateTablebasesFix();
[[nodiscard]] Fix lowerEngineThreadsFix(const std::string& engine, int threads);
[[nodiscard]] Fix lowerParticipantThreadsFix(const std::string& engine, int index, int threads);
[[nodiscard]] Fix lowerCommonThreadsFix(int threads);
[[nodiscard]] Fix lowerTablebasePiecesFix(int pieces);
[[nodiscard]] Fix openLogFix();
[[nodiscard]] Fix openFolderFix(const std::string& path);
[[nodiscard]] Fix changeTournamentsFolderFix();
[[nodiscard]] Fix copyToMachineFix(const std::string& engine, const std::string& machine_id,
                                   const std::string& machine_name);
[[nodiscard]] Fix testMachineFix(const std::string& machine_id, const std::string& machine_name);
[[nodiscard]] Fix setRunOnFix(const std::string& machine_id, const std::string& machine_name);
[[nodiscard]] Fix setMarginFix(int milliseconds);
// Play one game at a time: the engines keep their `threads`, the games played one after the other (#152).
[[nodiscard]] Fix oneGameAtATimeFix(int threads);
// Play its variations: Variations as lines of their own ticked in the setup's Openings (#154).
[[nodiscard]] Fix playVariationsFix();
[[nodiscard]] Fix enterPassphraseFix(const std::string& machine_id);

struct Notice {
    enum class Level { Ok, Warning, Error };
    Level level = Level::Warning;
    std::string text;
    std::string detail;  // shown when the mouse is on the text (the whole list of files missing...); may be empty
    std::vector<Fix> fixes;
    // The guide's section that explains it (guide::topics), shown as a `?` after its fixes; nullptr: the one its
    // fixes point to (noticeTopic()).
    const char* topic = nullptr;
};

// The guide's section of a notice: its own, else the troubleshooting entry its fixes point to (an engine's program,
// threads or tablebases, the log), nullptr when none.
[[nodiscard]] const char* noticeTopic(const Notice& notice);

// Draws `notice` as the lines of the setup summary are: a mark (✓, or ! orange for a warning, red for an error), the
// text wrapped, then its fixes, small buttons on the next line. `id` tells its buttons from another notice's.
// Returns the fix clicked, or nullptr.
const Fix* drawNotice(const Notice& notice, const char* id);

// drawNotice() of each, the fix clicked (if any) in `clicked`. Returns true when one was.
bool drawNotices(const std::vector<Notice>& notices, const char* id, Fix& clicked);

}  // namespace fcg
