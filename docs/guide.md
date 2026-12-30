# fastchess-gui user guide

This guide describes every page, setting and file of fastchess-gui. The [README](../README.md) says what the program
is, where to download it and how to build it. In the program, F1 opens this guide beside the page, at the section of
what is under the mouse, in the language of the interface (see [Help in the program](#help-in-the-program)).

## Quick start

### Your first tournament

1. **Engines.** In the rail on the left, *Engines*, then *Add…* and choose an engine's program (a UCI or WinBoard
   executable): it is started once to read its name and options. *Import…* > *An engine list…* takes the engines of
   another program (cutechess, Banksia, Arena, ChessGUI), *Import…* > *Every engine of a folder…* every program of a
   folder. *Check* tells whether an engine works.
2. **New tournament.** *Tournaments* > *New tournament*. Choose a *Format* in its list (*Round robin*, *Gauntlet*…)
   and a *Time control* (*10+0.1* for a first try), and leave the other rows as they are.
3. **Participants.** Double-click engines in the *Library* beside the participants, or select several and press
   Enter.
4. **Start.** The tournament opens in its workspace: *Overview* for the standings and the time left, *Live* for the
   games being played.

The summary on the right of the setup says how many games will be played and how long they will take, and what would
go wrong (a program not found, too many threads, a book missing), each with a button that fixes it.

### Testing a new version of an engine

1. Add both versions to the library.
2. *New tournament*, *Format*: *SPRT gainer [0, 3]* (does the new version gain?) or *SPRT non-regression [-5, 0]*
   (is it no weaker?).
3. Choose the new version as **A** and the old one as **B**, a short time control (*10+0.1*) and, in *Openings*, a
   book of balanced positions (EPD), then **Start**.

The match stops by itself once the SPRT decides: H1 accepted (A is stronger, by the bounds) or H0 accepted (it is
not). The *Overview* shows the Elo, the LLR and its bounds as the games come. The setup is kept: next time, choose the
next version as A and **Start**, or click *Relaunch with…* on the finished match.

### Where to go next

- [New tournament](#new-tournament): every setting, and [tips](#tips-for-the-settings) for choosing them;
- [Running a tournament](#running-a-tournament): what the tabs show, pausing, changing a tournament while it plays;
- [Ratings](#ratings): one rating list over every game played;
- [Broadcast](#broadcast): the games live on a web page, in TLCV or on lichess;
- [Troubleshooting](#troubleshooting) when something goes wrong, and the [Glossary](#glossary) for the testers'
  words.

## The window

### The pages

A navigation rail on the left leads to eight pages:

| Page | Contents |
|---|---|
| Tournaments | The home page: what runs and what needs action, the queue, the last tournaments finished, every tournament of the profile, *New tournament* |
| Engines | The engine library: options, checks, groups, reference Elo, import of other programs' lists |
| Books | The opening book library, and the openings of each book with what is wrong with them |
| Board | A game or a position from anywhere, analysed by an engine of the library |
| Suites | Test suites (STS, WAC, ERET…): engines against the positions of an EPD file |
| Ratings | One rating list over every game of every tournament |
| Log | fastchess' own output and the messages of the program, and *Report a problem…* |
| Settings | Language, theme, interface size, notifications, the appearance of the boards, the profile and tournaments folders, the remote machines, the lichess token, the version, the way the window is drawn |

### Help in the program

- **Tooltips.** Rest the mouse on a control to see what it does. The tooltip of a control this guide explains
  further ends with *F1: more in the guide*.
- **F1** opens this guide in a panel at the right of the page, at the section of what is under the mouse (a row of
  the setup, a card of the home page, a tab, a column of the standings); with nothing under the mouse, at the section
  of the panel last clicked, else of the page. The round **?** beside a page's title opens the page's section. F1
  again, or Escape in the panel, closes it.
- **The guide panel** shows one section with its subsections, and the page beside it keeps working: the explanation
  can be read while the setting is changed. Its header has *Back* and *Forward* (also Alt+Left and Alt+Right, or the
  mouse's side buttons), *Contents* (every section), the search field (Ctrl+F in the panel) and *Open in the browser*
  (this guide on GitHub, for the version that runs). The search finds every word typed, in any order, letter case and
  accents aside; titles come first, and the matches are highlighted. Links to other sections open in the panel, links
  to web pages in the browser, and a code block has *Copy*. Drag the panel's left edge to widen it; its width is kept.
- **Languages.** The guide is built into the program, in every language of the interface, and follows the version
  that runs; nothing is fetched from the network. A section whose translation is missing or older than the English
  text is shown in English, with a line saying so. The release archives hold it too (`guide.md`, and
  `guide.<language>.md` for each translation).
- **Ctrl+K**, the command palette, finds the guide's sections by their titles (*Guide: …*), and *Search the guide
  for "…"* searches it for what was typed.
- **Messages.** A problem the program reports names the engine, the file or the resource, with its fix in place; a
  **?** beside it opens its entry in [Troubleshooting](#troubleshooting).
- **Getting started.** Until a first tournament is started, the home page shows the steps of the
  [Quick start](#quick-start), each with its button, ticked once done; *Hide* puts them away.
- [Report a problem](#reporting-a-problem) when the program does not do what it should.

### The command palette

**Ctrl+K** opens the command palette: the pages and tabs, the engines of the library (it opens the card), the books,
the tournaments of the home page, the guide's sections, and the actions possible now (*Pause*, *Resume*, *Pause all*,
*Stop*, *Start*, *Add to the queue*, *Relaunch … with…*, the entries of *Import…*, *Check those not checked*, *Export
for a rating list…*, *Copy* the standings, *Copy the version*, *Report a problem…*, the board colours and piece sets,
the move sounds on or off…). Letter case does not matter and the letters typed need not be adjacent ("rl" finds
*Rating list*); names that start with them, or with a word that does, come first. Up and Down choose, Enter runs,
Escape closes; Ctrl+K is left alone while a text field is being typed in.

### Language, theme and size

The interface is in English, French, German, Spanish, Italian, Brazilian Portuguese, Russian or simplified Chinese.
At startup it follows the first preferred language of the system (English when there is no translation for it); it
can be forced in **Settings**. Chinese uses a font of the system: Microsoft YaHei on Windows, Noto Sans CJK or
WenQuanYi on Linux. The theme is light unless dark, or the system's choice, is picked in **Settings**.

The Spanish, Italian, Portuguese, Russian and Chinese translations are new: corrections from players of those
languages are welcome. The interface's are plain `.po` files in `gui/i18n`, which Poedit and the like open; this
guide's are `docs/guide.<language>.md`.

The pages use the whole window, whatever its size: the Live tab's boards grow with it, the new tournament form
splits into two columns on a wide window, and the list of the Engines, Books and Ratings pages can be widened by
dragging its right edge. Everything (text, buttons, boards) can also be made larger or smaller, from 80 to 250 %:
**Settings** > Interface size, or Ctrl + mouse wheel, Ctrl + and Ctrl -, and Ctrl 0 to go back to 100 %. F11 makes
the window full screen, and back.

A badge on the *Live* tab and on the *Tournaments* button gives the number of games in progress. A number field
takes arithmetic: `40*60`, `15+10`, with `+ - * /` and parentheses, worked out on Enter or when the field is left;
Escape gives the field its value back.

### Boards and their buttons

Under every board that shows a game (the replay of the *Games* tab, the game in focus in *Live*, a detached board,
the Board page), a row of small buttons goes to the start position, the previous move, the next move and the last
one, and turns the board over; their tooltips give the keys, which do the same: ← → Home End, and F to flip. Those
who prefer the keys hide the buttons with **Settings** > *Appearance* > *Navigation buttons under the boards*, a right
click on them, or the command palette (*Hide the navigation buttons under the boards*, and *Show…* to bring them
back). The mouse wheel over a move list scrolls the list, never the moves. **A** on any board opens its position on
the [Board](#board) page and analyses it.

### Version and new versions

**Settings** shows the version. *Copy* copies it with your operating system for a bug report. Choose whether to
check for new versions. By default Fastchess-GUI never checks. You can ask for a notification or have it download
and install updates when you quit. Both options check GitHub at launch, at most once a day. You can check manually
at any time, read the release notes or hide a version.

The download runs in the background. Resume it after a network interruption. Fastchess-GUI verifies the signature
and the archive before offering to restart. You can also close the program later. Installation waits for other
windows and running tournaments, including those left in the background. Your profile, engines and books stay in
place, including in portable mode. You can go back to the previous version in **Settings** until the next update.

Automatic installation requires an official release with its file list in a writable location. Otherwise use the
download page or your package manager. On macOS move the app to Applications first.

### Reporting a problem

*Report a problem…* (in **Settings**, on the **Log** page, in the command palette, and in the message of a failure
at startup) opens a new issue on GitHub in the browser, from the bug report form, already filled with the version,
the system (operating system, processor, memory, graphics card and driver) and the last lines of the log. Read it
before sending it, remove what you do not want to show (paths, engine names) and say what you did, what you
expected and what happened. The program sends nothing itself. Ideas go to the same place: *New issue*, *Idea*.

### Window size and place

The window opens as it was left: its size, its place on the screens, maximized or not. When the screen it was on is
gone (a monitor unplugged), it opens in the middle of the main one; when its size no longer fits the screen (a lower
resolution), at the default size. The panels dragged out of it, such as a detached board, come back where they were
too (`layout.ini`), and into the window when their screen is gone. Wayland does not let a program choose its
window's place: there, only the size and the maximized state come back.

### Drawing the window

The window is drawn with OpenGL 3.2. Where there is none (a virtual machine without 3D acceleration, a remote
desktop, an old server), the program draws it through SDL's own renderer instead: Direct3D 11 on Windows, OpenGL
2.1, or the processor alone. The log says which, and why OpenGL was not used; **Settings** > Rendering shows it too,
with the graphics card's name when OpenGL draws. *Software rendering* there (or `--software` on the command line, for
one launch) has the processor draw the window from the next launch, for a graphics driver that fails or crashes. It
uses more processor time, redraws only what changes (and what moves, such as clocks, 15 times a second rather than
30 while the mouse and keys rest), draws square corners, and the panels of the workspace float inside the main window
rather than onto another screen. Under Wayland (and on macOS) the processor's picture is still shown through the
graphics driver; if there is none, start the program with `SDL_VIDEODRIVER=x11`. When no way of drawing works, a
message says so before the program ends.

### Appearance

**Settings** > *Appearance* chooses how every board of the program looks (the live mosaic and the game followed,
the detached boards, the big screen, a game replayed in *Games*, the *Openings* tab, the openings of a book), with
a small board beside the choices showing them:

![Settings > Appearance: the brown board and the Celtic pieces](screenshots/appearance.png)

- **Board**: the colours of the squares, for the light theme and for the dark theme each (the board of the theme in
  use is drawn). A preset (*Blue grey*, the colours of the earlier versions; *Brown*; *Blue*; *Green*; *Grey*), or
  *Custom*: a click on *Light squares*, *Dark squares* or *Last move* opens a colour picker, and changing a colour
  makes the board a custom one from the colours it had. *Last move* is laid over the two squares of the last move,
  its transparency letting the square's colour through.
- **Pieces**: a set built into the program (*Cburnett*, the default; *Chessnut*; *Celtic*; *Fantasy*; their authors
  and licenses in the tooltip and in `ATTRIBUTION.md`), or *Your own folder…*: a folder of 12 SVG pictures named
  `wK.svg`, `wQ.svg`, `wR.svg`, `wB.svg`, `wN.svg`, `wP.svg` and `bK.svg` … `bP.svg` (white and black king, queen,
  rook, bishop, knight, pawn). The pictures are drawn with nanosvg, as the built-in ones: plain shapes, fills,
  strokes and gradients; no text, filters or embedded images. When a file is missing, larger than 1 MB or not a
  picture that can be drawn, the page says which and why, the default pieces are drawn meanwhile, and *Read again*
  reads the folder once the files are fixed. The web page of the broadcast keeps the default pieces.
- **Move sounds** (off by default): *A sound for each move* plays a short knock for each move of the game followed,
  in *Live* and on the big screen, and a heavier one for a capture; not for every game of the mosaic. *Volume*, and
  *Try a move* / *Try a capture* to hear them. The sounds are made by the program (no sound file); the sound device
  is opened only while they are on, and when there is none the log says why and the program stays silent.

- **Figurines in the notation** (on by default): the moves of the Board page, in its moves and its analysis's lines,
  are written with the pieces of the set chosen above (Nf3 becomes a knight and f3); off, with letters.
- **Logos** (off by default): *The engines' logos in Live and on the big screen* draws each engine's logo, chosen on its
  card (see below), beside its name in *Live*, on its cards and on the big screen; off, the names alone. The broadcast
  web page shows them either way.

The command palette has these choices too (*Board colours: Brown*, *Pieces: Celtic*, *Turn the move sounds on*, *Show
the engines' logos*…). They are kept in `settings.json` in the profile; the folder of pieces is kept relative to the
program's folder in the portable mode.

**Engine logos**: the card of an engine in the **Engines** page has *Logo* > *Choose…*, a PNG, JPEG or SVG picture of 2
MB at most (4096 pixels each way at most), shown beside the engine's name in *Live* and on the big screen when *Logos*
is on (above), and on the broadcast web page. The picture is copied into the folder `logos` of the profile, so the
original can be moved or deleted and the profile moved whole; *Remove* takes it away (and its copy, unless another
engine has it). The logo can be changed while the engine plays. While the logos are off, the card says so, with *Show
the logos*.

### The 3D board

**Settings** > *Appearance* > *3D board* > *The Board page's board in 3D* draws the board of the [Board](#board) page
in three dimensions, as a photograph of a real board (off by default; every other board stays flat). The graphics
card computes it by path tracing: the picture refines for a few seconds while nothing moves, a few milliseconds of the
card each frame, then the card rests; while the board turns, a coarser picture stands in. The small board of
*Appearance* is then drawn in 3D too, so that the choices beside it show as they change:

- the lighting, as photographers light a still life: *Studio*, *Low key*, *High key*, *Showroom*, *Window light*,
  *Golden hour* or *Tournament hall*;
- *Exposure*: brighter or darker than the lighting makes it, in stops, each one doubling or halving the light;
- *Quality*: the samples the picture is made of before it rests, 512 by default; fewer spare a processor's graphics
  during tournaments;
- *Varnish*, from waxed and matt wood to a coat that shows the lights, and *Gloss*, from satin to a mirror;
- *Default* brings the exposure, the quality, the varnish and the gloss back as they were; the lighting stays.

What the flat board shows is on it: the eval bar, the last move, the piece picked up and where it may go, a king in
check, the analysis's arrows, which show faintly through the pieces, the reply the engine that played the move
expected in dashes, the move's judgement as a badge above its square, and the frame of a line shown instead of the
game. A left click picks a square as on the flat
board, on a piece or on the board behind it, and a piece can be dragged, its ghost following the pointer (see
[Board](#board)). The right button held while the mouse moves turns round the board (a
right click without moving still lets go of the piece picked up), the wheel comes closer, and a click of the wheel
brings the view back; flipping the board (F) turns the camera half way round.

The 3D board needs OpenGL 3.3. Where the window is drawn without it (the software renderer of
[Drawing the window](#drawing-the-window), some virtual machines and remote desktops), the boards stay flat and
*Appearance* says why. The pieces are clarkerubber's Staunton-Pieces, under the MIT license; *Appearance* links to
them.

## Keyboard shortcuts

| Keys | Where | What they do |
|---|---|---|
| <kbd>Ctrl</kbd>+<kbd>K</kbd> | Everywhere | The command palette |
| <kbd>F1</kbd> | Everywhere | This guide, at the section of what is under the mouse; again: closes it |
| <kbd>F11</kbd> | Everywhere | Full screen, and back (a detached board's own window when it has the keyboard) |
| <kbd>Ctrl</kbd>+wheel, <kbd>Ctrl</kbd>+<kbd>+</kbd>, <kbd>Ctrl</kbd>+<kbd>-</kbd> | Everywhere | Interface size; <kbd>Ctrl</kbd>+<kbd>0</kbd>: back to 100 % |
| <kbd>Enter</kbd>, <kbd>Escape</kbd> | A number field | Work out the value; give the field its value back |
| <kbd>Alt</kbd>+<kbd>←</kbd>, <kbd>Alt</kbd>+<kbd>→</kbd> | The guide panel | Back, forward |
| <kbd>Ctrl</kbd>+<kbd>F</kbd> | The guide panel | Search the guide |
| <kbd>Escape</kbd> | The guide panel | Close it |
| <kbd>↑</kbd> <kbd>↓</kbd>, <kbd>Page Up</kbd> <kbd>Page Down</kbd> | The command palette | Choose |
| <kbd>Enter</kbd>, <kbd>Escape</kbd> | The command palette | Run, close |
| <kbd>←</kbd> <kbd>→</kbd> <kbd>Home</kbd> <kbd>End</kbd> | A board showing a game | Previous move, next move, start, last move |
| <kbd>F</kbd> | A board | Turn it over |
| <kbd>A</kbd> | A board | Open the position on the Board page and analyse it; on the Board page: start or stop the analysis |
| <kbd>End</kbd> | The game in focus in *Live* | Back to the current move |
| <kbd>Ctrl</kbd>+<kbd>V</kbd> | The Board page | Paste a FEN, an EPD line, a PGN or a list of moves |
| <kbd>G</kbd> | The Board page | Analyse the game, pass after pass; again: stop |
| <kbd>X</kbd> | The Board page | Show or hide the threat |
| <kbd>N</kbd>, <kbd>Shift</kbd>+<kbd>N</kbd> | The Board page | The next, the previous move the analysis marked |
| <kbd>Escape</kbd> | The Board page | The game back after a line was shown; put down the piece picked up |
| <kbd>←</kbd> <kbd>→</kbd> | The big screen | The previous or next game |
| <kbd>+</kbd> <kbd>-</kbd> | The big screen | Larger or smaller text |
| <kbd>Escape</kbd> | The big screen | Leave it |
| <kbd>Tab</kbd>, arrows, <kbd>Enter</kbd>, <kbd>Space</kbd> | New tournament | Move between the rows, lists and buttons; open a row or a list |
| <kbd>Ctrl</kbd>+<kbd>↑</kbd>, <kbd>Ctrl</kbd>+<kbd>↓</kbd> | The participants | Send the participants selected to the top, to the bottom |
| <kbd>Alt</kbd>+<kbd>↑</kbd>, <kbd>Alt</kbd>+<kbd>↓</kbd> | The participants | Move them by one place |
| <kbd>Delete</kbd> | The participants | Remove them |
| <kbd>Menu</kbd>, <kbd>Shift</kbd>+<kbd>F10</kbd> | The participants | Open the participant's menu (its own settings) |
| <kbd>Ctrl</kbd>+<kbd>F</kbd> | The library of the setup | Go to its filter |
| <kbd>Enter</kbd> | The library of the setup | Add the engines selected, or the first one shown |
| <kbd>Ctrl</kbd>+<kbd>A</kbd> | The library of the setup | Select every engine shown |
| <kbd>Ctrl</kbd>+click, <kbd>Shift</kbd>+click | Lists | Select several |
| <kbd>Delete</kbd> | The Engines page | Remove the engine selected (after a confirmation) |
| <kbd>Enter</kbd>, <kbd>↑</kbd> <kbd>↓</kbd> | An engine's console | Send the line; bring the earlier lines back |
| <kbd>Ctrl</kbd>+<kbd>C</kbd> | The headless mode | Stop after the games being played |

## The home page

The **Tournaments** page is a control room: what runs and what needs you come first, then the rest.

- **Getting started**, until a first tournament is started: the steps of the [Quick start](#quick-start) (add
  engines, set up a tournament, start it), each with its button and ticked once done, and *Read the quick start*,
  which opens it in the guide panel. *Hide* puts the card away.
- **Pause all**, beside *Open a folder…* and *New tournament*, pauses the running tournaments (no new game pair
  starts, the games in progress play to the end) and holds the queue: no queued tournament starts until **Resume
  all**, which resumes them and lets the queue go on, at once if a tournament ended meanwhile.
- **Cores**: the machine's hardware threads, and those the games being played take, the rest free. A game takes
  the `Threads` of its engine that has the most, since the two engines think in turn; the bar shows each tournament's
  name and its count, the cursor the details.
- **Needs action**, when something does, each with its fix in place: an engine that cannot start (see [An engine
  that cannot start](#an-engine-that-cannot-start): *Try again*, *Withdraw…*, *Replace…*, *Engine log*); the
  tournament an error or an engine stopped, with what stopped it, *Open the engine*, *Open the log*, *Resume*, *Open*
  and *Hide*; a drive too full for a night of games (under 1 GB free, or under 2 % of a drive under 500 GB), the
  tournaments folder's or a running tournament's, looked at every minute, with *Open the folder* and *Change the
  tournaments folder…* (where new tournaments go, as in **Settings**).
- **Running**: a card for each running tournament: its name, format, time control and state, a progress bar with
  the games played of those planned and the games being played, when it ends, and who leads: the first of the
  standings with its rating against the field and its points (a knockout: the players left; a team match: the
  teams' score and its Elo), the engine ahead in a match with its Elo and the score, or the LLR of an SPRT with its
  bounds, then the Elo and the score. *Open* goes to its workspace, *Pause* pauses it. A tournament that can be
  resumed shows instead under *Interrupted*, with *Resume*. See [Several tournaments at
  once](#several-tournaments-at-once) for the weights and the cores of each.
- **Queue**: the tournaments waiting, each with its length and when it starts, and when everything ends (see
  [Queue and relaunch](#queue-and-relaunch)).
- **Last finished**: the last five tournaments finished, with their result: a match's score, the SPRT's decision,
  a knockout's winner (of its final), a team match's score, or the first of the standings with its points of its
  games. *Relaunch with…* for a match, *Clone* (see [Queue and relaunch](#queue-and-relaunch)) and *Open*.
- **Health**: the crashes or hangs, losses on time and illegal moves of the last 24 hours, the memory free and
  installed, and the engine processes running; then the engines that lost those games, the three with the most,
  with *Open the engine* and *Open the folder* (the tournament's `logs` folder keeps the engine log of every game
  that ended badly). A loss on time before move 20 is told apart: it is more often an engine set up wrong (too many
  threads, a hash too large to allocate in time, a network loaded at every game, a slow start) than its time
  management.
- **All tournaments**: every tournament of the profile, newest first, with *Open*, *Clone*, *Folder* and *Delete…*; its
  title folds it. The result of a finished one shows at the cursor, over its state. *Delete…* says what goes (the games,
  the results and the settings: the tournament's folder) and moves it to the system's trash, from where it can be put
  back; when the trash does not take it (a removable or network drive on Windows), it offers to delete it for good. A
  tournament playing, here or in another program, is not deleted.

The command palette has these actions too: *Pause all*, *Resume all*, *Relaunch … with…* for the last matches
finished, *Clone …* for the tournament shown and the last finished, *Open the tournaments folder* and *Change the
tournaments folder…*.

## Engines

The **Engines** page is the engine library: the list on the left, the card of the engine chosen on the right.

### Adding and checking engines

**Add…** registers a UCI executable. The engine is started once to read its name, author and options. Options
are edited in a table: modified values are highlighted, and only values that differ from the engine default are
sent with `setoption` once per engine process. `Threads` and `Hash` come first.

- **Duplicate** makes a second entry for the same binary, with other options (a different `Hash`, a skill level,
  a different network file…). Entries are named after the UCI `id name` when first added and can be renamed.
- **Check** starts the engine, measures how fast it answers `uci` and `isready`, and has it play one move; then it
  runs fastchess' UCI compliance steps (`id name` and `id author`, positions from a FEN and with moves, `go` with
  each clock, info lines with an integer score…), up to the first that fails. The result (✓ or the error) stays
  next to the engine with its date, and *UCI compliance report* lists the steps, with what the engine wrote after
  a failed one. An engine spoken to in xboard only gets the first part.
- For UCI, the last step asks for a legal move after 150 full moves. The `!` symbol marks advice about versions, Hash
  (256 MB), option defaults or bounds. Local checks also flag extra DLLs to supply with a Windows executable
  and processes still running two seconds after `quit`. Advice never fails the check.
- **Console…** talks to the engine, outside any tournament: it is started with the library's program, arguments
  and working directory, and a UCI engine gets `uci` and then the library's option values. Lines typed are sent as
  they are (Enter; Up and Down bring the earlier ones back), and the log shows every line with its time, those sent
  marked `>` and the error output `!`. Buttons send the usual commands (`isready`, `position startpos`,
  `go depth 10`, `go infinite`, `stop`…; WinBoard's for a WinBoard engine, spoken to in its own protocol unless
  *Through the adapter* is ticked) and the position of the Board page. *Copy* and *Save…* keep the log. The
  console shows in place of the engine's settings (*Settings* goes back to them, the console staying open); *Close*
  ends the engine. While a tournament runs, what the engine searches takes cores from its games: the console says
  so. Its engine is not one of the tournament's processes: the end of a tournament does not end it.
- **Quick test** plays a short match against the engine itself or another one: 10 games from 5 positions (one
  with an en passant capture), through the same code as a tournament, shown in its workspace while it plays.
  The result stays next to the engine: its score, its losses on time, crashes and illegal moves, and time
  used. Its mate PVs are checked (see *Check the mate PVs* in [PGN and misc](#pgn-and-misc)). Only the last
  quick test is kept, in `tests/` in the profile (with the engine logs of its games that ended badly).
- Choose 10+0.1 (percentage of time used) or 40 moves in 20 seconds, repeating (total seconds used). Against
  itself, errors and time count for both copies and the score is the first copy’s. **Copy report** copies both
  dated results and the check details. Review engine output for private paths before sharing.

### A large library

- **Groups**: free labels separated by commas (`pool A`, `list 40/15`…). The list can be filtered by group or searched,
  and a group can be added to a tournament in one click. *Notes*: anything to remember about the engine. *Logo*: a
  picture shown beside its name in *Live* and on the big screen when the logos are on, and on the broadcast web page
  (see [Appearance](#appearance)).
- **Search and filters**: every engine search (the library, and the engine lists of the other pages) finds a name,
  the name the engine reports, its author, its program path or its notes; the state filter shows the engines that
  work, failed or changed, were never checked, have lost their program, speak WinBoard, or are inactive. Ctrl or
  Shift click selects several engines: *Check* (one after the other, never while a tournament plays), *Add to a
  group…*, *Remove…*. *More…* checks those never checked (*Check those not checked*) and removes the missing
  programs. A string option holding a file or a folder (`EvalFile`, `SyzygyPath`…) has a *…* button.
- **Inactive** (on the card, or from the right click for all the engines selected): the engine stays in the library,
  greyed, but is left out of the engine pickers (setup, suites, quick test, relaunch, adding an engine to a running
  tournament) and of *Check those not checked*. A tournament or a setup that has it already keeps it.
- **Uses a GPU** (on the card): a network engine that plays on a graphics card, such as Lc0. No more such engines
  play at once than the *GPUs* of **Settings**, in a tournament and across tournaments (see [Several tournaments at
  once](#several-tournaments-at-once)); from the next tournament it joins.
- **Reference Elo**: the engine's rating on a list you trust. A tournament or the rating list can be anchored on it,
  and the games of a tournament carry it in their `WhiteElo` and `BlackElo` tags (copied when the engine joins).
  *Import…* > *A rating list, for the reference Elo…* sets it for many engines at once (see [Importing engines and
  ratings](#importing-engines-and-ratings)).

### Starting engines

- **Reading the options** never blocks a start. *Resume* starts at once: a tournament plays the engines copied in
  its folder. *Start*, the queue and the quick test wait only for the read of an engine they play, read first; any
  other read or check is interrupted and done again later. A start that waits says so on its button (*Waiting for
  …*, with *Cancel*), and another start is refused meanwhile. A start also waits for a running test suite, and a test
  suite does not start while the quick test runs or a start waits. Reads, checks and test suites run beside the
  tournaments, which play in processes of their own. A queued engine can be read next from its menu.
- *Restart the engine for every game* starts a new process for each game instead of reusing it. Otherwise a
  tournament keeps one waiting process per engine that still has games to play, up to 32 (plus two per game being
  played), and closes an engine after its last game: in a knockout as soon as its match is lost, in a Swiss once it
  has no game left in the last round.
- *Start timeout (s)* (60 by default) is the time an engine is given to answer `uciok` when it starts and `isready`
  at the start of each game; a slow starter (a large network to load) needs more. An engine that fails to start is
  tried again three times, 10 s apart, with the same timeout; a pause holds the tries, without using them up. Then
  its games are set aside and the others go on (see [An engine that cannot start](#an-engine-that-cannot-start)). A
  tournament created afterwards copies the timeout into its participants.

### Rebuilt programs

- **Moved or rebuilt programs**: the library remembers each program (size, date, CRC32). A program that is no
  longer there is marked **!** with *Locate…*, and a tournament does not start with it. A program that changed
  (a new build, or another file under the same path) has its options read again automatically.
- **What a new build changed**: when the new read differs from the one before, the engine is marked **Δ** and its
  card lists the differences until *Dismiss*: its new `id name` (with *Rename it* when the engine was named after
  the old one) and author, each option whose default, bounds or choices changed (before and now), the options new
  and gone, and your value of each (the value of a gone option is dropped; one the new build no longer accepts is in
  orange). For an option whose default changed, or whose value no longer fits, choose *Keep my value* (or *Keep the
  old default* where you had none: it plays as before) or *Use the new default*; *Keep my values* and *Use the new
  defaults* choose for all. The notice goes once every choice is made, unless it has more to tell. Several builds
  before it is dismissed make one notice, against the read before the first. *Failed or changed* in the state
  filter shows these engines too, and the command palette has *What changed*, *Keep my values*, *Use the new
  defaults* and *Dismiss what changed* for each.
- **The programs of the tournaments**: each tournament records the programs it was started with. The setup's
  summary warns of an engine whose program changed since its last tournament (the newest one of the tournaments
  folder that played this program), with *What changed* when its card has a notice. Resuming a tournament with a
  program rebuilt or missing since says so in its header, with *Continue* (the notice closes) and *Pause*; the
  tournament does not stop by itself.

### Importing engines and ratings

**Import…** > *An engine list…* reads the engine list of another program: ChessGUI (`ChsGUI_Eng.TXT`, with the
options of `ChsGUI_Cfg.ini` next to it), cutechess and Banksia (`engines.json`), Arena (`ArenaENG.cfg`, in Arena's
folder: each engine's program, arguments, protocol and, for UCI engines, the option values set in Arena) and other
INI style lists. A list that gives no engine says so, with the formats read and *Every engine of a folder…* to
try instead.

*Every engine of a folder…* takes every program found in a folder, and remembers the folder: *Refresh: the new
engines of the folder* then offers only the engines added to it since. The engines found are listed first, to untick
those to leave out; engines already in the library (same program and arguments) are skipped; the options of the
others are read; WinBoard engines are imported too.

*Import…* > *A rating list, for the reference Elo…* reads a rating list, pasted or opened: a rating list's text
version or its web page (saved or copied), Ordo's output (text or CSV), or a CSV of `name,elo` lines. A name of the
list is a library engine with the same name, or the only one whose name is the same letter case and spaces aside
(as for the players of imported PGN files, see [Ratings](#ratings)). The preview shows each engine's reference Elo,
old and new, ticked to be set, and the names of the list that are no library engine. The names of a list often carry
their build (`64-bit 4CPU`): rename the engines to match them if needed.

### WinBoard engines

**WinBoard engines** (xboard protocol, CECP) are played like the others. The *Protocol* of an engine is found
out when it is added (*Automatic*), or chosen: UCI or WinBoard. fastchess only speaks UCI: a WinBoard engine is
started through a translation built into fastchess-gui (`fastchess-gui --wb2uci ENGINE [ARGS]`, which fastchess
starts in place of the engine), and its options, `memory`, `cores` and Syzygy path become UCI options. It drives
the engine the way WinBoard does: protocol 2 features, or protocol 1 for engines that send none; positions with
`setboard`, or edit mode; moves in coordinates or SAN; `level`, `time`/`otim`, `st`, `sd`, `nps`; thinking
output, resignation. Engines marked ↔ in the list are WinBoard engines.

- An engine of protocol 1 without `setboard` nor edit mode (TSCP, for instance) can only start from the initial
  position: give it openings as moves (a PGN book), not as positions (EPD).
- Chess960 for an engine with the `fischerandom` variant: `variant fischerandom`, positions in X-FEN, castling as
  `O-O`/`O-O-O`, as WinBoard sends them.
- *Scores from White's side*, among the engine's options: for the old engines that give their scores from White's
  point of view rather than the side to move's, as the protocol asks; their scores as Black are reversed.
- An engine that asks to be started again for every game (`feature reuse=0`) gets *Restart the engine for every
  game* ticked when it is added.
- `FCG_WB2UCI_LOG=FILE` in the environment writes every line exchanged with WinBoard engines to `FILE`.

## Books

**Add…** registers an opening book (EPD, PGN or Polyglot `.bin`) under a name, with a description; for a PGN
book the number of plies kept and *Variations as lines of their own* (see [Openings](#openings)), for a Polyglot
book the depth its lines are followed to. The setup's *Openings* section then offers the books of the library by
name, with their number of openings (any other file can still be chosen). *Remove* takes a book out of the library
and leaves the file alone.

### Checking a book

The book chosen is read in the background, with fastchess' own readers (so its openings are exactly those a
tournament plays), and checked:

- **illegal positions**: not one king of each colour, pawns on the first or last rank, the side not to move in
  check;
- **duplicates**: the same position as an earlier opening, by transposition included;
- **colours reversed**: an earlier opening with the colours swapped (a book meant to be played twice, colours
  reversed, does not need both);
- **games already over**: no legal move, or not enough material to mate.

fastchess leaves the openings whose position cannot be played out of a tournament (a FEN or EPD line without a
king or otherwise malformed, a king that could be taken, a PGN game whose FEN tag is invalid), with one warning per
book; they are counted here as illegal positions. A PGN game whose moves stop parsing (a malformed or ambiguous
move) keeps the moves before it. The lines of a PGN book that start with `%` (escape lines, which the PGN standard
makes comments; the AVT books have some) are ignored, by the tournaments too, and the Books page counts them (*lines
starting with %, ignored*). A PGN book read without its variations counts those a tournament would not play
(*variations not played*, and in how many games); with *Variations as lines of their own*, they are among its
openings, and checked as the others.

Its openings are listed below, every one or only those with a problem, searched by part of a FEN or by moves (a
PGN book shows its moves in SAN); a click shows the position on a board. *Use it for the next tournament* puts it
in the setup (with its variations as lines of their own if ticked, and Chess960 for a Chess960 book). *Save a cleaned copy…* writes an EPD book without the illegal
positions, the duplicates and the finished games (and, if ticked, the positions with colours reversed), and adds
it to the library. *Run as a test suite…* opens an EPD book in **Suites**.

### Creating books

**Create…** writes books for the library (also in the command palette):

- *Generate Chess324 book*: Larry Kaufman's Chess324. The kings and the rooks stay on their usual squares, so
  castling is the usual one; the queen, the bishops and the knights of each side are shuffled on the other squares
  of its back rank (the b, c, d, f and g files), the bishops on squares of opposite colours. That makes 18
  arrangements a side, White's and Black's chosen independently: *All 324 positions*, or *Only the 18 symmetrical
  ones*, where Black's pieces stand on the same files as White's. They are ordinary positions, written to an EPD
  file (offered next to the books of the library, or in `books/` in the profile) and played by any engine, without
  Chess960.
- *Build a Polyglot book…*: a Polyglot book (`.bin`) from the games of a PGN file, as Polyglot's `make-book` does,
  with the conversion that turns the participants' PGN books into Polyglot books. Its form, in place of the book's
  details, takes the PGN file (the PGN book chosen in the list, if any), the **depth** (the plies of each game that
  go into the book), the **minimum games** a move needs in its position to be kept (Polyglot's `-min-game`; the
  others are left out as played too rarely), the **weights**, *by score* (the points of the side that played the
  move: a win 2, a draw 1, a loss 0, as Polyglot counts; games without a result are left out, and so is a move whose
  games were all lost) or *by count* (the number of games that play it), and, if ticked, a **rating**: only the
  moves of a player rated at least that much count, by the game's `WhiteElo` or `BlackElo` tag (a player without
  one is left out). *Build…* asks where to write the book (next to the PGN file by default), then reads the games in
  the background, with its progress and *Cancel*, beside the form and at the end of the list; the book, sorted by
  key as the format wants, is then added to the library, its options in its description. The console says how many
  games went into it, how many the options left out and how many could not be read.

## Board

The Board page shows one game or one position, from anywhere: **A** on any board of the program (a game of the
*Live* tab's mosaic or the one followed, the board of the *Games* tab, of the *Openings* tab, of an opening of a
book) opens its position here and analyses it; on the Board page, A starts and stops the analysis. *Back to the
tournament* (or *Back*) returns to the page it came from. Its board can be drawn in 3D: see
[The 3D board](#the-3d-board).

The board is on the left, with the players above and below it; on the right, from the top, the analysis, the moves
(with the table of the moves, the review of the game and the games of the file in tabs), and the game graph. The
page's subtitle tells what the game is: its event and round, its result, its time control, its ECO code and opening,
and how it ended.

A move is played on the board with the mouse: a click on the piece then one on its square, or the piece dragged there.
While it is dragged, it follows the pointer and the square it would land on is tinted; let go anywhere else, it goes
back, still picked up, to be moved by a click. On the 3D board, a translucent ghost of the piece follows the pointer,
floating above the board and passing behind the pieces in front of it, the image staying as it is; the piece itself
moves when it is let go.

### Opening, pasting and setting up a position

- **Open a PGN…** reads any PGN file (a file can also be dropped on the window), in the background with a progress
  bar: a file of millions of games takes a few seconds, and its games are listed in a tab beside the moves, filtered
  by what is typed (every word found in the players, the event, the site, the date, the round, the opening, the
  ECO code or the result). A click shows a game. The evaluations of its moves draw the graph: the cutechess and
  fastchess comments (`{+0.35/18 1.2s}`) and the `[%eval 0.35]` of lichess and ChessBase (from White's side, `#-3`
  for a mate) are read, the clocks of `[%clk 0:01:23]` too. Its variations are kept (see
  [Variations](#variations)). A game whose FEN tag cannot be played is refused, and the moves of a game stop at the
  first that cannot be read.
- **Paste** (Ctrl+V on the page) reads the clipboard: a FEN, or the four fields of an EPD line; a PGN of one game or
  more (listed like a file's); a list of moves from the initial position, in SAN with or without numbers
  (`1. e4 e5 2. Nf3`) or in UCI (`e2e4 e7e5`). A position that cannot be played is refused with the reason (a king
  missing, a pawn on the first rank, the side not to move in check). Castling rights whose king or rook is not on
  its usual square, or written as files (`HAha`), make it a Chess960 position. A `.fen` or `.epd` file can be dropped
  too.
- **Edit the position** sets up a position on the board: a click puts the piece chosen (a second click takes it
  away), a right click takes it away; the side to move, the move number, the castling rights (offered only when the
  king and the rook are where they need to be), the en passant square (only behind a pawn that just moved two
  squares) and Chess960. The FEN below follows the board, and a FEN typed there sets it. *Done* is offered once the
  position can be played, and puts it on the board.
- *Copy PGN* (at the right of the moves' tabs) copies the game shown, with its tags, its moves (the engines' scores
  as comments when it has them) and its variations.
- **The board**: the buttons under it and ← → Home End go through the moves, and F (or the last button) turns it
  over; a click on a piece and on a square plays a move (a pawn that promotes asks for its piece). *Copy FEN* copies
  the position.

### The players

Above and below the board, when the game has players: each one's name, its engine's evaluation of its last move
(White's score and the depth, as a chip), the move it played and the time it took, or *to move*, and at the right its
clock after its last move, framed while it has the move. The clocks are those of the moves' `[%clk]` when the game
has them; otherwise they are rebuilt from its `TimeControl` tag (`300+2`, `10+0.1`: seconds and increment) and the
time of each move, book moves taking none.

### The analysis

An engine of the library searches the position shown and follows the board. The card starts with *Analyse*
(A), then shows its engine and one button with its *Threads*, *Hash* (0: the engine's own) and *Lines* (MultiPV), which a click opens: the analysis's
own settings, kept for the next time, which change neither the engine of the library nor any tournament (the
library's other option values are sent as a game sends them). At the right, the threads the Board page uses out of the
machine's, in the warning colour while a tournament runs (its tooltip says how many threads the tournament's games
take: the analysis competes with them).

The search shows as tiles (depth and seldepth, nodes, speed, time, tablebase hits, how full the hash is), the chances
of a win, draw and loss when the engine gives them (`UCI_ShowWDL`), and each line: its score (White's, the best one
set apart), its depth and its moves on two lines, with figurines (see [Appearance](#appearance)). Hovering a move of a
line shows the position after it on the board, framed; a click plays the line up to that move. The first move of each
line is drawn as an arrow, the best one darker (**Settings** > *Appearance* > *The analysis's arrows on the Board page*
turns them off; the lines still show the moves).

**Threat** (X) has another process of the engine search the position with the turn passed: the opponent's best move,
were it to move again, drawn as a red arrow and written under the lines (none while the side to move is in check).

The analysis waits while another page is shown, and goes on when the Board page comes back; *Stop the analysis* (or
A) stops it, and a dot on the rail's *Board* button tells when it runs. Its engine is not one of the tournament's
processes: the end of a tournament does not end it. Stopped, the engine stays started for the next search, with its
hash table (and a network engine's GPU memory): the power button beside the engine, *Unload the engine* (also in the
command palette), ends it and the threat's.

### Analysing a whole game

**Analyse the game** (G, in the graph's header) has the analysis engine (its threads and hash,
one line) search every position of the game in the background, first for 20 ms each, then again four times longer
at each pass (80 ms, 0.3 s, 1.3 s, 5 s…), up to the time chosen with the arrow beside the button or in the command
palette (0.3 s, 1.3 s, 5 s, 20 s per position, or *until stopped*): the graph comes in a second or two and sharpens at each pass. The positions
go from the last to the first, which lets the engine's hash hold what comes after a position (measured: about 16 %
closer to long searches than from the first to the last, for the same time), the position on the board first. The
graph's header tells the pass, the time per position and the progress, and a thin band under its time strip what each
position got; *Stop* (or G) stops it.

Each move is judged by the winning chances its mover lost, from the analysis's scores before and after it (lichess'
measure: 50 % at 0.00, about 59 % at +1.00): 10 points lost is an inaccuracy (`?!`), 20 a mistake (`?`), 30 a blunder
(`??`), marked after the move, on the graph and on the board; the move the engine would have played is never marked.
A move is judged on the last complete pass; a mark the last pass changed is hollow until the next one confirms it.
N and Shift+N (or the buttons beside the navigation) go to the next and the previous marked move.

Each complete pass is kept with the game (in `analyses/` in the profile): the same game, opened again from anywhere,
shows it at once, and G goes on from the passes done. The analysis runs on its own thread with its own engine
process, its threads counted in the core budget; the board's analysis (A) pauses it, and when A searches a position
of the game longer than the pass did, its value takes that position's place.

**Several analyses**: *+ Engine* in the graph's legend has another engine of the library analyse the game too, for as
long at each pass. Each analysis has its colour on the graph and on the board (its best move as an arrow while the
board's analysis is off), its line in *This move* and its accuracies in the review. They go pass by pass together, all
at once when the cores allow, one after the other otherwise. One analysis judges the moves (the first; a right click on
another in the legend makes it the judge, or removes it); a mark is hollow when the analyses do not all judge the move
alike. Win chances compare engines better than centipawns, which differ from one engine to another: they take each
engine's WDL when it gives one.

### The game graph

Under the moves, the graph of the game, the same as in *Live* and *Games*:

- **Evaluation**: the judging analysis as a white and black area (White's advantage above the line, Black's below),
  each engine that played as a curve of its colour at its own moves, the other analyses as dashed curves; the marked
  moves on the curve; values beyond ±6 drawn along the edge in the warning colour. Without an analysis, the area is
  the two engines' evaluations averaged.
- The book moves hatched, the phases under the axis (the opening; the middlegame from the first position with at most
  10 pieces besides the kings and pawns, or fewer than 4 on a back rank; the endgame from at most 6, as lichess
  divides a game), the zone the tablebases know tinted, the move numbers along the bottom.
- Under the axis, the time of each move: White's up, Black's down.

Its tabs: *Win chances* (from the WDL when the engines give it, lichess' formula otherwise), *WDL* (the shares the
engines reported, White's wins at the bottom), *Time* (with the decision time), *Depth* (with the seldepth), *Nodes*,
*Speed*, *TB hits*, *Agreement* (how far apart the two players' evaluations are, each move against the one before,
and the analyses' at each position) and *PV agreement* (how many plies of an engine's PV repeat what the other's
predicted); those the game has no values for are left out, and those that do not fit go in the `⋯` menu. Hovering
tells the move and what each engine said; a click or a drag goes to the move. A click on a curve in the legend hides
or shows it; the arrow at the right folds the graph.

### This move

Under the moves, about the move shown: what the engine that played it said (its score, depth and seldepth, time,
nodes, speed, tablebase hits, as the PGN has them), the line it expected after it, each analysis's verdict (the share
of the winning chances lost, the judgement, the best move and its score), and with the tablebases the result after the
move and whether the move kept the one before it. *Show* lays a line on the board without touching the game: the
position after it, the board framed, what it is written over it. ← → Home End and the buttons under the board then go through
the line; Esc, a click on the board or a move clicked in the game brings the game back. On the board, the move's judgement is a badge on its square, and the reply its engine expected
a dashed arrow.

### Variations

A move played on the board where the game went another way starts a variation: the game stays as it came, with its
analyses and its graph. The moves show the variations in brackets after the move they replace, nested and numbered; a
click on a move goes there, and *Back to the game* returns to the position the variation leaves. A right click on a
variation's move promotes it (it becomes the line it branches from, whose moves after it become the variation),
deletes it with those branching from it, or copies it. *Copy PGN* writes the variations, and those of an opened PGN
file are read (comments, numbers, annotations and results skipped; a move that cannot be played ends its variation
only). The graph, the analyses and the judgements are the game's; on a variation, the graph marks where it leaves the
game.

### The moves, the table and the review

**Moves** writes the game as flowing text: figurines (see [Appearance](#appearance)), the book moves greyed and the
end of the book marked, the judgements in colour, the current move framed; hovering a move tells what its engine said
and its judgement. **Table** lists each move with its engine's score (White's), depth and time, a bar for the time,
the marked moves coloured.

**Review**, once the game is analysed: for each side its accuracy (lichess': each move's from the winning chances it
lost, the moves of the sharp moments weighing more), its inaccuracies, mistakes and blunders, its average loss in
centipawns, the share of its moves the analysis would also play, its engine's average depth and time; its accuracy in
the opening, the middlegame and the endgame; with several analyses, the accuracies each one gives. Then the key
moments, each a click away: the turning point (the move that lost the most, with the best move), the other mistakes
and blunders, where the two engines disagreed by 1.5 pawns or more for two moves in a row, the start of the endgame
and of the tablebases. *Who saw it first* tells, for the turning point, at which move each engine that played and
each analysis first gave the side that gains a pawn or more. *Copy PGN with the analysis* writes the game with each
position's evaluation (`[%eval]`), the judgements as NAGs and, after a marked move, the line the analysis preferred;
*Copy as BBCode* gives the review for a forum.

### Tablebases on the Board page

With the Syzygy folders of the setup (*Adjudication* > tablebases), the Board page probes each position of the game:
the graph tints the zone the tables know, *This move* tells the result after the move and whether the move kept the
one before it or spoiled it, and the review marks where the tables take over. Each position is probed as if a capture
or a pawn move had just been played, which is exact except where the 50-move rule is near. The tables are those of the
program's process: they are not probed while a tournament plays in it.

### Playing a game from a position

**Play a game…** plays a game from the position on the board between two engines of the library, or between you and one
(see *Human* below) (*White* and *Black*, `<->` swaps them with their clocks), with a clock for each (minutes and an
increment in seconds; *The same for both*, or one each for time odds), and, if ticked, a second game with the colours
reversed. The engines are started with the library's option values, a WinBoard engine through the adapter. The board
follows the game as it is played (going back in it stops following until its end is reached again, or *Back to the
current move* is clicked), with the clocks, the side to move's search and *Stop*, which ends the game without a result.
A game ends by mate, stalemate, insufficient material, the 50-move rule, a threefold repetition, an illegal move, an
engine that stops, or a loss on time (the clock given 0.1 s for the move to come through). Each game is appended, as it
ends, to a PGN file in `games/` in the profile (named after the date and the engines, with a `Termination` tag), which
*Open the games* lists on the board.

The games are played by fastchess-gui's own engine client, apart from any tournament: they run while one plays,
without touching it. Their threads (the larger of the two engines', as they take turns) count in the core budget;
when the running tournaments' games and the analysis already fill the machine, the card says so and offers *Play
anyway* instead of *Play*. The analysis stops when a game starts, as it would compete with its engines.

**Human**, first in the lists of *White* and *Black*, is you: you play that side yourself, your moves made on the board
with the mouse, on the flat board as on the 3D one (a pawn reaching the last rank asks for its piece). The board turns
so that your side is at the bottom at each game (*Flip* still turns it), takes your pieces only at your turn (the card
says *Your move*), and a click while you look at an earlier move brings it back to the game. Your clock runs as an
engine's would, a loss on time included: give yourself more time than the engine by unticking *The same for both*. While
you play, what the engine thinks is kept back (its score, depth and line, so the evaluation bar and the graph's curve
too); the finished game has it, ready for *Analyse the game*. *Resign the game* ends it at any moment, won by the
engine; with a second game, it follows, your colour reversed. Your games are saved under your login name, and only the
engine counts in the core budget. There is no takeback, and the engine plays at its full strength unless its card sets a
lower one (`UCI_LimitStrength` and `UCI_Elo`, or `Skill Level`, where it has them).

## Test suites

The **Suites** page runs an EPD test suite: positions with their best move (`bm`), the moves to avoid (`am`), or,
for the Strategic Test Suite, the points of several moves (`c0 "f5=10, Be5+=2"`).

- **Suite**: an EPD file, or an EPD book of the library. The lines without a legal position or without one of
  these operations are left out (their number is shown).
- **Engines**: any number of engines of the library, with their options; *Hash* and *Threads* force a value on
  every one (0 = each engine's own).
- **Time**, **Nodes** or **Depth** per position. *Found for (plies)*: a search stops once a solution has stayed
  the engine's first move for that many more plies of depth (0 = every search takes its whole time).
- **Automatic concurrency**: with a time, physical cores − 1 divided by the engines' threads; with nodes or a depth,
  every hardware thread. When **Settings** › *Cores outside tournaments* chooses some cores, the suite's engines keep to
  them, and the count is one per core chosen, or per thread.

A position is solved when the engine's final move is a solution: one of `bm`, none of `am`, or, with points only,
the move with the most. Its time to solution is when the engine settled on that move. The grid shows the
positions against the engines, ✓ with the time to solution or ✗ with the move played, and the STS points; the
totals come first: positions solved, their average time, and the STS score. A finished run is kept in `suites/`
in the profile; *Compare with a saved run…* adds the columns of an earlier run of the same suite, to compare
versions of an engine. *Export CSV…* writes the grid.

## New tournament

**Tournaments → New tournament** opens the setup: a card of folded rows saying how the games are played, the
participants with the engine library beside them, and a live summary on the right (number of games, games per
engine, estimated duration, openings, common settings, time odds). The setup of the last tournament is kept, so
testing two versions of one engine again is: choose A and B, **Start**.

Everything on the page can be done from the keyboard: Tab and the arrows move between the rows, the lists and the
buttons, Enter or Space opens a row or a list, and the keys of the [participants and the
library](#participants-and-the-library) work there. **Start** creates the tournament and plays it; **Add to the
queue** keeps it for later (see [Queue and relaunch](#queue-and-relaunch)).

### The summary and its checks

The summary gives the memory the hash tables can take: two engine processes per game played at the same time, and
the engines waiting for their next game, each with its `Hash`. Above the free memory it warns (the system will swap),
naming the engine with the largest `Hash`; above the memory installed the tournament does not start. `--run` says the
same. When the memory budget of **Settings** lets fewer games play at once than the concurrency, the summary says how
many (each game takes the `Hash` of its two engines and what their processes take besides), and so does the
*Concurrency* row; the same for the games with an engine that uses a GPU, against the *GPUs*. It also names the
engines whose program changed since their last tournament (a new build), with *What changed* when the engine's card
lists new defaults or options (see [Rebuilt programs](#rebuilt-programs)).

What would go wrong is said with the engine, the resource and the fix, a button under the line (the command palette
lists the same fixes):

- a program or a working directory not found: *Open the engine* (its card on the Engines page), *Locate…*; an
  opening book not found: *Locate…*;
- an engine whose own `Threads` (its setting, else its default: some engines take every core) is above the threads
  each game has with the games played at once (the physical cores with a clock and several games at once; every
  hardware thread for a game alone, whose two engines think in turn), or above half the hardware threads when
  several games play at once: *Lower Threads to N* sets the engine's option in the library, *Open the engine*.
  `Threads` given by the setup beyond the machine get *Lower Threads* where they are given (the participant's cell,
  the common settings). When one game at a time would hold them, *Play one game at a time* sets the concurrency to 1
  instead, the engines keeping their threads. The participants list marks such an engine with a *!*, the match's
  engines are flagged under them;
- an option value an engine refuses (out of its range, not one of its choices, an option it no longer has):
  fastchess does not send it, and the engine plays with its default;
- the Syzygy tablebases the tournament uses: the adjudication's folders and what each engine's `SyzygyPath` points
  to (several folders separated by `;` on Windows, `:` elsewhere). For the pieces used (the adjudication's *Max
  pieces*, else the largest tables found), every WDL file (`.rtbw`) must be there, and no file cut short (a Syzygy
  file is 16 bytes more than a multiple of 64 long; engines leave out a file of another size, and some stop when they
  meet it): *Syzygy 6 pieces: 14 files missing in D:\TB (KRPPvKR.rtbw…)*, *Adjudication up to 6 pieces, but only
  5-piece files found*, *SyzygyPath of Alpha points to a folder with no tablebase files*, with *Open the folder* and
  *Lower to 5 pieces*; the tooltip lists the files. These are warnings: the adjudication and the engines do without
  the missing files. Only an adjudication without a folder, or whose folders hold no table, stops the tournament at
  its start (fastchess refuses it): *Locate…* chooses another folder. The folders are read in the background, and
  again every few seconds while the summary is shown.

A start refused names the same problems, with their fixes and *Open the log*. Each problem has a **?** that opens its
entry in [Troubleshooting](#troubleshooting).

### Profiles and templates

**Profiles.** The first five rows, *Format*, *Time control*, *Openings*, *Adjudication* and *Engine settings*, are
each a named profile: its list chooses one, the line beside it says what it plays ("40 moves in 15 min, repeated",
"draw 40/8/10 cp · TB 6 pieces"; its tooltip gives the same as cutechess and fastchess write it, `tc=40/900`,
`-draw movenumber=40 movecount=8 score=10`), and ✎, or a click on that line, opens the details in place under it.
A change made for this tournament only puts a dot beside the profile, and its list and its details offer *Update*
(the profile takes the change, for every tournament and template that uses it), *Revert* and *Save as profile…*
(under a new name). The program comes with presets:

- time controls: 10+0.1 and 60+0.6 (fishtest's short and long tests), 2+1, 40/4, 40/15 and 40/20 (40 moves in 4,
  15 or 20 minutes, repeated, as rating lists play them), and 200k nodes per move;
- formats: SPRT gainer [0, 3] and non-regression [-5, 0], a match of 1000 games, a round robin, a gauntlet, a Swiss
  of 9 rounds, a knockout and a team match;
- adjudications: none, a standard one (a draw from move 40 after 8 moves within 10 cp, a loss after 3 moves at
  600 cp) and the same with the tablebases up to 6 pieces;
- engine settings: each engine's own, or Hash 16, 64 or 256 MB with 1 thread and the engines' own books off;
- openings: no book, or Chess960's 960 positions.

A profile of yours saved under a preset's name takes its place; deleting it (from its list, after a confirmation)
brings the preset back, and the setups and templates that used it keep its values. Profiles are kept in
`profiles.json` in the profile folder, and the command palette (Ctrl+K) lists them: choosing one applies it to the
setup. The palette also opens each row of the setup by its title, and loads or saves templates. The Syzygy
directories are in no profile: they belong to this computer, and the adjudication and the engines share them. The
*Concurrency* and *PGN and misc* rows hold what is this tournament's only.

**Template** and **Name**, beside *Start*: a template is the whole setup, a profile for each section plus what no
profile holds (the name, the participants, the concurrency, the PGN files, the broadcast). The menu loads one or
saves the setup as one (*Save the setup as a template…*, which asks before replacing a template of the same
name), and the command palette loads them too. A section that played as its profile when the template was saved
follows that profile, so updating a profile updates every template that uses it; a section changed for that
tournament keeps its own values. Templates saved by earlier versions load as they were, and their sections get the
profiles they play like. An empty name is made from the engines.

### Format

The tooltip of each format says what it is.

- *Match*: two engines, A (the engine under test; every statistic is from its point of view) and B (the baseline).
  A fixed number of games, until you stop it, or an SPRT: elo0, elo1, alpha, beta, model (`normalized` uses nElo
  bounds like fishtest and OpenBench, `logistic` classic Elo, `bayesian` BayesElo) and an optional maximum number of
  games. The SPRT gainer and non-regression profiles give the usual bounds, and the line under the bounds tells how
  many games the test is likely to last. *Calculator…* draws, as fishtest's SPRT calculator does, the probability
  that H1 is accepted and the expected number of games against the true Elo difference, from an expected draw ratio
  and the RMS bias of the openings; *Use these bounds* copies the bounds it was given back to the setup.
  *Elo bias* (0 by default) is added to both bounds, to test against a version known to be stronger or weaker by
  that much: [0, 3] with a bias of 5 gives the SPRT [5, 8], which the summary, the overview and the headless mode
  write `SPRT [0, 3] + 5`; the calculator and the line under the bounds take it into account. *Min games* (0, none,
  by default) holds the decision until that many games are played, the LLR still computed and shown, to guard a
  short test against an early lucky stop: an LLR beyond a bound before then is said under the LLR bar and the match
  goes on; once the games are there, the next pair that ends with the LLR beyond a bound ends the match. A maximum
  of games below the minimum ends the match without a decision. This is the quickest way to compare two versions of
  an engine, and nothing else is needed. *Colours* (*Alternate* by default) says who has White: A and B in turn, or *A
  always White* or *B always White*, as fastchess' `-noswap` (and `-reverse`), for odds games where the stronger engine
  must always have the handicapped side, or an opening tried from one side. The games still go in pairs, both with the
  same colours, but each game has an opening of its own, the next of the book (as fastchess' `-games 1`): the pairs and
  their statistics stay, the score includes White's advantage, and the RMS bias, which reversing the colours cancels
  out, is not shown. The summary and the match's header say it.
- *Round robin*: every engine plays every other one, *Cycles* times, each time two games with colours reversed
  (what cutechess calls rounds, of 2 games per encounter). The rounds follow Berger tables, so every engine plays
  once per round.
- *Gauntlet*: the first *Tested engines* (the seeds) play every other one, the others do not play each other.
- *Swiss*: a number of *Rounds*. Each round is two games, colours reversed, against an engine with a similar score;
  nobody meets the same opponent twice when it can be avoided. With an odd number of engines, the lowest ranked
  engine without a bye yet gets one, worth a point.
- *Knockout*: engines are seeded in their list order, the top seeds get the byes when the field is not a power of
  two, and the first two seeds can only meet in the final. A match is *Game pairs per match* pairs of games; a tied
  match gets one more pair at a time, up to ten, after which the higher seed goes through.
- *Team match*: two teams of engines, to compare one family of engines, or a set of versions, with another as a
  whole. *Pairings*: *Everyone against everyone*, every engine of a team against every engine of the other team, one
  opponent per round (a Scheveningen system; the teams may differ in size), or *Board by board*, the first engine of
  each team against the first of the other, the second against the second and so on (teams of the same size). Each
  pairing is played *Cycles* times, each time two games on the same opening, colours reversed; the colours of the
  first game alternate from board to board and from one cycle to the next. *Team A* and *Team B* name the teams
  ("Team A" and "Team B" without a name); beside them, how many engines each has. The teams are made in the
  participants list: the upper half of the list is team A, the lower half team B (team A gets the odd one), until
  engines are put in a team.

### Participants and the library

**Participants**, with the **Library** beside them (under them in a narrow window). Each participant is a line: its
place (a star for the seeds of a gauntlet), its name, its reference Elo, what it plays differently from the common
settings ("Hash 512 MB · 80 % of the time") and ⋯, highlighted when it has settings of its own. ⋯, a right click, or
the Menu key opens them: its own `Hash`, `Threads`, fixed nodes or depth, time odds (a percentage of the time
control, for a clock), its own *Book*, *This engine once more, with another book*, the moves and *Remove*. The list
order is the seeding: drag participants to reorder them (seeds first), or press Ctrl+Up or Ctrl+Down to send them to
the top or the bottom, Alt+Up or Alt+Down to move them by one. Ctrl or Shift click selects several; Delete (or
*Remove*) removes them.

In a team match the place is the team and the board, A1, A2… for team A, B1, B2… for team B, in the list's order
(board by board, A1 plays B1). The ⋯ menu puts the participant in a team; *Team A* and *Team B* under the list put
the participants selected in one, and *Halves* makes the teams again from the halves of the list (the command
palette offers the same). An engine added once teams are chosen joins the smaller one. The summary says how many
engines each team has, and a start is refused, with the reason, when a team is empty or, board by board, when the
teams differ in size.

The library lists the active engines with their reference Elo, sorted by name or by Elo (click the column), a `!` on
those with a problem (program missing or rebuilt, last check failed: the tooltip says which) and a ✓ on those that
play already. The filter searches the names, the names the engines report, their authors, programs, notes and groups
(Ctrl+F gives it the keyboard; Enter in it adds the engines selected, or the first one shown); a chip per group shows
only that group, and *Add all shown* adds the whole group. Double-click an engine, or select several with Ctrl or
Shift (Ctrl+A: all those shown) and press Enter, to add them; or drag them to a place among the participants.
*Suggest…* selects the N active engines that work and whose reference Elo is closest to the first participant's (the
engine under test of a gauntlet), 150 at most away by default; Enter adds them. For a match, the library fills A,
then B (B is replaced when both are chosen), and an engine dragged onto A or B takes its place.

### Participants' own books

*Book*: an opening book of the participant's own, like Cute Chess' `book=`/`bookdepth=`: a Polyglot (`.bin`) or PGN
book of the Books page and how deep it is followed, in plies from the start of the game, the tournament's opening
included (*all*: as long as the book has a move; for a PGN book, its games' first 40 plies). A PGN book is first
turned into a Polyglot book: each game's moves up to that depth, each move weighted by the number of games that play
it; games with an illegal move are left out and counted. This runs in the background as soon as the book is chosen
(progress on the *Book* button, in its popup and in the summary) and is kept in the profile's `book-cache` folder
until the file or the depth changes; a start that comes before the end waits for it. A book that cannot be prepared
shows why in its popup, with *Try again*; each start also tries again. A tournament plays from the book prepared when
it was started or resumed, even if the PGN file changes meanwhile.

While the position is in that book, the participant plays the book's move at once, chosen by the book's weights as
the *Randomness* of the openings makes them (also in the *Book* popup, the same for every book of the tournament: see
[Openings](#openings)); then its engine takes over. The tournament's openings, if any, are played first, by every
engine; EPD books only give those and are greyed in the list. To compare books with one engine, choose *This engine
once more, with another book* in its ⋯ menu: each copy plays as `<engine> (<book>)`, so its results and rating stay
apart. In a match the *Book* buttons sit next to A and B, and an engine can play itself with two books. Book moves
are marked `{book}` in the PGN; hovering a name in the standings shows its book. WinBoard engines can have one too.

### Engine settings

*Hash* and *Threads* forced on every engine, for a match too (0 = each engine's own; a participant's own, from its ⋯
menu, comes first); *Syzygy tablebases for the engines* gives the tablebase directories (the same as the
adjudication's) to every engine with a `SyzygyPath` option, and *Engines' own books off* sets `OwnBook` to false
where it exists, so that every game is played from the tournament's openings. Both are off by default.

### Time control

Base time and increment in seconds, optional moves per period, and a margin before a game is lost on time; a fixed
time per move (`go movetime`, with the same margin); a fixed number of nodes per move; or a fixed depth in plies
(`go depth`), which no engine can lose on time.

### Concurrency

The number of games played at the same time. In automatic mode it is measured at startup:

- fixed nodes or depth: one game per hardware thread, since Hyper-Threading does not change the moves played;
- with a clock: physical cores − 1, so that engines do not slow each other down.

*Cores* chooses the processors the engines may use: *All cores* (the default), *P-cores* or *E-cores* on a machine
that has both (Intel since its 12th generation, Apple silicon, ARM's big and LITTLE cores), or *Chosen…*: a list as
`taskset -c` writes it (`0-7,16-23`), with a map of the cores grouped by the cache they share, where a click takes a
core in or out and a group's name chooses that group alone (the half of an X3D processor with the large cache in one
click). The tournament's process keeps to them, and so do the engines it starts. On macOS, which keeps no program on
given cores, *E-cores* runs the engines in the background, as `taskpolicy -b` does: cooler and longer on battery,
slower when the Mac is busy; there is neither *P-cores* nor *Chosen…*. On some of the cores, the automatic number is
one game per core chosen with a clock, one per thread chosen at fixed nodes or depth, and the field stops at the
threads chosen. A tournament keeps its choice, which its line in the lists and its header show: resumed on a computer
that cannot follow it (P-cores on a machine with one kind of core, a processor it lacks), it plays on every core and
says so on its header and in its log. A tournament on a machine of **Settings** has no *Cores*.

The row and the line under the field say which rule chose the number. *CPU affinity* (off by default; not on macOS,
which has none) pins every game to one processor, among the cores chosen, shared by its two engines since they never
think at the same time.
fastchess only supports it for single-threaded engines, so it is turned off automatically when an engine has
`Threads` > 1. A warning appears when concurrency × threads exceeds the hardware threads (or, with a clock and
several games at once, the physical cores). A game alone may use every hardware thread: its two engines think in
turn and slow no other game down, so the line under the field only says that beyond the physical cores the
hyperthreads add little speed. *Run on* chooses the machine the tournament plays on (see [A tournament on a
machine](#a-tournament-on-a-machine)).

### Openings

An EPD, PGN or Polyglot (`.bin`) book (an opening suite), random or sequential order, the number of plies kept from a
PGN book, the starting index and the random seed (0 = a new order for every tournament). Every opening is played
twice, with colours reversed (in a match whose *Colours* are locked, each game from an opening of its own).

A Polyglot book is followed from the initial position to a depth (8 plies unless set), leaving out the moves that
weigh less than a tenth of the best one of their position; the positions reached are written once to
`<book>-<N>plies.epd` in the tournament folder and played like an EPD book. In random order they are written in the
order they are drawn, each once: a line comes the sooner the likelier it is, by the weights of its moves, so that a
tournament that plays only part of the book plays its main lines first; the seed draws the same order again. In
sequential order they keep the order of the book. *Randomness* (−100 to 100, 0 by default) says how the weights
count, as Polyglot and Cute Chess choose a book move: 0 the weights as they are, −100 the best move of each position
only (one line, unless several share the best weight), 100 every move alike (the rare moves come back); in between,
−50 squares the weights and 50 takes their square roots. It chooses the moves of the participants' own books too, and
is shown for them even with an EPD or PGN book; the summary says it, and the line under the standings copies gives
the book with its depth and, for a Polyglot book, this randomness.

*Variations as lines of their own* (a PGN book; off by default) makes each variation of its games an opening too:
the moves before it, then its own to its end, after the game's main line, nested variations as well; a line the
plies cut to one its game already gave comes once. Without it, only the main line of each game is played, and the
summary says how many variations are not played, with *Play its variations*. The lines are written once to
`<book>-lines.pgn` in the tournament folder, cut at the plies, and played like any PGN book, which the line under
the standings names with its variations. To try several moves in one position, write them as variations of one game
(`12...Qc7 (12...d6) (12...d5) (12...f6) (12...O-O)`), untick *Random order*, and every one is played as often as
the others, in the book's order, each twice with colours reversed; the *Openings* tab then gives the results of
each. The participants' own PGN books count the moves of their variations with it too, as those of their games
(each move once per game); it is shown for them even without a PGN book.

In a round robin, a gauntlet, a Swiss or a team match, *The same opening for every pair of a round* gives every game
pair of a round the same opening (board by board, a cycle is one round: every board plays the same opening), the next
of the book for each round, so that no engine gets easier openings than the others of its round (an engine added
later catches up in rounds of its own, each with its opening).

*Flag unbalanced openings* (off by default) shows, as the games come, the openings that decide the game by
themselves: a game is flagged when it ends if both engines saw the same side ahead by at least the score (200 cp by
default) for each of their first moves after the book (4 by default; a participant's own book moves count as book
moves). It reads the engines' scores, so an engine that gives none flags nothing; the results are not changed. The
*Games* tab filters such games (*Unbalanced opening*), the *Openings* tab marks their openings with a `!` and counts
them, and the overview counts the games. *Play the pair again from another opening* voids such a pair once its two
games are played (they stay in the PGN files and the journal, as any voided game) and plays it again from an opening
at the end of the book (in the book's playing order), which the tournament would play last, so that the openings of
the pairs to come do not move; at most three times for one pair, after which the pair counts, flagged. The console and
the overview say how many openings were replaced.

### Chess960

Fischer random, in the openings: without a book, the 960 starting positions in random order (written once to
`chess960.epd` in the tournaments folder); with a book, its positions. Every engine must play Chess960: UCI engines
with the `UCI_Chess960` option, WinBoard engines with the `fischerandom` variant. The summary names those that do not,
and such a tournament does not start.

### Adjudication

Draw (from a move number, for N consecutive moves, under a score), resign (N consecutive moves above a score,
optionally both engines agreeing), a maximum number of moves, and Syzygy tablebases.

### PGN and misc

- Event name: its tooltip names the two PGN files every game is written to.
- *Also append every game to*: a PGN file of yours that every tournament adds its games to, like cutechess'
  `-pgnout` (never overwritten, in the ChessBase / Lichess or cutechess comment style), in schedule order: the two
  games of an opening side by side, rounds in order, whatever order they end in. A game waits there until those
  before it are written; a resume carries on; when the file cannot be written (locked, moved), the games wait and the
  tournament goes on, with a warning in the overview. A crash or a power cut while games are appended never writes
  them twice: the resume checks the file and completes a write cut short, and never removes anything from it.
- Extra fields in the move comments (nodes, seldepth, nps, pv, tbhits, `wdl=W/D/L` for the engines that report it,
  and the decision time `dt=`: when the engine settled on the move it played), on by default since the charts of the
  *Games* tab read them (pv makes the PGN noticeably larger). With all of them off, a move's comment holds its score,
  depth and time only.
- *Restart an engine that crashes*, and *Stop the tournament when an engine cannot start* (off by default: see [An
  engine that cannot start](#an-engine-that-cannot-start)).
- Keeping the engine log of every game (it is always kept for the games that end badly).
- *Check the mate PVs*: a mate score's PV must have the right length and end in mate. Every PV is checked for illegal
  moves, moves after the end of the game and a best move that is not its first move; the moves with a wrong PV are
  marked in the Games tab and written in the log.

### Tips for the settings

- **Comparing two versions of an engine**: an SPRT, gainer [0, 3] for a change meant to gain, non-regression
  [-5, 0] for a simplification or a cleanup. A short time control (10+0.1) first, then a long one (60+0.6) for what
  passes. Use a book of balanced positions, not the starting position: every game would otherwise be one of a few
  openings.
- **Concurrency**: leave it automatic. With a clock, more games than physical cores less one make the engines slow
  each other down, and the results drift; with nodes or a depth per move, every hardware thread may play.
- **Threads**: 1 per engine for testing; many games of one thread each give more results per hour than few games
  of many threads. Give every engine the same `Threads` and `Hash` in *Engine settings*. To see how two engines play
  a position with all the machine, give them every hardware thread and set *Concurrency* to 1: they never ponder, so
  they think in turn.
- **Hash**: enough for the time control (16 to 64 MB at 10+0.1, 256 MB at 40/15 and longer); the summary says when
  the games' hash no longer fits in the memory.
- **Adjudication**: the standard profile saves time in long tournaments without changing the results much; leave it
  off to test an engine's endgames, or use the tablebases.
- **Openings**: random order with a fixed seed lets a test be played again exactly; *The same opening for every pair
  of a round* is fairer in a round robin with few cycles.
- **Several tournaments**: give the one that matters most a larger weight rather than pausing the others (see
  [Several tournaments at once](#several-tournaments-at-once)).

## Running a tournament

A running or opened tournament has a workspace with a header (name, progress, *Pause*, *Stop*, *Clone*, *Folder*,
*Layout*) and panels, shown by default as tabs:

| Tab | What it shows |
|---|---|
| Overview | The results so far and the statistics, the charts, the submission checklist |
| Standings | The standings as a table or a crosstable, an engine's opponents, the copies for a forum |
| Teams | A team match: the teams' score and the crosstable of the two teams |
| Bracket | A knockout: the bracket, round by round |
| Schedule | Every game pair, and the changes to the tournament |
| Broadcast | Live files, the TLCS server, the web page and lichess |
| Live | The games in progress |
| Games | The finished games, their filters, their replay and their export |
| Openings | The results by starting position |

### Overview

**A match**: Elo and nElo with their 95 % confidence interval, LOS, score, pentanomial counts, SPRT bounds and LLR.
*Statistics* (folded) gives fishtest's numbers from the games and from the pairs: score, Elo, nElo and BayesElo with
DrawElo, standard deviation per game, LLR of both, the variance ratio of pairs to single games, the RMS bias of the
openings, the kinds of balanced pairs and the pairs won over lost, which *Copy* includes. Then the charts: Elo and LLR
over time, game lengths, how games ended, and *Search per engine*.

**A tournament**: the standings (with *TF*, each engine's losses on time, in orange as soon as there is one; a *!*
beside an engine that crashed or played an illegal move), the Elo of each engine with its 95 % interval as a chart under
them, then *Search per engine*, progress by cycle or round, games per hour and time left, the latest results.

*Search per engine* gives each engine's average over the moves it searched, book moves left out: depth, NPS, time per
move, decision time and processor use; a click on a column sorts the engines by it. Beside its NPS, ×4 says the
engine searches with 4 threads: it counts more nodes than on one without being any faster, so compare its NPS with
engines that have as many. The NPS needs engines that give it, and *nps* in *PGN and misc* to be read back on a resume.

Both count the games from unbalanced openings, and the openings replaced, when the setup looks for them, with *Show*
for those games. A finished tournament adds a *Submission checklist*: all games played, every pair with both colours,
no duplicate games, no crashes, time losses or illegal moves (with buttons that open those games), the hash of each
engine (shown, not judged), ponder off, the opening book, the tablebases.

### Standings

Points, games, losses on time (*TF*), wins/draws/losses, ratings with their confidence interval, Sonneborn-Berger
(Buchholz for a Swiss), byes. *Table* lists them one engine per row; *Crosstable* (round robins, up to 200 engines)
shows every pairing. *Order:* by points, score % or seed order (which keeps the columns of a gauntlet's crosstable in
place). A click on an engine lists its opponents below: games, with White, with Black, + = −, points and %, with the
pairs of which only one game was played marked; a gauntlet opens with its seed selected.

*Copy* as text, or as BBCode for a forum post (with a line giving the format, time control, games and book), and in a
gauntlet *Gauntlet table as text* or *as BBCode, for a forum* (the seed, then its opponents by their own points, each
with points, %, Elo ±, W-L-D); *Export HTML…*. All have *TF* like the headless mode's standings, follow the order
chosen, and end with a line giving the games played of those planned, the draw rate, time control, book (with the
plies kept of a PGN book; for a Polyglot book its depth and how its moves were chosen, e.g. `book:Perfect2023.bin (8
plies, moves by weight)`) and event. The copies then sign with *fastchess-gui* and its version, and the gauntlet table
is ruled with = rather than -, so that a table posted on a forum is told apart from those of other programs.

### Teams

A team match only, in the *Standings* tab (where it opens) and atop the *Overview*: the teams' score, "Lynx 17½ – 18½
Otter", with the games played, team A's score %, the Elo difference that score stands for with its 95 % interval and
the LOS, counted on the pairs of games as the statistics of a match are (pentanomial); then each team's engines with
their games, points, %, rating and the points each scored against each engine of the other team (B1, B2… as columns,
the name at the cursor): the crosstable of the two teams. *Table* and *Crosstable* show the engines as in any
tournament. *Copy* and *Export HTML…* give the teams' scores and both teams' engines against each other, with the line
under them.

### Bracket and Schedule

*Bracket*, a knockout only: the bracket, round by round, with the score of every match. *Schedule*: every game pair
by cycle or round, with its state and the opening it plays (once started, or once its round started when the round
shares one), and the changes to the tournament (see [Changing a running tournament](#changing-a-running-tournament)).

### Live

The games in progress, as a mosaic of boards or one game in focus with the clocks, the running search of each engine
(depth, score, nodes, nps, PV in SAN), the move list and the game graph (see [The game graph](#the-game-graph)): the
two engines' evaluations, and in its tabs their win chances, time per move with the decision time, depth with
seldepth, nodes, speed, tablebase hits, how far apart they are, or how many plies a PV repeats of what the other
engine's PV predicted. The win/draw/loss shares (`UCI_ShowWDL`, switched on for the engines that have it when they are
added) follow each search line; the *WDL* tab draws them as bands, White's wins at the bottom.

Given the room (one game in focus, a large panel), each engine has a card: its logo as high as its name and clock (when
the logos are on, see [Appearance](#appearance)), what it does (thinking, or the move it played), its search figure by
figure (depth and seldepth, score, nodes, speed, the tablebase hits and the hash fill when the engine sends them, the
time spent on the move so far) and its whole PV; the engine that waits shows what it said when it played, with the
moment it settled on its move. Beside the mosaic, the panel keeps one line of figures and the PV's first 12 plies.
*Score of the side to move* | *Score of White*, at the right of the tab, sets the side of every score in it: the side to
move's, as fastchess writes them in the PGN, or White's; the evaluation bar and the big screen are always from White's
side.

Above the moves: the opening, the ECO code and name of the deepest position of the game that the table of named
openings has (book and engine moves alike, so that a transposition after the book is named too), with the book's last
move; and once the tournament's Syzygy tables (its adjudication's, else those given to the engines) know the position
shown, their verdict: the side that wins with the DTZ (the half-moves to the next capture or pawn move: Syzygy tables
have no distance to mate), or a draw, the 50-move rule counted from the game's own counter unless the adjudication
ignores it. Each position is probed once, outside the threads that play the games. In the list, each engine move has
its score, depth and time; hovering over it adds the moment the engine settled on it and the reply it expected (the
second move of its PV: fastchess plays without pondering). Book moves say *book*, a line marks the end of the book, and
the move being thought of says *thinking*.

The mosaic has a board for each game the tournament has played at once, not for each game the concurrency allows: with
fewer games than that, the boards grow. A board whose game ended keeps its final position until the next game of its
slot starts there: near the end of a tournament the boards stay in their places, each with the end of its last game.
When the boards would need a scroll bar, the mosaic takes width from the game in focus, down to 40 % of the page for
it.

Under the board: the 50-move counter (plies since the last capture or pawn move, out of 100), the material difference
with the pieces one side has more of, and the pieces left, marked *TB* when the tablebase adjudication can end the
game; *Details under the boards* adds them to the mosaic. Under them, the buttons through the moves (see [Boards and
their buttons](#boards-and-their-buttons)): the game in focus, or a detached board, can be stepped back while it goes
on (also with ← → Home End, a click on a move of the list or on the curve), the earlier position shown with its move
marked in the list and on the curve; *Back to the current move* (or End, or a click on the last move) makes it follow
the game again, as it does at each new game.

*Arrows* (on by default) draws the move the side to move is thinking of in its engine's colour and the reply it
expects, lighter, in the opponent's colour, on the board in focus and the detached ones (not the mosaic), when it
shows the current move. In a gauntlet, *Seed at the bottom* (on by default) shows each new game from the seed's side;
flipping the board (F, or its button) still turns it over until the next game. *Detach* opens a board in its own
window. A right click on a board ends its game with a result (see [Changing a running
tournament](#changing-a-running-tournament)). *Big screen* shows the game followed filling the window (see [Big
screen](#big-screen)).

### Big screen

For a television, a club or a stream, *Big screen* (in the *Live* tab, on a detached board, or in the command
palette) shows one game filling the window, light on black: the players' names and clocks in large type (the side to
move and its running clock in yellow, a clock under ten seconds in red), the evaluation bar, the evaluation, depth and
speed of the search, the last move framed on the board and written large, the opening, the engines' lines (*Lines*, on
by default: the side to move's as it searches, in yellow, the other's from its last move, two lines each at most), the
tablebases' verdict once they know the position, and the moves in large type, the last one marked; the result over the
board once the game is over. Its text follows the size of the window and has a size of
its own (*A-* / *A+*, or the + and - keys). It shows the game followed, or switches between the games in progress
every N seconds (*Every game in turn*), or follows *The most interesting* one: the closest to level, the longest of
those as close, kept while it stays so. The controls show for three seconds when the mouse moves (the pointer hides
with them); ← and → change the game, F11 makes the window full screen, Esc leaves. A detached board moved to another
screen (the television) shows it in its own window, F11 making that window full screen while the main window goes on;
docked in the main window, the main window shows it.

### Games

The finished games with their opening (ECO code and name), and a replay board: the buttons under it, ← → Home End
and F, or a click on a move or on the graph; the same details under it and the same game graph as in *Live* (see
[The game graph](#the-game-graph)), from the fields the PGN was written with: a chart whose field the tournament did
not write is in the graph's `⋯` menu, greyed, and says so with a button to the PGN options of the setup.

**Filters**: by result (wins, draws, losses, losses on time, crashes and illegal moves, adjudications, wrong PVs, and
the games of an opening flagged unbalanced when the setup looks for them); by what the evaluations tell (the engines
disagree by N pawns for 3 moves each in a row, an engine's evaluation swings by N pawns from one of its moves to the
next, the loser thought it was N pawns better; the game opens at that moment); and by opening (an ECO code or its
beginning, a range such as `B20-B99`, or words of the name).

**Export** of one, all or the filtered games: *Export all* proposes `<name>.pgn` next to the tournament's folder; the
tournament's own PGN files are refused as a target. *Export for a rating list…* writes the games as rating list
testers (e.g. CCRL) send them: `[Tester YYYY-MM-DD] Event (hash NMB) (book X) (egtb N-man).pgn`, a zip too if asked;
the players named as the lists write them, `<engine> 64-bit 4CPU` (editable for each participant), the rounds
numbered again, the `Event` and `Site` tags set, the voided games and the duplicates left out, and those lost by a
crash or a stall too unless unticked; the `PlyCount` of a game lost by an illegal move counts only the moves written.
The tester and the site are remembered.

*Engine log* opens the log of a game that has one (see [Files](#files)). A right click on a game plays it again, voids
it or sets its result (see [Changing a running tournament](#changing-a-running-tournament)).

### The Openings tab

Results by starting position: its game pairs, White's score, the draws, and how many pairs White won twice, Black won
twice (the opening favours a colour) or one engine won twice (it tells the engines apart), with the average length.
Sorted by any column, filtered to the unbalanced, the drawn or the decisive ones, or to those *Flagged unbalanced
during the games* (see [Openings](#openings) in the setup: marked `!`, their number beside the count, with the
openings replaced). *Export as EPD…* writes the positions shown, to keep them or to clean a book, *Without the
unbalanced* (on by default, shown once an opening is flagged) leaving out the flagged ones. A click shows the position
and its games. In a match whose *Colours* are locked, each game has an opening of its own: the count is of games, and
the columns and filters about pairs are not shown.

### Panels and layouts

Every tab is a panel. Drag one by its tab to dock it on a side of another panel or as a tab next to it, or drop it
elsewhere to float it (also onto a second screen on Windows and Linux/X11, not on Wayland nor with software
rendering). The game followed in *Live* comes apart in *Board*, *Players*, *Searches*, *Moves* and *Chart* panels; the
parts that have no panel open stay beside the mosaic in *Live*, and detached boards dock like the other panels. Close
a panel with the x on its tab; bring it back from *Layout* > *Panels*, or with *Show …* in the command palette, and it
comes back docked.

*Layout* also offers ready-made layouts (*Tabs*, as by default; *Follow a game*: the board on the left, the players,
searches and chart on the right, the standings under them; *Large tournament*: the mosaic beside the standings;
*Broadcast*: a large board with the players, searches and standings), *Save the layout as…* (your own, by name, kept
in `layouts.json` in the profile), *Delete* and *Default layout*. A panel taken out of the workspace stays on screen
on the other pages; the arrangement is kept between sessions.

### Processor use

While games are played, the processor time of every engine's processes (the engine behind a WinBoard adapter
included) is measured at each `go` and each move. The Overview shows, for each engine, the cores it keeps busy while
it thinks and the share of a core it uses while its opponent thinks, and warns when an engine uses clearly more cores
than its `Threads`, or thinks on its opponent's time (pondering it was not asked for, a background thread): what makes
a game unfair to the opponent and to the other games running. It needs 20 s of each to tell, and counts every game
played, in the window or headless (`--run`): what each game's engines used is written to `processor.tsv` in the
tournament folder, so a resume keeps it. It only warns; it never decides a game.

### Pause, stop and resume

**Pause** starts no new game pair. Games in progress play to the end, and so does the second game of a pair whose
first game has started, so a pause never throws a result away. **Resume** continues. **Stop** either finishes the
running games first, or stops now (the interrupted games are not counted and will be played again). While the running
games finish, no other game starts, not even the second game of a pair (played once the tournament is resumed), and
**Resume** takes the stop back.

A tournament stopped by an engine says which one in its header and on the home page, under *Needs action*:
*Interrupted: Alpha could not start: …* (after its last try), or *Alpha crashed or stopped responding (game 12)*
(without *Restart an engine that crashes*), with *Open the engine* and *Open the log*.

**Every tournament resumes exactly where it stopped**, after a stop, a closed window, a crash or a power cut: no game
is lost and none is played twice, and a half-played game pair is completed with the same opening and colours.
*Resume* on the home page continues it, with the statistics of the games already played: results, and the engines'
depth, time per move and NPS read back from the move comments (NPS only when the PGN records it, *nps* in *PGN and
misc*). When the program ended while a tournament was running (a crash, a power cut, a reboot, or quitting while it
ran), the next launch resumes it by itself, and the queue goes on after it: *Resume at launch the tournament that was
running*, in **Settings**, on by default. A tournament paused or stopped waits for you, and `--autostart` starts the
saved setup instead. A participant whose program was rebuilt or went missing since it joined is named in the header
of the resumed tournament, with *Continue* and *Pause*: its next games are played by the program as it is now, with
the options the tournament gave it.

### Several tournaments at once

Several tournaments can play side by side: a gauntlet beside an SPRT, two gauntlets at a time. *Start* on the *New
tournament* page starts another one while some play; *Resume* resumes one beside them. Each tournament plays in a
process of its own (`fastchess-gui --run <folder>` driven by the window), so a crash takes down that tournament only,
and the window, its engine checks, quick tests and test suites no longer wait for a tournament to end.

The workspace has **a tab per open tournament**, above its header: a dot while it plays (a pause sign while paused),
its status at the cursor, a cross to close one that does not play. The panels show the tab chosen; the command
palette lists the others (*Show …*, *Pause*, *Resume*). A finished tournament opened from the list takes the tab of
one only looked at. The home page has a card for each tournament playing, with its progress, its leader, *Open* and
*Pause*, and under them its **weight**, the cores its games use of those it may use, and what its next game waits
for; the *Cores* bar at the top shows each tournament's part (and the Board page's), and how many cores the
tournaments share. The *Log* shows the lines of one tournament, of the window, or all (each line of a tournament
carries its name); a tournament's lines are also kept in `fastchess-gui.log` in its folder.

**Sharing the machine**: the tournaments playing share a budget of cores, set in **Settings** (*Cores for the
tournaments*: the physical cores less one by default). Each gets one game's worth first while the budget allows, the
heaviest weight first; the rest goes by weight (a tournament of weight 2 gets twice the cores of one of weight 1),
none above its own concurrency, what one cannot take going to the others. A game counts as the `Threads` of the
larger of its two engines: one thinks while the other waits. A paused tournament keeps only what its running games and
the second games of their pairs need. A smaller share never interrupts a game: the tournament plays fewer games from
its next one. A tournament alone plays as many games as its concurrency says.

**Memory**: a game starts only when the `Hash` of its two engines, and what each engine process takes besides (64 MB,
and 8 MB per thread), fit in what the games playing leave of the memory budget (*Memory for the engines* in
**Settings**, 75 % of the installed memory by default), shared between the tournaments. The setup summary says how
many games the budget lets play at once, and the home page's *Health* card when games wait for memory.

**Cores outside tournaments**: the same choice as a tournament's *Cores*, in **Settings**, for the engines started
outside a tournament: the engine console, the suites, and the analysis and games of the Board page. Each engine takes
it as it starts; one already running keeps its cores.

**GPUs**: an engine marked *Uses a GPU* on its card (a network engine such as Lc0) counts against the *GPUs* of
**Settings**: no more such engines play at once than there are GPUs, in a tournament and across tournaments, while the
other games play beside them. The setup summary says how many games with a GPU engine that allows, and warns when no
GPU is counted, or when a game between two GPU engines needs more GPUs than the machine has (it then plays alone).

**Keeping them running**: closing the window while tournaments play asks what to do. *Keep them running and quit* (the
default) leaves each one playing in its process; the window shows them again, as they stand, at its next launch. *Stop
and quit* stops them, each to be resumed exactly where it stopped. The quick test stops either way. A tournament whose
process is gone by the next launch (a reboot, a crash) is resumed as any interrupted tournament. The broadcast of the
*Broadcast* tab runs in the window, for the tournament shown: for a broadcast that goes on without the window, start
the tournament from a terminal with the broadcast options (see [Headless mode](#headless-mode)).

### An engine that cannot start

A night left alone does not stop on one engine. An engine that does not start (a program moved or rebuilt, a network
file missing, a drive gone) is tried again three times, 10 s apart; then its games are set aside and the other games
go on. It is tried again every 5 minutes, one game at a time, and its games come back as soon as it starts. The
tournament header and the home page (under *Needs action*) say which engine, the error, and offer:

- **Try again**: at once, rather than at the next try (after fixing the program, say).
- **Withdraw…** and **Replace…** (round robins, gauntlets and team matches): the Schedule tab's change panel, set for
  that engine, with the impact shown before anything changes.
- **Engine log**: `logs/start-<engine>.log` in the tournament folder, what was sent to the engines of its last try and
  what they answered, their error output included (often the reason: a library or a network file not found).

The log and the desktop notification say when an engine is set aside. The tournament stops only when nothing is left
to play without the engines set aside, after one last try of each; its status and the notification at the end say so
(*Stopped: no game is left to play without …*), and the queue goes on with the next tournament. *Resume* tries every
engine anew. A pause holds the tries. *Stop the tournament when an engine cannot start*, in the setup's *PGN and
misc*, stops it at once instead, once the tries are used up.

### Changing a running tournament

The *Schedule* tab's **Change the tournament** panel works without stopping anything: running games go on and no
played game is lost. Each change shows its impact before it is applied.

- **Add an engine**: it plays the cycles already started (*Catch up*) or joins from the next cycle.
- **Withdraw an engine**: its remaining games are dropped; its games played so far count or not.
- **Replace an engine**: its games stop counting and are played again by the new engine.
- **Number of cycles**: more or fewer.
- **Play games again**: every game of an engine, or the losses on time and crashes.
- Right click on a game (here, or in the *Games* tab): play it again, void it (no replay), or set its result.

An engine added or brought in plays with the tournament's settings (its time control, Hash and Threads, shown under
the engine), or with *Settings of its own*: Hash, Threads, share of the time (or nodes, depth), as a participant's
own settings on the setup page. A tournament made before 0.6.6 did not record its settings: those of its first engine
stand in for them, which may have been its own.

In a team match an engine added joins the team chosen and plays every engine of the other team; board by board an
engine cannot be added (its board would have no opponent): replace one instead. A replacement takes the team and the
board of the engine it replaces; more cycles pair the engines still playing (board by board, on the boards of the
first cycle). The games a withdrawn or replaced engine played still count for its team, unless they are voided.

**Set the result** decides a game the program could not decide well: a hang it did not catch, a won ending the
engines keep shuffling, a game that ended for a wrong reason. Choose 1-0, ½-½ or 0-1 and give a reason; the points it
moves are shown before *Set the result* applies it. The standings, the crosstable, the ratings and the submission
checklist count the new result (an adjudication: a loss on time set to a draw no longer counts as one); the *Games*
tab marks it with a `*`, its tooltip giving the reason and how the game ended as played, and *Back to the result as
played* takes it back. A game being played is ended the same way: right click on its board in the *Live* tab, *End
with result* (also in the command palette for the game followed). The engine on move is stopped, fastchess ends the
game at once and it counts with the result chosen; the engine starts again for its next game. It needs *Restart an
engine that crashes* (setup, *PGN and misc*, on by default).

Voided games and results set by hand stay in the PGN files and the journal as they were played: the PGN files are
only ever appended to. What reads the games applies them: voided games are left out, and a result set by hand is in
every export (*Export game…*, *Export all…*, *Export for a rating list…*, the head-to-head export of the *Ratings*
page, the file of *Also append every game to*) with `[Termination "adjudicated by the operator"]` and the reason in a
comment before the result. **Undo the last change** is offered until the next game starts: nothing has been played
under the change yet, so it can be taken back exactly (games that were already running when it was made are kept). A
result set by hand can be undone as long as it is the last change, games played since or not (in a knockout, whose
next rounds follow from the results, until the next game starts); the *Games* tab offers *Undo* beside the game too.

### Queue and relaunch

The **Queue** on the home page holds tournaments to play one after the other: when one ends by itself, the next
starts (not after a stop or an error, nor while *Pause all* holds the queue). With *Start when cores are free*, the
next one starts beside those playing as soon as the budget of cores is more than they can take, each at its
concurrency. They can be reordered or removed, and the first started now when nothing runs. The home page tells when
the running tournament ends (*Ends about HH:MM (in …)*) and when the whole queue does, each queued tournament with its
length and, while the lengths before it are known, when it starts; the tournaments whose length cannot be known (an
SPRT without a maximum, nodes or depth per move) are counted apart.

**Relaunch with…** on a finished match (in its header, or under *Last finished* on the home page) plays it again with
another engine A, typically the next version, against the same engine B, with the match's other settings (those of the
*New tournament* page for a match started by an older version, which did not keep them).

**Clone** (in a tournament's header, under *Last finished* and in *All tournaments* on the home page) opens the *New
tournament* page filled with that tournament's setup, whatever its format: the participants with their own settings,
the time control, the openings, the adjudication and the rest, every value as it played. Its profiles are named, and
one changed since is marked as changed for this tournament. Change what should differ (another time control, the next
version of an engine, another book), then **Start** or *Add to the queue*. A tournament still playing can be cloned
too; one started by an older version, which did not keep its setup, cannot.

## Ratings

The **Ratings** page computes maximum likelihood ratings (the logistic model, draws as half a point, as Ordo does by
default) over every game of every tournament in the profile, and of PGN files imported. Engines are identified by
their name. The games counted can be narrowed at the top of the page, for every tab:

- a time control, a group of the engine library (the games between its engines), the last 30 or 365 days;
- *Imported games*: the games of the PGN files listed under *PGN files…* (a rating list's download, the games of
  another program), read from their headers; their engines are known by the names the PGN gives them, and a name
  that is a library engine's, letter case and spaces aside ("stockfish  17" for "Stockfish 17"), is that engine:
  its games count as the engine's and its reference Elo can anchor them. Nothing looser is applied by itself:
  "Stockfish 17 64-bit" stays a separate engine until you say which engine it is in *PGN players…* (beside the
  count of library engines, or in *PGN files…*). That window lists the players that are no library engine by their
  name, with a search: for each, *A separate engine* (the default) or a library engine. A name two library engines
  share, letter case aside, is shown in the warning colour for you to choose; a likely engine (its name begins the
  player's) is suggested as *Perhaps …?*, never applied. The window opens by itself after a PGN file is added when
  there is something to decide. The choices, a separate engine included, are kept with the engine (they follow a
  rename) and apply to every PGN file and to the rating lists imported for the reference Elo; the games are read
  again with them when the window is closed. The rating list says how many library engines the PGN files hold, its
  tooltip which;
- *Anchor*: the average at 0, or one engine at a fixed rating (by default the first engine with a reference Elo).

### Rating list

The list, with a minimum number of games. Besides Elo, ± and the games, each engine shows its score, its wins (+),
draws (=) and losses (−), its draw rate, *Opp.*: the average rating of the opponents it met, game by game, *LOS*: the
likelihood that it is stronger than the next engine of the list, from the two ratings and the covariance of their
errors (approximate beyond 1000 engines, as its tooltip says), and *Gap*: its Elo above the next engine. A click on a
column's header sorts by it (# keeps the place by rating); a right-click shows or hides columns (*Gap* is hidden at
first). A click on an engine opens its card.

*Copy* as text or BBCode, with *With a header* to put the header below above the list. *Export…*: CSV with every
column; an HTML page (light or dark) and Markdown (a table GitHub and forums show), both opening with a header that
tells how the list was made: the tournaments and PGN files counted, the games with White's and Black's wins, the draws
and White's score, the anchor, the filters, the minimum number of games, the date and the version; and *Games for
Ordo…*: the games counted as a PGN of headers, which Ordo and BayesElo read (`ordo -p ratings.pgn -o ratings.txt`).

### Engine card

An engine's card: its rating, its results overall and by time control, its losses on time, crashes and illegal moves
(each game opens in its tournament), its tournaments (each opens), its average depth, time per move and NPS read from
the move comments, and its rating after each tournament. The *Engines* page leads to it with *Its results…*.

### Head to head

Two engines against each other: the score, Elo and LOS, the pentanomial counts of the pairs they played both games
of, by time control and by tournament, their games (each opens in its tournament) and *Export the games…*.

### Progress

The rating of the engines ticked after each tournament they played, on a time axis: the versions of an engine side by
side.

## Broadcast

The *Broadcast* tab of a running tournament publishes it while it plays; the snapshot is refreshed twice a second.
*Game shown* picks the game sent to TLCS and the web page: automatic, or the one chosen in the *Live* tab.

### Live files

Written atomically in a folder of your choice, to publish anywhere (FTP, rsync, a website): `live.pgn` (the games in
progress), `standings.html` (standings and crosstable), `tournament.json` (everything, for scripts).

### TLCS server

UDP port, 16001 by default: the protocol of Tom's Live Chess Server, so TLCV and other TLCS viewers can follow the
tournament (board, clocks, PV, crosstable and the games played). It is checked against node-tlcv. *One port per game*
puts every concurrent game on a port of its own: game #1 of the *Live* tab on the UDP port, #2 on the next one, and so
on. Each port opens when its game starts, with its own limits on clients and logons, and gets the crosstable after
every game; *Game shown* then does not apply.

### Web page

TCP port: a page served by fastchess-gui itself, for any browser on the network, read-only and refreshed every
second. The followed game (the first in progress, or the one clicked) is in the middle: the board with the last move,
a king in check, the coordinates and the arrows; each player's clock in large type; each engine's evaluation in large
type with who is thinking, its search as tiles (depth/selective depth, nodes, speed, time, tablebase hits, hash) and
its line of play; and the moves, with the book moves in italics. Step through the moves with the arrows under the
board or the ← → keys (▶ past the last move goes back to the game as it is played), turn the board with ⇅ or F, and
copy the game's PGN or the position's FEN.

Beside the game, tabs show the standings and crosstable, the charts of the followed game, each engine's search on
average per move with its anomalies, the next games of the schedule (a Swiss or a knockout pairs its later rounds as
it goes), the statistics and anomalies of the games played, and the event. Every game in progress is shown below,
with a small evaluation bar beside each player. *Moves* switches the moves between letters (Nf3) and figurines (♘f3),
and the theme follows the system or is set to light or dark; the browser remembers these choices. The page loads
nothing from elsewhere and works on phones. *Download the games (PGN)* gives the tournament's PGN file, up to the last
game recorded. `state.json`, which the page reads, holds all of it for scripts. The engines' logos (see
[Appearance](#appearance)) show beside their names, as small PNG pictures the program makes from them and serves
itself; the page learns only those of the tournament's engines.

### lichess

A lichess broadcast, with lichess' board, evaluation bar and chat, for anyone on the internet. It needs a personal
API token with the `study:write` scope (*Create a token on lichess…*), kept in `settings.json` in the profile only,
saved when its field is left. With no round given, a broadcast named after the tournament is made, unlisted unless
*Listed among lichess' broadcasts* is ticked; its link is shown once it is on air. Otherwise the games go to the round
whose URL or id is given (a broadcast fed by pushes, not by a source URL). The games in progress are pushed every 8
seconds with their clocks, and each finished game once; a round holds 64 games, after which the next round of the
same broadcast is made. Only the games finished after it was switched on are pushed; `lichess.json` in the tournament
folder remembers where they went, so a resumed tournament continues the same broadcast. lichess keeps only the clocks
of what it is sent (it drops the `[%eval]` and the text of the move comments): its evaluation bar is its own, and the
engines' evaluations do not show there.

The connection uses Mbed TLS, built into the program, and trusts only the root certificates that sign lichess.org
(Google Trust Services) and those of Let's Encrypt. It goes through the HTTP proxy that `HTTPS_PROXY` (or `ALL_PROXY`)
names, as `http://proxy.example:3128` or `http://user:password@proxy.example:3128`, except for the hosts of
`NO_PROXY`; on Windows too the proxy comes from these variables, not from the system settings. SOCKS proxies are not
supported.

### A team match on the air

A team match shows the teams' score everywhere: in the web page's header and above its standings (with team A's
score %, Elo ± and LOS), in `standings.html` (the teams, then each team's engines against the other team's), in
`tournament.json` and `state.json` (`teams`, `team_elo`, `team_elo_error`, `team_los`), and in the TLCS crosstable, as
a line under the table ("Lynx 17½ - 18½ Otter · 48.6 % · Elo -9.7 ± 31.2"). Its games carry `WhiteTeam` and
`BlackTeam` tags in the PGN files, which the exports keep.

### Putting the web page on the internet

The web page can be followed from anywhere without opening a port in the router: tick *Publish on the internet* under
*Web page* in the *Broadcast* tab. While a tournament runs, fastchess-gui opens an SSH tunnel (libssh2, built into the
program) to a tunnel service, which gives the page a public https address; nothing needs to be installed.

- *localhost.run* (the default): free, without an account. Its addresses change now and then, and its speed is
  limited; the page and its state are sent compressed, so this does not matter much. Its host key is known to
  fastchess-gui: a connection to anything else is refused.
- *Another SSH server*: its host, port and user, and the port it opens for the page (as
  `ssh -R REMOTE_PORT:localhost:PORT user@host` would ask; 0 lets it choose). Only servers that let the user in
  without a key or a password can be used (authentication "none"), and they must offer curve25519-sha256, an RSA host
  key of 2048 to 4096 bits, and AES (GCM or CTR). The server's key is trusted the first time and kept in the profile
  (`known_hosts.json`); if it changes, the tunnel stops and says so, and *Trust the new key* is for when the server's
  owner confirms it changed.

The tab shows the state (connecting, on air with the number of connections, reconnecting, or an error) and, once
known, the public address with *Copy*, *Open* (to see the page as viewers do) and a QR code for a phone (click it to
enlarge). The tunnel reconnects by itself after a failure, waiting a little longer each time, and shows the new
address if it changed. It stops with the web page or with the tournament.

Other tunnels work too, started separately: with Cloudflare's, for example, switch on the web page (port 8080 here)
and run `cloudflared tunnel --url http://localhost:8080`; it prints an address such as
`https://some-words.trycloudflare.com`. ngrok, tailscale funnel or a reverse proxy such as nginx, under a path of its
own as well (`location /live/ { proxy_pass http://localhost:8080/; }`), work the same way.

The page is read-only: it answers only GET requests for the page, its state and the PGN file, never a file a request
names, and nothing in it changes the tournament. Each request is answered on its own, 32 at a time at most, and must
arrive within a second and be answered within ten, so a slow or silent visitor holds no one else; behind the tunnel
each viewer's connection counts as one of those: 40 are relayed at once, as many more wait their turn, and the next
are refused; a viewer who sends more than the page takes is let go alone. Two downloads of the PGN file run at once,
and the next is asked to come back a moment later. The state is never cached, by the tunnel either, so viewers see the
games as they go; the page is kept by the browser and checked again at each load. The viewers shown in the
*Broadcast* tab are counted from the requests the pages make, so the count is right behind a tunnel too.

Viewers see the tournament's name, the engines' names, their ratings, searches and anomalies, the openings and the
PGN file of the games played. The folders and the engines' files stay private. Headless:

```
fastchess-gui --run FOLDER --tunnel                      # localhost.run, the address printed on the console
fastchess-gui --run FOLDER --web 8080 --tunnel ssh://user@host[:port][/remote_port]
```

### Where the viewers talk

The page has no chat of its own; it points to where the talk happens. A *Chat link* under *Web page* (a Discord
invite, a Twitch channel, a forum thread; https only, anything else is refused with a message under the field) puts a
*Chat* button in the page's header that opens it in a new tab. While the games are pushed to lichess, the page also
links to the lichess round, which has its own chat.

A *Discord server ID* adds a *Discord* tab beside *Event*, with Discord's own server widget in the page's light or
dark theme: the server's name, the members online, its voice channels and a *Join* button, not the messages. The
server's owner switches it on in Server Settings, Widget ("Enable Server Widget"), which also shows the server ID to
copy (17 to 20 digits); with Developer Mode on, right-clicking the server's icon gives *Copy Server ID* as well. The
widget is loaded from discord.com only once a viewer opens the tab, and Discord then sees that viewer's visit (their
address, their browser, their Discord login if they have one); without an ID, the page contacts nobody but
fastchess-gui. The chat and lichess links send nothing until a viewer clicks them, and then no referrer. A setup file
run headless (`--run SETUP.json`) takes both from `web_chat_link` and `web_discord_id`.

## Headless mode

```
fastchess-gui --run TOURNAMENT_FOLDER     # resume a tournament
fastchess-gui --run SETUP.json            # create one from a setup or template file, with the profile's engines
```

No window is opened; the version, then the progress, are printed on the console, with the tries of an engine that
cannot start, the engine set aside (with its engine log) or back, as in the window, and the standings every 20 games
and at the end (a team match: the teams' scores, then each team's engines against the other's), a tournament's
ending with the line of the standings copies (games, draws, time control, book and event). **Ctrl+C** stops after the
running games and the tournament can be resumed later, from the command line or the GUI. Exit codes: 0 finished, 1
error while playing, 2 nothing to run, 3 stopped before the end (by Ctrl+C, or with nothing left to play without an
engine that cannot start). The memory budget and the GPUs of the profile's **Settings** apply to it too.

`--detach` plays it in the background instead: the command returns at once, and the tournament goes on without a
terminal; the window shows it (it connects to it) when it opens with the same profile, and `--attach` talks with it:

```
fastchess-gui --run FOLDER --detach         # in the background, on a local socket
fastchess-gui --attach FOLDER               # its control channel on the standard input and output
```

The window drives each tournament the same way: `--run FOLDER --control socket` (or `--control stdio`) plays it
without printing, talking JSON lines with the window: the tournament's events (its state, each journal line, the
games in progress move by move, each game recorded, its log, its end) and the window's commands (pause, resume, stop,
changes, the end of a game, its share of the machine with `--allowance THREADS:MEMORY_MB:GPUS:ONE`). The first line
each way is a hello, `{"hello": {"protocol": 1, ...}}`; a script through `--attach` gets the tournament's hello and
events, and may send commands such as `{"c": "pause"}`. One window (or script) at a time talks with a tournament;
`--attach` lets go of it when its standard input ends or its output is no longer read, so that a script keeps its
input open while it reads the answers.

The tournament can be broadcast at the same time, as from the *Broadcast* tab:

```
fastchess-gui --run FOLDER --tlcs 16001             # a TLCS server on UDP port 16001
fastchess-gui --run FOLDER --tlcs 16001 --tlcs-lanes  # one port per game: 16001, 16002…
fastchess-gui --run FOLDER --web 8080               # the web page on http://<this machine>:8080/
fastchess-gui --run FOLDER --tunnel                # the web page on the internet (serves it too, --web's port or 8080)
fastchess-gui --run FOLDER --live-files [DIR]       # live.pgn, standings.html, tournament.json ("live" by default)
fastchess-gui --run FOLDER --lichess new            # a new lichess broadcast; or --lichess ROUND_URL|ROUND_ID
```

`--lichess` takes the token from the `FCG_LICHESS_TOKEN` environment variable, or the profile's.

The options can be combined. A setup file saved with broadcasting switched on broadcasts the same way without
them. For viewers outside the local network, open the ports in the router: TLCV and node-tlcv connect to the TLCS
port. For the web page, a tunnel avoids opening a port (see [Putting the web page on the
internet](#putting-the-web-page-on-the-internet)).

## Machines

Other computers to run tournaments on: a test box, a server, a second PC. **Settings** > *Machines* lists them. A
machine is reached with SSH: nothing has to be opened on it but its SSH server, and the program keeps nothing secret.

### Adding a machine

*Add a machine*, then on its card:

- *Name*, *Host* (its name on the network, or its address), *Port* (22) and *User*, the account its tournaments run
  as;
- *Log in with*: the *SSH agent* (ssh-agent on Linux and macOS, Pageant or the *OpenSSH Authentication Agent*
  service on Windows; add your key to it with `ssh-add`), or a *Key file*, RSA or Ed25519 (`~/.ssh/id_ed25519`).
  The passphrase of a key file is asked once a session: it stays in memory and is never written anywhere. The
  machine must know the key: its public half (`id_ed25519.pub`) goes in `~/.ssh/authorized_keys` on the machine
  (`ssh-copy-id user@host` puts it there), or, for an administrator of a Windows machine, in
  `C:\ProgramData\ssh\administrators_authorized_keys`;
- *Folder there*: fastchess-gui's folder on the machine, for the program, its tournaments, books and tablebases,
  relative to the user's home folder (`fastchess-gui` by default) or absolute (`/srv/fcg`, `D:\fcg`);
- *Budget*: the cores and the memory the tournaments on the machine, and the engines of this computer's tournaments that
  run there, may use at once; 0 takes what the test found, every thread but one and 80 % of the memory.

*Test the connection* logs in, then tells the machine's system, threads, memory, the free space where its folder is,
and whether fastchess-gui is installed there, in which version. The first connection shows the machine's host key
(its SHA256 fingerprint) and trusts it from then on (`known_hosts.json` in the profile, the broadcast tunnel's too).
When the key changes later, nothing is sent and the card says so, with *Trust the new key* for a machine that was
reinstalled. Every failure names the machine and what to do: the host that cannot be reached, a key the machine
refuses (and where its public half goes), a passphrase that is not the right one, no agent running.

*Install fastchess-gui* (*Update fastchess-gui* once it is there) copies the program to the machine's folder over
SFTP, then checks it starts there (`fastchess-gui --version`). It copies this program when the machine runs the
same system (Linux x86-64 to Linux x86-64); for another one, a Windows machine from Linux say, download the release
for that system and choose its program on the card (*fastchess-gui for Windows x86_64*). A copy cut by the network
resumes where it stopped.

### Engines on a machine

*Engines on this machine*: the library's engines the machine has, each with its path there (`/opt/engines/stockfish`,
`C:\Engines\sf.exe`). *Check the engines* checks each path: the program is there, can be run, and answers `uci`
(`xboard` for a WinBoard engine) within 10 seconds. The mark beside it, and its tooltip, say what was found: the
engine's name, or why it does not run (missing, not executable, made for another system, silent).

An engine missing on the machine is copied there with *Copy…* on its row (or *Copy \<engine\> to \<machine\>* in the
command palette, or the button of a start refused because an engine has no path there). The panel that opens says
first what goes: the program, its size and the system it is built for, read from its first bytes (a Windows
program, a Linux or macOS one, universal or not, or a script). A program the machine cannot run is refused before
anything is sent, saying which build to choose: "Alpha is a Windows program; tc-box runs Linux: choose the Linux
build of Alpha". The architecture counts as well (x86-64 or arm64); an x86-64 build on an arm64 Mac runs only under
Rosetta, and a format the program does not know is copied all the same: both are said, not refused. A script goes
only to a Linux or macOS machine, and only when the interpreter of its first line (`python3`, `/bin/sh`) is there.
*Choose the \<system\> build of \<engine\>…* takes another file of this computer, the Windows build of the engine say,
checks it the same way, and keeps it for that machine: later comparisons and replacements use it, not the library's
program.

*With its folder* copies the engine's whole folder beside the program (its working directory, or the program's
folder), for an engine that needs files beside it: its networks, a book. The panel counts its files and their size
first, and names the engine's options that point inside it (`EvalFile` of a network): in a tournament on the machine
they point to the copy there, and the folder is the engine's working directory. A folder of more than 2000 files is
not offered (a program in `/usr/bin` is not to be copied with its folder), a `.git` folder is left out, and for a
Windows machine a file name Windows cannot hold (`:`, `*`, `?`, a trailing dot, `CON`, `NUL`...) is named and stops
the copy before it starts. Files are copied as they are, line ends included.

*Copy* sends the files over SFTP to `engines/<engine>/` in the machine's folder, in the background with the time
left and *Cancel*, resumed where it stopped after a cut; each file's SHA-256 is compared with this computer's after
the copy, and files already there and the same are not sent again. On Windows the program keeps or gets its `.exe`;
elsewhere it is made executable (`chmod 755`). Then the engine's path on the machine is set to the copy and checked
as *Check the engines* does. On a Mac, a program copied from another computer that does not start may need a
signature or to leave the quarantine: the message gives the two commands to run there (`codesign -s -` and
`xattr -d com.apple.quarantine`); the program does not run them itself.

The *Build* column compares the engine there with this computer's, by their SHA-256 (*Check the engines* and
*Compare* do it, this computer's program hashed once until it changes): *same build as this computer*, or *a
different build there*, with *Replace with this computer's*. Replacing copies this computer's program to the
engine's folder in the machine's folder and points the engine there: a program elsewhere on the machine
(`/opt/engines/stockfish`) is never overwritten, it stays as it was.

### Books and tablebases on a machine

*Check what the setup uses* compares the opening book and the participants' own books of the setup with the
machine's books folder, by size and SHA-256 (a book of the same name but another content is not the same book), and
the setup's Syzygy files of 6 pieces at most with the machine's tablebases folder, by name and size. *Push the missing
files* copies what is missing or different, in the background, with the time left; each book is checked by its hash
once copied, each table by its size, and a copy cut short resumes. Tables of 7 pieces are not offered: they take
terabytes. A tournament does not start on a machine without its book; tablebases missing are a warning (the
adjudication and the engines do without them).

### A tournament on a machine

In the setup, *Run on* (in *Concurrency*) chooses where the tournament plays: *This computer*, or a machine. *Start*
then prepares it there: fastchess-gui must be installed there in this version (else *Update fastchess-gui*), every
engine must have its path on the machine (else the start offers *Copy \<engine\> to \<machine\>…*), and the setup's
books must be in its books folder (else the start says which is missing, and *Push the missing files* puts it
there); tablebases missing are only a warning. The tournament gets its folder in `tournaments/` of the machine's
folder, with the engines, books and tablebases at their paths there, and its process starts there out of the SSH
session (`fastchess-gui --run <folder> --detach`): it plays on whatever happens to the window or the network. The
window follows it as a tournament of this computer: Live, Games, the standings, pause, stop and the changes, through
the control channel of its process (`fastchess-gui --attach <folder>` over SSH).

Its card on the home page says *On \<machine\>*, and *Reaching \<machine\>…* while the connection is cut: the window
connects again on its own, a little longer after each failure, and takes up the events where its copy stopped.
The journal and the PGN files are copied back to the tournament's folder here as they grow, every few seconds, so
that Ratings, exports and the submission checklist read them; the machine's folder stays the reference
(`machine.json` here says which machine and folder). Closing the window leaves it playing there; the next launch
shows it again. *Resume* of an interrupted tournament of a machine resumes it there. The machine's budget (its
cores and memory) is shared by its own tournaments, apart from this computer's. One tournament plays on one machine:
its games are not spread over several.

A machine needs an OpenSSH server (Linux, macOS, BSD; Windows 10 1809 and later), with an RSA or Ed25519 host key and
SFTP, both there by default. Commands go through `sh` whatever the user's shell is (fish or csh are fine), and through
cmd on Windows, the default shell of its OpenSSH server.

### Engines played from this computer

An engine of the library can run on a machine while the tournament plays here: a GPU engine on the GPU box, an engine
built for another system, a machine kept for one engine. On its card, *Runs on* chooses *This computer* or a machine;
*Program there* and *Working directory there* are then paths on the machine (empty: the program's folder there), and
the *…* buttons, those of the options that name a file included, look through the machine's files. Once there are
machines, *Add…* offers *A program on \<machine\>…*, *Import…* offers *Every engine of a folder on \<machine\>…*,
and the machine's *Add an engine…* offers *A program there…*. The engine is read, checked, and played in the console,
the quick test and tournaments as an engine of this computer is. Its path is also the one of the machine's list of
engines, and its program's SHA-256 there tells when it was rebuilt (Δ, read again).

The machine must have been tested once (*Test the connection*), so that its host key is known: an engine never
connects to a machine whose key was not shown and trusted. The key's passphrase, if it has one, is asked once a
session, before the first read or the start, and kept in memory: the tournament's process gets it from the window and
keeps it, so that the tournament plays on after the window closes. `--run` in a terminal does not ask for it: use the
SSH agent there.

Each engine is started through a relay, `fastchess-gui --remote-engine <key>`, which the process that plays it serves:
one SSH connection to the machine for ten engines at most (the `MaxSessions` of an OpenSSH server), each engine started
from its folder there. An engine whose relay goes is ended there too, by its process id, when it does not end by itself
(on Windows, with the cmd that started it, whose id PowerShell tells).

*Check* measures the round trip to the machine, the median of a few `isready`. The clock counts it: the setup's summary
warns when it takes more than 5 % of the increment, or of the time a move has without one, with *Set a margin of … ms*
(twice the round trip). A machine never tested stops the start, and so does a tournament that runs on another machine
than the engine's (one that runs on the engine's machine plays it there as its own engine).

While the tournament plays, the home page has a *Machines* line under the cores: each machine, connected and what
plays there, or since when it does not answer. A machine that does not answer is one entry under *Needs action*: its
engines' games are set aside and tried again, the others go on, with *Try again* and *Test \<machine\>*. A game that
an engine lost because its connection broke (its end as a disconnection) is voided and played again, written in the
journal with its reason (`connection to its machine lost: <machine>`); *Health* counts it apart, not as the engine's
crash. A machine cut off more than three times in an hour has its engines set aside. This computer's cores, memory and
GPUs do not count the engines on machines, only their relays: each engine counts in its machine's budget, shared with
the tournaments that play there, and a game waits while its engine's machine is full. The *Machines* line shows the
cores in use of each machine's budget.

### A Windows machine

Windows 10 (1809 and later) and Windows 11 include an OpenSSH server, not installed by default. In PowerShell, as
administrator:

```powershell
Add-WindowsCapability -Online -Name OpenSSH.Server~~~~0.0.1.0
Start-Service sshd
Set-Service sshd -StartupType Automatic
```

The installation opens port 22 in the firewall. Then put your public key in `C:\Users\<user>\.ssh\authorized_keys`,
or, for an account of the Administrators group, in `C:\ProgramData\ssh\administrators_authorized_keys`, which only
Administrators and SYSTEM may read (the groups are given by their SIDs, the same in every language of Windows):

```powershell
icacls C:\ProgramData\ssh\administrators_authorized_keys /inheritance:r /grant "*S-1-5-32-544:F" /grant "*S-1-5-18:F"
```

Keep cmd as the server's shell: fastchess-gui speaks cmd, not PowerShell (if a `DefaultShell` value was set under
`HKEY_LOCAL_MACHINE\SOFTWARE\OpenSSH`, remove it). On the machine's card, choose the Windows release's
`fastchess-gui.exe`, then *Install fastchess-gui*.

## Files

Everything lives in the profile folder: `~/.local/share/fastchess/fastchess-gui/` on Linux,
`%APPDATA%\fastchess\fastchess-gui\` on Windows, `~/Library/Application Support/fastchess/fastchess-gui/` on macOS.
Files the program creates are not writable by other users, and `settings.json` is readable by its owner only once
it holds a lichess token. **Settings** shows the profile folder, with *Open the folder*.

### Portable mode

With a file named `portable` (empty, without extension) beside the program (beside `fastchess-gui.exe` or
`fastchess-gui`, beside `fastchess-gui.app` on macOS), the profile is the folder `data` beside the program instead,
and the default tournaments folder is `data/runs`: nothing is written elsewhere, but in the folders chosen for
tournaments, exports and the like. The paths of what lies in the program's folder (engines, books, tablebases, test
suites, the PGN files of the ratings and the setup, the folders chosen) are kept relative to it in the profile's
files, so the whole folder can be moved, copied to another machine or run from a USB stick, whatever its drive
letter, and its engines are found again. **Settings** says *Portable mode* beside the profile folder. To carry an
existing profile over, copy its files into `data`. `--profile` still chooses another folder, outside the portable
mode. A tournament keeps the engines' paths of when it was created: resume an unfinished one before moving the
folder. On macOS, remove the quarantine first (see the README): otherwise macOS runs the application from a temporary
place, where the `portable` file is not.

### The profile folder

- `engines.json`: the engine library, and `engines.json.bak` its previous version, read if the first is lost;
- `setup.json`: the last setup; `profiles.json`: your profiles of the setup's sections; `templates/*.json`: the
  saved templates; `queue.json`: the queue;
- `book-cache/`: the PGN books turned into Polyglot books for the participants' own books (removed after 30 days
  unused);
- `layout.ini`: the window layout and the panels of the workspace; `layouts.json`: the layouts saved by name;
  `fastchess-gui.log`: the log of the last session;
- `suite.json`: the last setup of the Suites page; `suites/<suite>-<date>.json`: the finished test suite runs;
- `board.json`: the settings of the Board page's analysis and games; `analyses/*.json`: the games analysed move
  by move, one file each; `games/*.pgn`: the games played from the Board page;
- `settings.json`: the tournaments folder, when another one was chosen in **Settings**, *Software rendering*, the
  folder of *Every engine of a folder…*, the tester and site of *Export for a rating list…*, the lichess token, the
  window's size and place, the guide panel's width, the getting started card hidden, the check for a new version
  (wanted or not, when it was last made, the release it found, the notice hidden), the appearance (board colours,
  pieces, move sounds), and the machine's budget (cores, memory and GPUs for the tournaments, *Start when cores are
  free*);
- `logos/`: the engines' logos, copies of the pictures chosen on their cards;
- `machines.json`: the remote machines of **Settings** (their address, folder, budgets, engines' paths and what the
  last test found; no passphrase), and `known_hosts.json` the host keys trusted, of the machines and the tunnel;
- `running.json`: the tournaments playing now, with their weights, each removed when it stops; found at launch, it
  tells what to show again (a tournament that played on without the window) or to resume;
- `runs/`: the tournaments, unless another folder was chosen (see [A tournament's folder](#a-tournaments-folder)).

### A tournament's folder

`runs/<date>_<A>_vs_<B>/` for a match, `runs/<date>_<name>/` for a tournament (in `runs/` or the chosen folder), one
folder each, which can be moved, copied, zipped and sent:

- `tournament.json`: the format, the participants (engines copied with their options) and the conditions;
- `setup.json`: the *New tournament* page's setup it started from, which *Clone* and *Relaunch with…* read (see
  [Queue and relaunch](#queue-and-relaunch)); a tournament started by an older version has none;
- `journal.jsonl`: everything that happened since, one line per event (game pairs started, games finished, changes,
  Swiss and knockout pairings); with the PGN files, it is what a resume reads. A game is on disk before its line, so a
  power cut loses at most the games being played. Game text no line points to (a game dropped by a change while it
  was saved, or left by a crash) is replaced with blank lines, so other PGN viewers only show the tournament's games;
- `tournament.lock`: held by the program playing the tournament; another program opening the folder only shows it;
- `<name>.pgn`: move comments in the cutechess / fastchess style, `{+0.35/18 1.234s}`, with the score from the point
  of view of the side that moved; games in the order they ended (the journal finds each one by its place in the file;
  *Export all* in the *Games* tab, and the file of *Also append every game to*, follow the schedule);
- `<name>-chessbase.pgn`: `{[%eval 0.35,18] [%clk 0:00:59.200] [%emt 0:00:01.234]}`, with the evaluation from
  White's point of view, as read by ChessBase / Fritz and Lichess;
- `<name>` is the tournament's name when it was created (renaming it later keeps the files), with the characters
  Windows does not allow replaced by `_` and cut to 64 bytes; `tournament.json` records both names. A tournament
  without a name, an older one, or a match imported from 0.2.x has `games.pgn` and `games-chessbase.pgn`;
- `lichess.json`: the lichess broadcast and round its games went to (no token);
- `processor.tsv`: the processor time each game's engines used, for the *Processor use* of a resumed tournament;
- `fastchess-gui.log`: the log of the processes that played it (each tournament plays in a process of its own);
  `control.json`, while one plays it: where its local socket is (`control.sock` in the folder, or in the user's
  runtime folder when that path is too long; a named pipe on Windows), and which process listens;
- `logs/game-N.log`: every line exchanged with both engines during game N (the number shown in the *Games* tab), with
  the time it was sent or read (`W>` sent to White's engine, `W<` read from its output, `W!` read from its error
  output: assertions, crash messages), for the games lost on time, by a crash, a stall or an illegal move (or every
  game, if asked). The first 300 lines of each engine and the last 5000 lines of the game are kept, in the order they
  came. It is what an engine author needs to reproduce a bug. For a WinBoard engine it shows the UCI side;
  `FCG_WB2UCI_LOG` gives the WinBoard side;
- `logs/start-<engine>.log`: the last failed try to start an engine that cannot start: its program, the error, and
  the lines exchanged with the engines of that game until then (see [An engine that cannot
  start](#an-engine-that-cannot-start)).

A folder received from someone else is safe to open: the file of *Also append every game to* must be a `.pgn` file
(another name is ignored, with a warning), and a folder whose journal, PGN files or lock file are symbolic links is
not opened for writing, so it cannot make the program write outside it. Resuming it runs the engines its
`tournament.json` names, as any tournament does.

Matches played with version 0.2 appear on the home page: *Import them* turns them into finished tournaments.

## Command line

```
fastchess-gui [--profile DIR] [--autostart] [--size WxH] [--software]
              [--shot FILE.png[@WINDOW[@SECONDS]]]... [--select-game N] [--focus WINDOW]
              [--quit-after SECONDS]
fastchess-gui [--profile DIR] --run TOURNAMENT_FOLDER|SETUP.json [--tlcs UDP_PORT [--tlcs-lanes]]
              [--web TCP_PORT] [--tunnel [localhost.run|ssh://USER@HOST[:PORT][/REMOTE_PORT]]] [--live-files [DIR]] [--lichess ROUND_URL|ROUND_ID|new]
              [--control stdio|socket] [--detach] [--allowance THREADS:MEMORY_MB:GPUS:ONE]
fastchess-gui --attach TOURNAMENT_FOLDER
fastchess-gui --version
```

- `--profile DIR` uses another profile folder;
- `--autostart` starts the saved setup at launch (rather than resuming the tournament that was running, see [Pause,
  stop and resume](#pause-stop-and-resume));
- `--size WxH` opens the window at that size, centred, rather than as it was left, and leaves the size and place
  kept for the next launch alone;
- `--software` has the processor draw the window (SDL's software renderer) rather than OpenGL, as *Software
  rendering* in **Settings** does, for this launch (see [Drawing the window](#drawing-the-window));
- `--shot` saves a screenshot of the window after the given number of seconds (default 5), with WINDOW brought to
  the front, and quits once every screenshot is taken. It can be repeated. WINDOW is a page (`home`, `setup`,
  `engines`, `books`, `board`, `ratings`, `ratings-engine`, `ratings-h2h`, `ratings-progress`, `console`,
  `settings`) or a tab (`live`, `games`, `openings`, `standings`, `schedule`, `bracket`, `broadcast`). The mouse is
  ignored in this mode and, on Linux, the window is rendered off screen (no window appears; set `SDL_VIDEODRIVER` to
  override); the window opens at the default size, or `--size`, and the size and place kept are left alone;
- `--focus WINDOW` opens that page or tab at launch, or: `engines-card` (the first engine's card),
  `engines-refresh` (*Refresh: the new engines of the folder*), `engines-ratings=FILE` (the preview of that rating
  list), `setup-picker` and `setup-suggest` (the library's filter focused, or the suggested opponents selected),
  `setup-open=ROW` and `setup-profiles=ROW` (a row of the setup opened, or its profile list: `format`, `time`,
  `openings`, `adjudication`, `engines`, `concurrency`, `pgn`), `setup-book` (the first participant's own book),
  `submission-export` (*Export for a rating list…*), `ratings-players` (the *PGN players* window), `clone=DIR`
  (the *New tournament* page filled by *Clone* of that tournament's folder),
  `palette[=TEXT]` (the command palette, with TEXT typed in it), `game-menu=N` (the menu of game N in the *Games*
  tab, a result chosen), `end-menu=N` (*End with result* of the game of slot N, from 1), `big-screen[=N]` (the big
  screen, of the game of slot N), `live-back=N` (the game followed in *Live*, stepped back N plies),
  `engines-console` (the first engine's console), `board-analyse` (the Board page, analysed), `board=FILE` (a PGN,
  FEN or EPD file on the Board page; `board-analyse=FILE` analysed, `board-review=FILE` its first game analysed move
  by move), `board-edit` (the position editor), `board-play` and `board-play-start` (a game between the first two
  engines, started), `machines` (the first remote machine's card in **Settings**; `machines-test` tested,
  `machines-files` the setup's books and tablebases compared with it), `guide[=ID]` (the guide panel, at the section
  ID), `guide-search=TEXT` (the guide panel, searching TEXT);
- `--select-game N` opens game N (in finishing order) in the *Games* tab as soon as it exists;
- `--quit-after SECONDS` stops the tournament and quits;
- `--run`, `--detach`, `--attach`, `--control`, `--allowance`: see [Headless mode](#headless-mode);
- `--version` prints the version and the protocol of the channel the window follows a remote tournament through
  (see [Machines](#machines)), and quits.

## Troubleshooting

### The program does not start

- **Windows says the program is unsafe, or an antivirus removes it.** The program is not signed, so Windows
  SmartScreen and some antivirus programs distrust it. *More info*, *Run anyway* lets it start; an antivirus can be
  told to allow its folder. The releases are built by GitHub Actions from the public sources.
- **macOS refuses to open it.** It is not signed by an Apple developer account: Control-click (right-click) it, Open,
  then Open again; on macOS 15 and later, try to open it once, then System Settings, Privacy & Security, Open Anyway.
  Or run `xattr -dr com.apple.quarantine` on the unzipped folder.
- **A message says no way of drawing the window works, or the window stays black.** The graphics driver lacks
  OpenGL 3.2 or fails: start with `--software` (the processor draws the window), and if that works, tick *Software
  rendering* in **Settings**. Under Wayland without a graphics driver, start with `SDL_VIDEODRIVER=x11`. See [Drawing
  the window](#drawing-the-window).
- **Chinese text shows as squares.** Chinese needs a system font: Microsoft YaHei on Windows, Noto Sans CJK or
  WenQuanYi on Linux (install `fonts-noto-cjk` or the like).

### An engine does not start

- **Its check fails, or its tournament says it cannot start.** Read the error under the engine, then its engine log
  (*Engine log*, or `logs/start-<engine>.log` in the tournament folder): the engine's error output often names the
  missing file. The usual causes: the program moved (*Locate…*), a network or a library not found (set the working
  directory, or `EvalFile`, on its card), a program built for another processor (a build using AVX-512 on a machine
  without), a slow start (raise *Start timeout* on its card). See [An engine that cannot
  start](#an-engine-that-cannot-start).
- **A WinBoard engine does not start from the book's positions.** An engine of protocol 1 without `setboard` can
  only start from the initial position: give it a PGN book (moves), not an EPD book. See [WinBoard
  engines](#winboard-engines).
- **The tournament refuses to start: an engine does not play Chess960.** Every engine must have the `UCI_Chess960`
  option (UCI) or the `fischerandom` variant (WinBoard); the summary names those that do not.

### Games are lost or look wrong

- **An engine loses on time early in its games.** It is more often set up wrong than playing badly: too many threads
  for the cores the games have, a hash too large to allocate in time, a network loaded at every game, a slow start.
  Lower its `Threads` and `Hash`, untick *Restart the engine for every game*, raise *Start timeout*; the *Health*
  card and the overview's *TF* show the losses on time.
- **The engines seem slower than they should be.** Too many games at once: leave *Concurrency* automatic, and keep
  concurrency × threads within the physical cores (a game alone may take every hardware thread). *Processor use* in the overview names an engine that uses more
  cores than its `Threads`, or thinks on its opponent's time.
- **The summary warns that the memory will not do.** The games' hash tables would not fit in the free memory: lower
  the `Hash` (in *Engine settings*, or of the engine it names) or the concurrency.
- **Tablebase files are said to be missing or cut short.** A download stopped half way, or the folder holds only
  smaller tables: download the files named in the tooltip again, or lower the adjudication to the pieces found (*Lower
  to 5 pieces*).
- **A book is said to have illegal positions or duplicates.** fastchess leaves those out; *Save a cleaned copy…* on
  the Books page writes a book without them. See [Checking a book](#checking-a-book).
- **A game was decided wrongly.** Right click on it in *Games* or *Schedule*: play it again, void it, or set its
  result, with the reason. See [Changing a running tournament](#changing-a-running-tournament).

### Broadcasting

- **TLCV or another viewer does not connect.** Start the tournament (and its TLCS server) before the viewer: it does
  not log on again by itself. Open the UDP port in the router for viewers outside the local network.
- **The web page cannot be reached from outside.** Tick *Publish on the internet* for a tunnel (see [Putting the web
  page on the internet](#putting-the-web-page-on-the-internet)), or open the TCP port in the router.
- **lichess refuses the token.** The token needs the `study:write` scope: create a new one with *Create a token on
  lichess…*. Behind a proxy, set `HTTPS_PROXY`.

### Anything else

*Report a problem…* in **Settings** or on the **Log** page opens a GitHub issue already filled with the version, the
system and the last lines of the log (see [Reporting a problem](#reporting-a-problem)).

## Glossary

- **Adjudication**: ending a game before mate when its result is clear: a draw when both scores stay near 0, a loss
  when they stay far below, or what the tablebases say. See [Adjudication](#adjudication).
- **BayesElo, DrawElo**: a rating model with a separate parameter for draws (DrawElo), from Rémi Coulom's program.
- **Berger tables**: the order of the rounds of a round robin in which every engine plays once per round.
- **Buchholz, Sonneborn-Berger**: tie-breaks: the sum of the opponents' scores (a Swiss), and the sum of the scores of
  the opponents beaten plus half those drawn with (a round robin).
- **Chess960, Chess324**: starting positions with the back rank shuffled: 960 with the king between the rooks
  (castling to its usual squares), 324 with the king and rooks in place.
- **Concurrency**: the number of games played at the same time.
- **Cycle**: in a round robin, every pairing played once with each colour (cutechess calls it a round, of 2 games per
  encounter).
- **ECO**: the Encyclopaedia of Chess Openings' codes, A00 to E99.
- **Elo, nElo**: the rating difference a score stands for. nElo (normalized Elo) divides by the spread of the results,
  so that its value does not depend on the draw rate; fishtest and OpenBench state their SPRT bounds in it.
- **EPD, FEN**: one line describing a position; an EPD line may carry operations, such as the best move `bm` of a test
  suite.
- **Gauntlet**: the engines under test (the seeds) play every other engine, which do not play each other.
- **H0, H1**: the two hypotheses of an SPRT: the Elo difference is elo0 or less (H0), or elo1 or more (H1).
- **Hash**: the memory an engine takes for its transposition table, in MB.
- **LLR**: the log-likelihood ratio of an SPRT; the test ends when it leaves its bounds, from alpha and beta.
- **LOS**: the likelihood of superiority, the probability that an engine is stronger than another, from their games.
- **MultiPV**: an engine searching several lines at once.
- **Opening suite, book**: the positions or moves the games start from, each played twice with colours reversed.
- **Pentanomial**: the results of the game pairs counted by their total: 0, ½, 1, 1½ or 2 points. It gives tighter
  error bars than counting single games, since the two games of a pair share an opening.
- **PGN**: the text format of chess games: tags such as `[White "…"]`, then the moves.
- **Polyglot**: the binary format of opening books (`.bin`) read by most programs, with a weight for each move.
- **Ponder**: thinking on the opponent's time; off in fastchess-gui's tournaments.
- **Seed**: a place in the participants' order: the engines under test of a gauntlet, the favourites of a knockout.
- **SPRT**: the sequential probability ratio test, which plays games until it can tell, with the error rates chosen
  (alpha, beta), whether an engine gains elo1 or more (H1) or not more than elo0 (H0).
- **Syzygy**: the endgame tablebases that give the result of every position with few pieces (WDL files, `.rtbw`).
- **TF**: time forfeits, the games lost on time.
- **Threads**: the processor threads an engine searches with.
- **TLCS, TLCV**: Tom's Live Chess Server and Viewer, a protocol to follow engine games live.
- **UCI, WinBoard (CECP)**: the two protocols programs talk to chess engines with.
- **WDL**: the chances of a win, a draw and a loss that an engine gives with its score.
