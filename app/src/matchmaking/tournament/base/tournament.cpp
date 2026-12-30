#include <matchmaking/tournament/base/tournament.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <affinity/affinity_manager.hpp>
#include <core/events/events.hpp>
#include <core/filesystem/file_writer.hpp>
#include <core/globals/globals.hpp>
#include <core/logger/logger.hpp>
#include <core/memory/cache.hpp>
#include <core/observer.hpp>
#include <core/threading/threadpool.hpp>
#include <engine/uci_engine.hpp>
#include <game/book/opening_book.hpp>
#include <game/epd/epd_builder.hpp>
#include <game/pgn/pgn_builder.hpp>
#include <matchmaking/game_events.hpp>
#include <matchmaking/match/match.hpp>
#include <matchmaking/output/output.hpp>
#include <matchmaking/output/output_factory.hpp>
#include <matchmaking/scoreboard.hpp>
#include <matchmaking/tournament/gauntlet/scheduler.hpp>
#include <matchmaking/tournament/roundrobin/scheduler.hpp>
#include <matchmaking/tournament/schedule/scheduler.hpp>
#include <types/tournament.hpp>

namespace fastchess {

extern const char* version;

namespace {

// The events of the -events stream, nothing is emitted if it is disabled.
// There is exactly one game_finished or game_aborted per game_started.

void emitTournamentStarted(std::uint64_t total_games, std::uint64_t games_played) {
    if (!events::EventWriter::enabled()) return;

    const auto& config = *config::TournamentConfig;

    std::vector<std::string> names;
    for (const auto& engine : *config::EngineConfigs) names.push_back(engine.name);

    std::string trimmed_version = version;
    while (!trimmed_version.empty() && trimmed_version.back() == ' ') trimmed_version.pop_back();

    events::json event;
    event["event"]        = "tournament_started";
    event["schema"]       = events::SCHEMA;
    event["version"]      = trimmed_version;
    event["engines"]      = names;
    event["total_games"]  = total_games;
    event["games_played"] = games_played;
    event["resumed"]      = games_played > 0;
    event["variant"]      = config.variant == VariantType::FRC ? "frc" : "standard";
    event["type"]         = config.type == TournamentType::GAUNTLET ? "gauntlet" : "roundrobin";
    event["concurrency"]  = config.concurrency;
    event["sprt"]         = config.sprt.enabled;
    event["thinking"]     = config.events.info;

    if (!config.pgn.file.empty()) event["pgn"] = config.pgn.file;

    events::EventWriter::emit(event);
}

void emitGameStarted(const GamePair<EngineConfiguration, EngineConfiguration>& configs, const MatchData& initial,
                     std::size_t round_id, std::size_t game_id) {
    if (!events::EventWriter::enabled()) return;

    std::vector<std::string> book_moves;
    for (const auto& move : initial.moves) book_moves.push_back(move.move);

    const auto white_tc = TimeControl(configs.white.limit.tc);
    const auto black_tc = TimeControl(configs.black.limit.tc);

    events::json event;
    event["event"]     = "game_started";
    event["game"]      = game_id;
    event["round"]     = round_id + 1;
    event["white"]     = configs.white.name;
    event["black"]     = configs.black.name;
    event["start_fen"] = initial.fen;
    event["opening"]   = book_moves;
    event["wtime"]     = events::clockJson(white_tc);
    event["btime"]     = events::clockJson(black_tc);

    const auto white_tc_str = events::tcString(white_tc);
    const auto black_tc_str = events::tcString(black_tc);

    if (white_tc_str == black_tc_str) event["tc"] = white_tc_str;
    event["white_tc"] = white_tc_str;
    event["black_tc"] = black_tc_str;

    events::EventWriter::emit(event);
}

void emitGameFinished(const MatchData& data, std::size_t game_id, bool in_pgn) {
    if (!events::EventWriter::enabled()) return;

    const auto plies = std::count_if(data.moves.begin(), data.moves.end(), [](const auto& m) { return m.legal; });

    events::json event;
    event["event"]       = "game_finished";
    event["game"]        = game_id;
    event["result"]      = pgn::PgnBuilder::getResultFromWhiteMatch(data.players.white);
    event["termination"] = events::terminationName(data.termination);
    event["reason"]      = data.reason;
    event["plies"]       = plies;
    if (in_pgn) event["pgn_game_id"] = game_id;

    events::EventWriter::emit(event);
}

void emitGameAborted(const MatchData& data, std::size_t game_id) {
    if (!events::EventWriter::enabled()) return;

    events::json event;
    event["event"]  = "game_aborted";
    event["game"]   = game_id;
    event["reason"] = data.reason.empty() ? std::string("Game interrupted") : data.reason;

    events::EventWriter::emit(event);
}

}  // namespace

BaseTournament::BaseTournament(const stats_map& results) {
    const auto& config = *config::TournamentConfig;
    const auto total   = setResults(results);
    const auto players = config::EngineConfigs->size();

    const auto pairings_per_round = config.type == TournamentType::GAUNTLET
                                        ? GauntletScheduler::pairings(players, config.gauntlet_seeds)
                                        : RoundRobinScheduler::pairings(players);

    initial_matchcount_ = total;
    match_count_        = total;

    output_ = OutputFactory::create(config.output, config.report_penta);
    cores_  = std::make_unique<affinity::AffinityManager>(config.affinity, config.affinity_cpus,
                                                          getMaxAffinity(*config::EngineConfigs));
    book_   = std::make_unique<book::OpeningBook>(config, initial_matchcount_, pairings_per_round);

    auto resolveAppendFlag = [total](bool appendFlag, const char* flagName) {
        if (appendFlag || !total) return appendFlag;

        Logger::print<Logger::Level::INFO>("Resuming from {} games, ignoring {} append=false.", total, flagName);
        return true;
    };

    if (!config.pgn.file.empty()) {
        const bool append = resolveAppendFlag(config.pgn.append_file, "-pgnout");
        file_writer_pgn_  = std::make_unique<util::FileWriter>(config.pgn.file, append, config.pgn.crc);
    }

    if (!config.epd.file.empty()) {
        const bool append = resolveAppendFlag(config.epd.append_file, "-epdout");
        file_writer_epd_  = std::make_unique<util::FileWriter>(config.epd.file, append);
    }

    pool_.resize(config.concurrency);
}

BaseTournament::~BaseTournament() {
    LOG_TRACE("~BaseTournament()");

    LOG_TRACE("Instructing engines to stop...");

    interruptReaders();

    pool_.kill();

    if (config::TournamentConfig->output == OutputType::FASTCHESS) {
        if (tracker_.begin() != tracker_.end()) {
            Logger::print<Logger::Level::INFO>("");
        }

        for (const auto& [name, tracked] : tracker_) {
            Logger::print<Logger::Level::INFO>("Player: {}", name);
            Logger::print<Logger::Level::INFO>("  Timeouts: {}", tracked.timeouts);
            Logger::print<Logger::Level::INFO>("  Crashed: {}", tracked.disconnects);
        }

        if (tracker_.begin() != tracker_.end()) {
            Logger::print<Logger::Level::INFO>("");
        }
    }

    // An exception must not leave a destructor (std::terminate): a failed save is reported instead.
    try {
        saveJson();
    } catch (const std::exception& e) {
        Logger::print<Logger::Level::ERR>("Failed to save the results to {}: {}", config::TournamentConfig->config_name,
                                          e.what());
    }
}

void BaseTournament::start() {
    LOG_TRACE("Starting tournament...");

    create();
}

// Every idle engine process holds memory (its hash table, its network, its tablebase caches), while every restart
// costs time and changes the conditions of an engine slow to start (a large network, tablebases). Up to 0.4.10
// fastchess kept a process of every engine that had played, which piled up in big fields; 0.4.11 kept two idle
// processes per game being played, which at concurrency 1 restarted the engines of a round robin of 10 at
// nearly every game. Now:
// - two processes per game being played, whose engines are in use;
// - one idle process per engine still to play, so that a field of moderate size (a round robin of up to
//   MAX_IDLE_ENGINES engines) starts each engine once, whatever the concurrency;
// - but at most MAX_IDLE_ENGINES idle processes in all, for the big fields (gauntlets of hundreds of opponents,
//   Swiss tournaments of large libraries), which is what bounds the memory: there every engine plays about once
//   a round, so keeping a process for its next game means keeping one for every engine of the field;
// - and never fewer than two per game being played, as in 0.4.11.
// The engines with no game left (the opponents of a gauntlet once they played, withdrawn or replaced
// participants) are ended right after each game by the front end (retireEngines()), not kept until they are the
// least recently used: the idle processes are those of the engines still to play.
std::size_t BaseTournament::engineCacheSize(std::size_t engines, std::size_t games, std::size_t caches) {
    games  = std::max<std::size_t>(1, games);
    caches = std::max<std::size_t>(1, caches);

    const auto playing = 2 * games;
    const auto idle    = std::min(engines, (MAX_IDLE_ENGINES + caches - 1) / caches);
    return playing + std::max(playing, idle);
}

BaseTournament::EngineCache& BaseTournament::getEngineCache() {
    const auto concurrency = static_cast<std::size_t>(std::max(1, config::TournamentConfig->concurrency));
    std::lock_guard<std::mutex> lock(cache_management_mutex_);
    const auto engines = engines_left_ > 0 ? engines_left_ : config::EngineConfigs ? config::EngineConfigs->size() : 0;

    if (config::TournamentConfig->affinity) {
        // Use per-thread cache: its engines are bound to the thread's processors.
        std::thread::id tid = std::this_thread::get_id();

        auto it = thread_caches_.find(tid);

        if (it == thread_caches_.end()) {
            it = thread_caches_.emplace(tid, std::make_unique<EngineCache>(engineCacheSize(engines, 1, concurrency)))
                     .first;
        }

        return *it->second;

    } else {
        // Use single shared cache
        if (!global_cache_) {
            global_cache_ = std::make_unique<EngineCache>(engineCacheSize(engines, concurrency, 1));
        }
        return *global_cache_;
    }
}

void BaseTournament::setEnginesLeft(std::size_t engines) {
    const auto concurrency = static_cast<std::size_t>(std::max(1, config::TournamentConfig->concurrency));
    std::lock_guard<std::mutex> lock(cache_management_mutex_);
    if (engines == engines_left_) return;
    engines_left_ = engines;
    if (global_cache_) global_cache_->setMaxSize(engineCacheSize(engines, concurrency, 1));
    for (auto& [tid, cache] : thread_caches_) cache->setMaxSize(engineCacheSize(engines, 1, concurrency));
}

void BaseTournament::retireEngines(const std::function<bool(const std::string& name)>& retired) {
    // Destroyed after the lock is released: an engine that hangs can take its kill timeout to quit, and every game
    // thread takes this lock to find its cache.
    EngineCache::Entries evicted;
    std::lock_guard<std::mutex> lock(cache_management_mutex_);
    if (global_cache_) evicted.splice(evicted.end(), global_cache_->evictIdle(retired));
    for (auto& [tid, cache] : thread_caches_) evicted.splice(evicted.end(), cache->evictIdle(retired));
}

void BaseTournament::create() {
    LOG_TRACE("Creating matches...");

    final_matchcount_ = generator_->total();

    emitTournamentStarted(final_matchcount_, initial_matchcount_);

    for (int i = 0; i < pool_.getNumThreads(); i++) {
        startNext();
    }
}

void BaseTournament::saveJson() {
    LOG_TRACE("Saving results...");

    const auto& config = *config::TournamentConfig;

    // An embedding front end that keeps its own files gives no name.
    if (config.config_name.empty()) return;

    const auto& engines = *config::EngineConfigs;

    // the results of each pair of engines, regardless of who was the first one
    stats_map merged_results;

    for (std::size_t i = 0; i < engines.size(); i++) {
        for (std::size_t j = i + 1; j < engines.size(); j++) {
            merged_results[{engines[i].name, engines[j].name}] = scoreboard_.getStats(engines[i].name, engines[j].name);
        }
    }

    nlohmann::ordered_json jsonfile = config;
    jsonfile["engines"]             = engines;
    jsonfile["stats"]               = merged_results;

    std::ofstream file(config.config_name);
    // Names and paths that are not valid UTF-8 (a command line in a legacy code page) are written with U+FFFD
    // rather than throwing.
    file << jsonfile.dump(4, ' ', false, nlohmann::ordered_json::error_handler_t::replace) << std::endl;

    LOG_TRACE("Saved results to {}.", config.config_name);
}

std::optional<std::vector<int>>& BaseTournament::getThreadCpus() {
    // ideally this should be also tied to the lifetime of the tournament
    thread_local static std::optional<std::vector<int>> cpus;

    if (cpus == std::nullopt && config::TournamentConfig->affinity) {
        cpus = cores_->consume().cpus;
        /*
        CPU Affinity Implementation Strategy:

        Previously, CPU affinity was set on engine processes after they were already running.
        This approach failed on Linux because:
        1. Chess engines typically spawn worker threads during initialization
        2. These worker threads were created before affinity was applied
        3. Child threads don't inherit affinity from parent processes retroactively
        4. This resulted in engines running on incorrect CPU cores

        Current approach:
        - Set CPU affinity on the managing thread BEFORE starting any engines
        - On linux, this ensures all subsequently spawned engine processes inherit the correct affinity
        - Engine caching strategy depends on affinity usage:
        * With affinity: thread-local engine cache (engines stick to assigned cores)
        * Without affinity: global engine cache (engines shared across all threads)
        - Additionally, explicitly set engine process affinity as part of starting the match. This ensures
          that on Windows the affinity of the engine process (and all threads it contains) is set correctly.
          Note that due to the caching behavior, this is only done once (for each engine) per tournament thread.
        */
        const bool success = affinity::setThreadAffinity(*cpus, affinity::getThreadHandle());
        if (!success) {
            Logger::print<Logger::Level::WARN>("Warning; Failed to set CPU affinity for the tournament thread.");
        }
    }

    return cpus;
}

void BaseTournament::playGame(const GamePair<EngineConfiguration, EngineConfiguration>& engine_configs,
                              const start_fn& start, const finish_fn& finish, const book::Opening& opening,
                              std::size_t round_id, std::size_t game_id) {
    const auto& config = *config::TournamentConfig;
    const auto rl      = config.log.realtime;

    auto& cpus = getThreadCpus();

    const auto white_name = engine_configs.white.name;
    const auto black_name = engine_configs.black.name;

    auto& engine_cache_ = getEngineCache();

    auto white_engine = engine_cache_.getEntry(white_name, engine_configs.white, rl);
    auto black_engine = engine_cache_.getEntry(black_name, engine_configs.black, rl);

    util::ScopeGuard lock1((*white_engine)->getConfig().restart ? nullptr : &(*white_engine));
    util::ScopeGuard lock2((*black_engine)->getConfig().restart ? nullptr : &(*black_engine));

    if (atomic::stop.load()) return;

    LOG_TRACE_THREAD("Game {} between {} and {} starting", game_id, white_name, black_name);

    start();

    auto match = Match(opening, game_id);

    emitGameStarted(engine_configs, match.get(), round_id, game_id);

    auto* const obs = observer::get();

    if (obs) {
        observer::GameStart info;
        info.slot      = observer::slot();
        info.game_id   = game_id;
        info.round_id  = round_id;
        info.white     = white_name;
        info.black     = black_name;
        info.start_fen = match.get().fen;
        for (const auto& move : match.get().moves) info.book_moves.push_back(move.move);
        info.white_time = TimeControl(engine_configs.white.limit.tc).getTimeLeft();
        info.black_time = TimeControl(engine_configs.black.limit.tc).getTimeLeft();
        obs->onGameStart(info);
    }

    // An engine that does not start may only be slow to, or short of memory for a moment: in a run left alone for
    // days, it gets a few more tries with a new process before the tournament stops. The game has not begun, so
    // it is the same game that is played. A game no longer wanted meanwhile is given up quietly.
    bool given_up = false;
    for (int attempt = 1;; ++attempt) {
        match.start(*white_engine->get(), *black_engine->get(), cpus);
        const auto& failure = match.startupFailure();
        if (!failure || atomic::stop.load()) break;

        auto& engine    = failure->first == chess::Color::WHITE ? white_engine->get() : black_engine->get();
        const auto name = engine->getConfig().name;
        if (!gameWanted(game_id)) {
            given_up = true;
            break;
        }
        if (attempt > ENGINE_START_RETRIES) {
            atomic::stop                 = true;
            atomic::abnormal_termination = true;
            Logger::print<Logger::Level::FATAL>("Fatal; {} engine startup failure: \"{}\"", name, failure->second);
            break;
        }

        Logger::print<Logger::Level::WARN>("Warning; {} engine startup failure: \"{}\", trying again in {} s", name,
                                           failure->second, ENGINE_START_RETRY_PAUSE.count());
        restartEngine(engine);
        // Only the time the game is not held counts: a pause stops the clock of the wait.
        auto waited = std::chrono::steady_clock::duration::zero();
        auto last   = std::chrono::steady_clock::now();
        while (!atomic::stop.load() && waited < ENGINE_START_RETRY_PAUSE && gameWanted(game_id)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            const auto now = std::chrono::steady_clock::now();
            if (!gameHeld(game_id)) waited += now - last;
            last = now;
        }
        if (!atomic::stop.load() && !gameWanted(game_id)) {
            given_up = true;
            break;
        }
    }

    // Tells the observer whether the game was scored, using the same decision as below.
    const auto notify_end = [&](bool scored) {
        if (obs) obs->onGameEnd(observer::slot(), game_id, round_id, match.get(), scored);
    };

    if (given_up) {
        notify_end(false);
        emitGameAborted(match.get(), game_id);
        return;
    }

    LOG_TRACE_THREAD("Game {} between {} and {} finished", game_id, white_name, black_name);

    if (match.isStallOrDisconnect()) {
        LOG_WARN_THREAD("Game {} between {} and {} stalled / disconnected", game_id, white_name, black_name);

        if (!config.recover) {
            if (!atomic::stop.exchange(true)) {
                Logger::print<Logger::Level::WARN>(
                    "Game {} stalled / disconnected and no recover option set for engine, stopping tournament.",
                    game_id);

                const auto match_data = match.get();

                notify_end(true);
                emitGameFinished(match_data, game_id, false);

                finish({match_data}, match_data.reason, {*white_engine->get(), *black_engine->get()});

                atomic::abnormal_termination = true;
            } else {
                notify_end(false);
                emitGameAborted(match.get(), game_id);
            }
            return;
        }

        // restart the engine when recover is enabled

        if ((*white_engine)->isready().code != engine::process::Status::OK) {
            restartEngine(white_engine->get());
        }
        if ((*black_engine)->isready().code != engine::process::Status::OK) {
            restartEngine(black_engine->get());
        }
    }

    const auto match_data = match.get();

    // If the game was interrupted(didn't completely finish)
    const bool scored = match_data.termination != MatchTermination::INTERRUPT && !atomic::stop;
    notify_end(scored);

    if (scored) {
        if (!config.pgn.file.empty()) {
            const auto pgn_game_id = events::EventWriter::enabled() ? std::make_optional(game_id) : std::nullopt;
            const auto pgn_str     = pgn::PgnBuilder(config.pgn, match_data, round_id + 1, pgn_game_id).get();
            file_writer_pgn_->write(pgn_str);
        }

        if (!config.epd.file.empty()) {
            file_writer_epd_->write(epd::EpdBuilder(config.variant, match_data).get());
        }

        emitGameFinished(match_data, game_id, !config.pgn.file.empty());

        const auto result = pgn::PgnBuilder::getResultFromWhiteMatch(match_data.players.white);
        LOG_TRACE_THREAD("Game {} finished with result {}", game_id, result);

        finish({match_data}, match_data.reason, {*white_engine->get(), *black_engine->get()});

        startNext();
    } else {
        emitGameAborted(match_data, game_id);
    }

    // remove engines if restart is enabled, frees up memory
    if (white_engine->get()->getConfig().restart) engine_cache_.deleteFromCache(white_engine);
    if (black_engine->get()->getConfig().restart) engine_cache_.deleteFromCache(black_engine);

    trackLoss(match_data);
}

void BaseTournament::trackLoss(const MatchData& match_data) {
    const auto losing_player = match_data.getLosingPlayer();
    if (!losing_player.has_value()) return;

    switch (match_data.termination) {
        case MatchTermination::TIMEOUT:
            tracker_.report_timeout(losing_player->config.name);
            break;
        case MatchTermination::DISCONNECT:
        case MatchTermination::STALL:
            tracker_.report_disconnect(losing_player->config.name);
            break;
        default:
            break;
    }
}

int BaseTournament::getMaxAffinity(const std::vector<EngineConfiguration>& configs) const noexcept {
    constexpr auto transform = [](const auto& val) { return std::stoi(val); };
    const auto first_threads = configs[0].getOption<int>("Threads", transform).value_or(1);

    for (const auto& config : configs) {
        const auto threads = config.getOption<int>("Threads", transform).value_or(1);

        // thread count in all configs has to be the same for affinity to work,
        // otherwise we set it to 0 and affinity is disabled
        // if (threads != first_threads) {
        //     return 0;
        // }

        // only enable for 1 thread currently
        if (threads != 1) {
            return 0;
        }
    }

    return first_threads;
}

void BaseTournament::restartEngine(std::unique_ptr<engine::UciEngine>& engine) {
    LOG_TRACE_THREAD("Restarting engine {}", engine->getConfig().name);
    auto config = engine->getConfig();
    auto rl     = engine->isRealtimeLogging();
    engine      = std::make_unique<engine::UciEngine>(config, rl);
}

std::size_t BaseTournament::setResults(const stats_map& results) {
    LOG_TRACE("Setting results...");

    scoreboard_.setResults(results);

    std::size_t total = 0;

    for (const auto& pair1 : scoreboard_.getResults()) {
        const auto& stats = pair1.second;

        total += stats.wins + stats.losses + stats.draws;
    }

    return total;
}

}  // namespace fastchess
