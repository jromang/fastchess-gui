# fastchess-gui

[![Build](https://github.com/jromang/fastchess-gui/actions/workflows/gui.yml/badge.svg?branch=gui)](https://github.com/jromang/fastchess-gui/actions/workflows/gui.yml)
[![CodeQL](https://github.com/jromang/fastchess-gui/actions/workflows/codeql.yml/badge.svg?branch=gui)](https://github.com/jromang/fastchess-gui/actions/workflows/codeql.yml)
[![Downloads](https://img.shields.io/github/downloads/jromang/fastchess-gui/total)](https://github.com/jromang/fastchess-gui/releases)

![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20Windows%20%7C%20macOS-blue)

A desktop front end for [fastchess](https://github.com/Disservin/fastchess), the chess engine tournament
manager. Two jobs: measuring whether a new version of an engine is stronger than the last one (pick two engines,
start an SPRT, follow Elo and LLR as results come in), and running engine tournaments (round robin, gauntlet,
Swiss, knockout, team match) that resume exactly after any interruption, can be changed while they run and can
be broadcast live.

![A round robin in progress](docs/screenshots/live.png)

The tournament engine is fastchess itself, running inside the application (no command line parsing, no log
scraping): the games, the statistics and the SPRT are exactly those of the fastchess command line tool, which
this repository still builds unchanged.

![The Board page in 3D: a game of Capablanca analysed by Gaia and Stockfish, its graph beside, Gaia's three best lines as arrows](docs/screenshots/board-3d.png)

## Features

- **Tournaments**: round robin (Berger tables, any number of cycles), gauntlet, Swiss (paired as results come, no
  rematch, byes), knockout (seeded bracket, tiebreak pairs) and team match (two teams of engines, everyone against
  everyone or board by board, scored by team and by engine), with per engine Hash, Threads, nodes and time
  odds. Standings with ratings and confidence intervals, Sonneborn-Berger or Buchholz, a crosstable, export as
  text or HTML.

| The crosstable of a round robin | Standings, ratings and latest results |
|---|---|
| ![The crosstable of a round robin](docs/screenshots/standings.png) | ![Standings, ratings and latest results](docs/screenshots/overview.png) |

- **Several tournaments at once**, a tab each, each in a process of its own: they share the cores by weight (a
  budget in Settings), never more memory than the budget nor more GPU engines than GPUs, and play on when the
  window closes; it shows them again when it opens (`--attach` talks with one from a terminal).

![The home page: two tournaments at once, sharing the cores by weight](docs/screenshots/several.png)

- **Remote machines**: a tournament runs on a test box, a server or a second PC (Linux, macOS, Windows' built-in
  OpenSSH server) reached with SSH (the agent or a key file, nothing secret saved), followed in the window as if
  it played here, connected again after a cut, its files copied back. Settings installs fastchess-gui there,
  checks the engines' paths, copies an engine missing there (the build for the machine's system and architecture,
  with its folder if it needs one), tells whether the engine there is the same build as here (SHA-256), and
  pushes the books and tablebases missing. An engine can also run on a machine while the tournament plays here (a
  GPU engine on the GPU box): read, checked and played as an engine of this computer, through the program's own SSH
  connection, its games played again if the connection breaks.

![Settings > Machines: a Windows PC through its built-in OpenSSH server](docs/screenshots/machines.png)

![An engine that runs on another machine, played from this computer: Runs on gpu-box](docs/screenshots/remote-engine-card.png)

- **Exact resume**: every tournament is a folder with an append-only journal; after a crash, a closed window or
  a power cut it continues with no game lost or played twice.
- **Unattended nights**: an engine that cannot start has its games set aside while the others go on; it is tried
  again every 5 minutes and its games come back once it starts. The home page says which engine and why, with its
  engine log, *Try again*, *Withdraw…* and *Replace…*.
- **A control room**: the home page shows what runs first (the cores in use, the running tournament's progress, end
  and leader or LLR), what needs action with its fix (an engine that cannot start, a tournament an error stopped, a
  drive too full), the queue and when it all ends, the last results with *Relaunch with…* and *Clone*, and *Pause
  all*.

![Needs action: an engine that cannot start, its games set aside while the others go on](docs/screenshots/needs-action.png)

- **Changes while running**: add, withdraw or replace an engine, change the number of cycles, play games again,
  void them or set their result by hand (a game in progress too), with the impact shown first and an undo. No
  played game is lost.
- **Broadcast**: live PGN, HTML standings and JSON files, a TLCS server for TLCV and other viewers, a built-in
  web page, and lichess broadcasts (pushed through the API with a personal token).

| The big screen, for a television or a stream | The broadcast's web page |
|---|---|
| ![The big screen, for a television or a stream](docs/screenshots/big-screen.png) | ![The broadcast's web page](docs/screenshots/broadcast-web.png) |

- **Workflow**: named profiles for each part of the setup (time control, openings, adjudication, format, engine
  settings) with presets for the usual rating list and fishtest conditions, templates made of them, the engine
  library beside the participants (double-click, drag, groups), a queue of tournaments, *Clone* to play a
  tournament again with another time control or engine, *Relaunch with…* a new engine version, and a headless mode
  (`fastchess-gui --run`) for servers, which can broadcast too.

![A new tournament: a profile for each section, the engine library beside the participants](docs/screenshots/new-tournament.png)

- **Ratings** over every tournament played (and imported PGN files), by time control, group or period, anchored on a
  reference Elo; an engine's card (results, health, rating over time), head to head records, the progress of an
  engine's versions, an export for Ordo and BayesElo.

![Ratings over every tournament played: an engine's card](docs/screenshots/ratings.png)

- **Matches**: a fixed number of games, unlimited, or an SPRT (normalized, logistic or BayesElo model, with
  gainer and non-regression presets, an Elo bias on both bounds and a minimum of games before a decision). Time
  control (base + increment, moves per period), time per move, fixed nodes or fixed depth.
- **Concurrency** detected at startup: one game per hardware thread at fixed nodes or depth, physical cores − 1
  with a clock. Optional CPU affinity.
- **Checks before the start**, each naming the engine, the resource and the fix, one click away: a program not
  found, an engine that takes too many threads (some take every core by default), an option value an engine refuses,
  the memory of the hash tables, missing or damaged Syzygy files for the pieces adjudicated.
- **Live view**: every game in progress as a mosaic, or one in focus, with the board, clocks, the running search of each engine
  (depth, score, nodes, nps, win/draw/loss shares, PV in SAN), the annotated move list and the game graph; under the
  board, the
  50-move counter, the material and the pieces left. Boards can be detached into their own windows. A big screen
  mode shows one game filling the window, in large type, for a television or a stream, switching between the games
  in progress or following the most interesting one.
- **Fair play**: the processor time of every engine, while it thinks and while its opponent does, with a warning
  when it uses more cores than its threads or thinks on its opponent's time.
- **Pause / resume** without losing anything: no new game pair starts, running games (and the second game of
  their pair) play to the end. Stop either after the running games or immediately.
- **Games**: every finished game, filterable, with a replay board and the game graph. Each game is written to
  two PGN files, `{+0.35/18 1.234s}` (cutechess style) and `{[%eval 0.35,18] [%clk …] [%emt …]}`
  (ChessBase / Fritz / Lichess), and can be exported in either. One PGN file can also collect the games of every
  tournament, like cutechess' `-pgnout`, in schedule order: the two games of an opening side by side.

![Games and replay](docs/screenshots/games.png)

- **Results and charts**: Elo and nElo with 95 % confidence interval, LOS, pentanomial counts, LLR against its
  bounds, Elo and LLR over time, game lengths, how games ended; each engine's average depth, NPS, time per move and
  processor use, in a match as in a tournament.

![An SPRT between two versions of an engine: Elo and LLR as the games come](docs/screenshots/charts.png)

- **Engines**: UCI options are read from the engine and edited in a table; only values that differ from the
  default are sent. A health check, groups, a reference Elo, and the import of ChessGUI, cutechess, Banksia and
  Arena engine lists. A rebuilt program is noticed, with what its new build changed (name, option defaults,
  options new and gone) and the choice to keep your values. WinBoard engines too, through a translation to UCI
  built in. A console to type commands to an engine and read its answers.

![The engine library, with the UCI options the engine tells](docs/screenshots/engines.png)

- **Board**: any position analysed by an engine of the library (its search as tiles, several lines with figurines,
  hovered to see them on the board, the threat), with the players and their clocks around the board; A on any board
  (a live game, a finished one, an opening) opens it there. Any PGN file opened, its games filtered by their tags and
  replayed with their evaluations (`%eval` or cutechess comments) and variations; a FEN, a PGN or a list of moves
  pasted; a position editor; moves played on the board kept as variations. A game graph: the analysis as an area,
  each engine's own evaluations as a curve, the marked moves, the book, the phases, the tablebase zone and the time of
  each move, with tabs for win chances, WDL, time, depth, speed and agreement (the same graph in *Live* and *Games*).
  A continuous analysis: the graph in a second or two, then sharper at each pass, by one engine or several
  (Gaia and Stockfish side by side, one judging), kept with the game. *This move* tells what the engine that played
  it said, the line it expected and each analysis's verdict; a *Review* tab gives each side's accuracy, the key moments
  and who saw the turning point first. A game (or a pair) between two engines from any position, with a clock for
  each, played beside a running tournament, or between you and an engine, in 2D or 3D, a piece played by two clicks or
  dragged (on the 3D board, a ghost of it that passes behind the pieces in front).

| The Board page: a game analysed by Gaia and Stockfish, its graph and this move | The review: accuracy, key moments, who saw it first |
|---|---|
| ![The Board page: a game analysed by Gaia and Stockfish, its graph and this move](docs/screenshots/board.png) | ![The review of a game: each side's accuracy, the key moments, who saw the turning point first](docs/screenshots/review.png) |

- **Opening books**: EPD, PGN or Polyglot, in a library; each book checked for illegal, duplicate, mirrored and
  finished positions, browsed on a board, and cleaned; a PGN book's variations played as lines of their own, candidate
  moves each as often as the others. A Chess324 book of start positions written by the program,
  and Polyglot books built from PGN files (depth, minimum games, weights by score or count, a rating filter). A
  randomness for the Polyglot books, the tournament's and the engines' own, from the best move only to every move
  alike. Results by opening after a tournament: the unbalanced, the drawish and the decisive ones, exported as EPD;
  and during it, the openings both engines judge lost for one side right after the book, flagged as the games end,
  their pairs played again from another opening if asked.
- **Test suites** (STS, WAC, ERET…): several engines on the positions of an EPD file (`bm`, `am`, STS points),
  as a grid with the time to solution, the totals and the STS score, saved to compare versions, exported as CSV.

| An opening book checked, and browsed on a board | A test suite: several engines on the positions of an EPD file |
|---|---|
| ![An opening book checked, and browsed on a board](docs/screenshots/books.png) | ![A test suite: several engines on the positions of an EPD file](docs/screenshots/suites.png) |

- Chess960 (the 960 positions, or a book), draw / resign / max moves / Syzygy
  adjudication, crash recovery, a desktop notification when a match ends.
- Light and dark themes; English, French, German, Spanish, Italian, Portuguese (Brazil), Russian or Chinese
  (simplified), following the system (can be changed in the settings).
- **Appearance**: board colours (presets or your own, for each theme), four piece sets or a folder of your own SVG
  pieces (figurines in the Board page's notation), move sounds for the game followed (off by default), and a logo per engine, shown in the live view, on the
  big screen and on the broadcast web page. The Board page's board can be drawn in 3D (an option): path-traced on
  the graphics card, lit as in a photographer's studio (seven lightings), turned round with the mouse.

![Settings > Appearance: the brown board and the Celtic pieces](docs/screenshots/appearance.png)

- **Help**: the guide is built into the program, in every language of the interface: F1 opens it beside the page at
  the section of what is under the mouse, with its contents, a search and links between sections. A quick start
  (shown on the home page until a first tournament), every keyboard shortcut, tips, troubleshooting and a glossary;
  tooltips on the controls whose label does not say what they do.

| The guide beside the page, F1 at the section of what is under the mouse | In every language of the interface |
|---|---|
| ![The guide panel](docs/screenshots/help.png) | ![The guide panel in French](docs/screenshots/help-fr.png) |

## Downloads

Ready-made binaries are on the [releases page](https://github.com/jromang/fastchess-gui/releases):

- **Windows**: 64-bit Windows 10 version 1903 (May 2019) or newer. No installer, nothing else to install. Older
  versions (7, 8.1, LTSC 2019) are not supported: they may work while no path has accents.
- **Linux**: x86-64, glibc 2.35 or newer, X11 or Wayland. OpenGL 3.2 draws the window; without it (a virtual
  machine, a remote desktop), SDL's own renderer does, the processor alone if need be.
- **macOS**: macOS 13.3 (Ventura) or newer, Apple silicon and Intel (one universal application). It is not signed
  by an Apple developer account, so macOS refuses it the first time: Control-click (right-click) it, Open, then Open
  again; on macOS 15 and later, try to open it once, then System Settings, Privacy & Security, Open Anyway. Or run
  `xattr -dr com.apple.quarantine` on the unzipped folder. Built and tested by CI only so far: reports from Mac
  users are welcome.

**Updates** are optional. In Settings you can check manually, enable notifications, or have the program download
signed updates and install them when you quit. Installation waits for running tournaments. Keep the file list
from the official archive alongside the application. You can return to the previous version from Settings.
See [how updates are signed and installed](docs/design/updates.md).

## Building

A C++20 compiler and CMake 3.24 or newer. SDL3, Dear ImGui (docking branch), ImPlot, nanosvg,
stb_image_write and the Inter and Lucide fonts are downloaded by CMake at pinned versions and linked statically.

```bash
# Linux
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/fastchess-gui

# macOS (Apple clang), a universal application
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build
open build/fastchess-gui.app

# Windows, cross-compiled from Linux with mingw-w64
cmake -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake
cmake --build build-win
# build-win/fastchess-gui.exe is self-contained (it only imports system DLLs)
```

The build also produces `fastchess` (the upstream command line tool, from the same sources),
`fcg-tournament-tests` and `fastchess-gui-tests`:

```bash
cmake --build build --target check             # both, every test case in a process of its own, side by side
./build/fcg-tournament-tests                   # tournament library: schedules, journal, resume, pairings, ratings
./build/fastchess-gui-tests                    # GUI tests, including real tournaments with a mock engine
make -C app tests && ./app/fastchess-tests     # upstream fastchess tests, run from the repository root
```

The build goes through ccache when it is installed.

## Using it

1. **Engines**: *Add…* a UCI executable, or *Import…* the engine list of another program. Options are read
   automatically. *Duplicate* gives the same binary with other options (`Hash`, `Threads`, a skill level…).
2. **Tournaments → New tournament**: a profile for the format (a two-engine match, round robin, gauntlet, Swiss,
   knockout, team match), the time control, the openings, the adjudication and the engine settings, each changed in
   place with ✎; then the engines, double-clicked in the library beside the participants. For a match, engine A is
   the one being tested (statistics are from its point of view) and engine B the baseline.
3. **Start**, or *Add to the queue*.

Everything is stored in the profile folder (`~/.local/share/fastchess/fastchess-gui/` on Linux,
`%APPDATA%\fastchess\fastchess-gui\` on Windows): the engine library, the last setup, profiles, templates, the
queue, and one folder per tournament under `runs/` with its description, the setup it started from, its journal and
both PGN files. For a portable installation (a USB stick, a folder copied between machines), put an empty file named
`portable` beside the program: everything then goes into a `data` folder beside it, and the engines, books and
tablebases of the program's folder are found again wherever the folder is moved.

The [user guide](docs/guide.md) covers every setting, window and file in detail, with a quick start, the keyboard
shortcuts, troubleshooting and a glossary. It is built into the program, in every language of the interface: F1
opens it beside the page, at the section of what is under the mouse. Problems and ideas are welcome in
the [issues](https://github.com/jromang/fastchess-gui/issues): *Report a problem…* (Settings, the Log page) opens a
new one filled with the version, the system and the end of the log, to read and complete before sending.

## Relationship with fastchess

This fork builds the fastchess command line tool and the GUI from the same engine and match code. The upstream
test suite runs alongside the fork's regression tests. The GUI uses the following extensions.

- `app/src/core/observer.hpp`: the `GameObserver` interface (game start, thinking, the lines read from and sent
  to the engines, moves, game end, statistics) and the pair aware `PauseGate`;
- a worker index per thread in the thread pool;
- a ChessBase comment style in `PgnBuilder`;
- `Logger::setPrintSink`, which feeds the console window;
- `UciEngine::pid()`, `setInputCallback()` and `setErrorLineCallback()` for CPU time and engine logs;
- shared UCI compliance steps for the engine card and the command line checker;
- on Windows, `CREATE_NO_WINDOW` when the parent has no console, so engines do not open console windows.
- `BaseTournament::saveJson()` does nothing without a configuration file name, so a tournament run by the GUI
  leaves no `config.json` next to its own files.

The tournaments themselves (schedules, pairings, journal, resume, standings, ratings) are a separate library,
`tournament/`, whose runner derives from fastchess' `BaseTournament`; see
[docs/design/tournament.md](docs/design/tournament.md). How the code is organised, translated and tested is in
[docs/design/development.md](docs/design/development.md), the help and the guide in
[docs/design/help.md](docs/design/help.md).

The original fastchess README is kept as [README.fastchess.md](README.fastchess.md).

## License

MIT, like fastchess (see [LICENSE](LICENSE)). The piece set is Colin M.L. Burnett's, used under the BSD license; the
3D board's pieces are clarkerubber's [Staunton-Pieces](https://github.com/clarkerubber/Staunton-Pieces), used under
the MIT license; see [gui/assets/ATTRIBUTION.md](gui/assets/ATTRIBUTION.md) for the assets and libraries.
