#pragma once

// HTTP and HTTPS requests, for Lichess, GitHub, the downloads and the check for a new version: Mbed TLS, linked in,
// trusting only the root certificates of tls_roots.cpp, and a client of the little HTTP/1.1 they need. HTTPS goes
// through the proxy the environment names, if any.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "net_failure.hpp"

namespace fcg {

struct HttpResult {
    int status = 0;  // HTTP status, 0 when there was no answer
    std::string body;
    std::string error;      // why there was no answer
    std::string head = {};  // httpRequest: the status line and headers as they came (httpHeader() reads one)
};

struct HttpRequest {
    std::string url;           // http:// or https://
    std::string token;         // sent as "Authorization: Bearer <token>" when not empty
    std::string content_type;  // of the body
    std::string body;
    int timeout_s      = 20;  // to connect, and then without a byte of the answer
    std::string method = "POST";
    std::vector<std::pair<std::string, std::string>> headers;  // more of them: (name, value)
};

// The request, sent with the User-Agent "fastchess-gui/<version>", its answer whole (a redirection's too: not
// followed). `cancel`, when set, stops it within a quarter of a second, the connection closed ("cancelled"); a TLS
// handshake under way, or a proxy's answer to CONNECT, runs to the request's timeout first.
[[nodiscard]] HttpResult httpRequest(const HttpRequest& request, const std::atomic<bool>* cancel = nullptr);
// The same, as a POST.
[[nodiscard]] HttpResult httpPost(const HttpRequest& request);

// application/x-www-form-urlencoded, from (name, value) pairs.
[[nodiscard]] std::string formEncode(const std::vector<std::pair<std::string, std::string>>& fields);

// A body sent with Transfer-Encoding: chunked, put back together; the text as it is when it is not one.
[[nodiscard]] std::string unchunk(std::string_view body);

// The proxy an HTTPS connection to `host` goes through, from the environment as curl reads it: https_proxy or
// HTTPS_PROXY, otherwise all_proxy or ALL_PROXY; none when no_proxy or NO_PROXY names the host. An http:// proxy,
// with a user and a password or not, through which the connection is tunnelled with CONNECT.
struct Proxy {
    std::string host;
    std::string port;
    std::string authorization;  // the value of Proxy-Authorization, empty without a user
    std::string variable;       // the variable it comes from, to name it in messages
    std::string error;          // why it cannot be used (a proxy set is not passed by for all that)
};
using Environment = std::function<std::optional<std::string>(const char* name)>;
[[nodiscard]] std::optional<Proxy> proxyFor(std::string_view host, const Environment& environment);
// From the environment of the program.
[[nodiscard]] std::optional<Proxy> proxyFor(std::string_view host);

// True when `list`, as NO_PROXY has it ("*", or names and addresses separated by commas), names `host`: a name
// also covers the names under it.
[[nodiscard]] bool noProxy(std::string_view list, std::string_view host);

// A response read as it comes, for Lichess's streams (NDJSON events, a game's or a broadcast's moves as they are
// played) and big downloads: its status and head first, then its body a piece at a time, a chunked body decoded.
struct HttpStream {
    // The status and the head of the answer as it came (its status line and headers, without the blank line after
    // them; httpHeader() reads one); false stops.
    std::function<bool(int status, std::string_view head)> on_head;
    // A piece of the body; false stops.
    std::function<bool(std::string_view data)> on_data;
    const std::atomic<bool>* cancel = nullptr;  // set: stops within a quarter of a second (as httpRequest's)
    int idle_s                      = 30;       // nothing received for so long: the server is given up
    int redirects = 5;  // followed at most (301, 302, 303, 307, 308); the token goes to its own site only
};

// The request, its answer given to `stream` as it comes. The result's body stays empty; its error says why the
// answer stopped early ("cancelled" when `cancel` stopped it), empty when it came whole or `stream` stopped it.
[[nodiscard]] HttpResult httpStream(const HttpRequest& request, const HttpStream& stream);

// A header's value in the head of an answer, its name matched whatever its case; none when it is not there.
[[nodiscard]] std::optional<std::string> httpHeader(std::string_view head, std::string_view name);

// A chunked body (Transfer-Encoding: chunked) decoded a piece at a time, as it comes.
class ChunkDecoder {
   public:
    // The data of `in` given to `out`. False when `out` asked to stop, or when the chunks are not well formed
    // (failed()).
    bool feed(std::string_view in, const std::function<bool(std::string_view)>& out);
    [[nodiscard]] bool done() const noexcept { return state_ == State::Done; }
    [[nodiscard]] bool failed() const noexcept { return failed_; }

   private:
    enum class State { Size, Data, DataEnd, Trailer, Done };
    State state_ = State::Size;
    std::string line_;
    uint64_t left_ = 0;
    bool failed_   = false;
};

struct DownloadProgress {
    std::atomic<uint64_t> bytes{0};  // of the file, written so far (what an earlier try kept included)
    std::atomic<uint64_t> size{0};   // of the whole file, 0 while not known
};

struct Download {
    bool ok = false;
    std::string error;   // "cancelled" when `cancel` stopped it; in English, with the address or the file: the log's
    NetFailure failure;  // why it stopped, as a kind, the file's path beside: what the window words
    uint64_t bytes = 0;
    bool resumed   = false;  // went on from where an earlier try stopped
    int status     = 0;      // the server's last answer, 0 when there was none
};

// `url` saved as `file`, its folder made if need be. Written to <file>.part, which a later call resumes from where it
// stopped when the server takes a Range (and the file there has not changed since), then renamed. Checked against
// `sha256` (hexadecimal) when given: a file that differs is removed.
[[nodiscard]] Download httpDownload(const std::string& url, const std::filesystem::path& file,
                                    DownloadProgress* progress = nullptr, const std::atomic<bool>* cancel = nullptr,
                                    std::string_view sha256 = {});

// The host of an http:// or https:// URL, without its port; empty when it is not one.
[[nodiscard]] std::string urlHost(std::string_view url);

// The SHA-256 of a file, in hexadecimal; empty when it cannot be read.
[[nodiscard]] std::string sha256File(const std::filesystem::path& file);

}  // namespace fcg
