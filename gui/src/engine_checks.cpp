#include "engine_checks.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <optional>
#include <regex>
#include <set>

#include "i18n.hpp"

namespace fcg {

// A fixed game with no repeated positions, captures or promotions. Replayed in the tests.
const char LONG_HISTORY[] =
    "b1c3 b8a6 c3b5 g8f6 b5a3 a8b8 g1h3 b8a8 h3g5 f6h5 g5e6 a6b4 e6f4 a8b8 f4g6 h5f6 g6h4 h7h5 a3c4 b4d5 "
    "h4g6 f6e4 g6h4 e4g5 c4a3 h8h6 a3c4 d5e3 c4a3 h6h8 h1g1 h8h6 a3b5 h6g6 b5a3 f7f6 a3c4 e8f7 a1b1 e3d5 "
    "c4a3 f7e6 a3c4 g5h7 c4d6 d5e3 b1a1 d8e8 d6e4 e6f7 e4g3 g6g5 h4f5 d7d5 g3h1 b8a8 h1g3 g5g4 g3e4 e8a4 "
    "a1b1 g4g5 f5g3 g5g4 g3h1 c8f5 e4c5 a8e8 c5e4 f7g8 e4c5 a4b5 a2a3 g4a4 c5e6 a4a6 e6d4 f5e6 d4f3 g8f7 "
    "f3h4 e6g4 h4f3 a6a4 h1g3 b5a5 g1h1 e8d8 h1g1 a5a6 c2c4 g4h3 b1a1 a6b5 a1b1 h3g4 f3h4 g4h3 b1a1 d8e8 "
    "h4g6 b5b6 g3e4 e8b8 e4c3 h3e6 c3a2 h7g5 b2b4 b6c5 g1h1 b8a8 g6f4 f7g8 h1g1 e6h3 f4g6 h3g4 g6h4 c5d6 "
    "d1b3 g4f5 h4g6 f5d3 b3c2 g8f7 h2h4 e3f5 a1b1 d6f4 b1b2 g5e6 c2b1 f4g3 g1h1 g3g5 b2b3 e6f4 b3b2 g5g3 "
    "a2c3 f7e6 b2b3 a8d8 c3e4 f4h3 g6e5 h3g1 e4d6 d8e8 c1b2 g3h2 d6b5 f5e3 f2f4 a4a6 e5f7 e8d8 b2e5 d8a8 "
    "e5d6 d3e4 d6c5 a6d6 b1d3 g1h3 d3c2 a8e8 b3d3 d6d7 b5d6 e3d1 d3f3 d1b2 c2b1 b2d1 d2d3 e4f5 c5f2 d7d8 "
    "f2g3 d8b8 b1b2 d1f2 b2d2 f2d1 d6c8 h3g5 c8b6 g5h3 b6a4 f5e4 a4b6 b8c8 d2a2 e4f5 a2b3 e8d8 f7d6 d5d4 "
    "d6e8 h3g1 b3c2 d8d6 e1d2 f5e4 d2c1 c8d8 c1d2 d1c3 b6a8 c3d1 c2b3 d1c3 d2c2 d8c8 g3e1 e4h7 e1f2 e6f5 "
    "c2b2 a7a6 f3h3 h2g3 b2a1 g3g5 h3f3 d6e6 f3e3 e6e4 a1b2 e4e5 b3a2 e5e4 h1h2 h7g6 a2b1 g5g4 a8b6 g1f3 "
    "b2b3 g4g5 b1c1 e7e6 b6a8 g6f7 h2h1 g5h6 c1d2 h6h8 d2a2 f3e1 a8b6 f8c5 b6d5 f5g4 f2g3 c3b5 a2a1 b5c3 "
    "e3f3 c5e7 g3h2 c3b5 f3h3 e7d6 f4f5 c8d8 a1c3 e4f4 h2g3 f4e4 h1g1 d6c5 c3c1 d8d6 c1d2 e1c2 d2c1 h8f8 "
    "b3a4 b5a7 g3e5 d6b6 c1b1 a7b5 e5h2 e4e3 g2g3 f7g6 g1h1 f8e7 a4b3 c2e1 b1c1 b6d6 c1c3 d6d8 c3b2 e3e4";

namespace {

std::string lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return s;
}

// A hint only. Skip build targets and prefer a dotted release over a number in the engine's name.
std::string version(const std::string& text) {
    static const std::regex target(
        R"((x86[-_]?64|x86|x64|amd64|arm64|aarch64|win(32|64)|linux64|avx[-_]?[0-9.]*|sse[-_]?[0-9.]*|bmi2|popcnt|32[- ]?bit|64[- ]?bit))");
    static const std::regex number(R"([0-9]+(\.[0-9]+)*([-_.]?(alpha|beta|rc|dev)[-_.]?[0-9]*|[a-z]\b)?)");
    const auto clean = std::regex_replace(lower(text.substr(0, 256)), target, " ");
    std::string single;
    for (std::sregex_iterator i(clean.begin(), clean.end(), number), end; i != end; ++i) {
        const auto token = i->str();
        if (token.find('.') != std::string::npos) return token;
        if (token != "64" && token != "32" && (single.empty() || single == "0")) single = token;
    }
    return single;
}

std::optional<int64_t> integer(const std::string& value) {
    int64_t n;
    const auto end    = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, n);
    if (result.ec != std::errc{} || result.ptr != end) return {};
    return n;
}

// Read only the PE headers, direct import descriptors and names. Large engines embed their networks.
// All offsets are widened before addition. An incomplete or unknown image supplies no advice.
std::set<std::string> imports(std::ifstream& in) {
    const auto read = [&](uint64_t at, unsigned bytes = 4) -> uint32_t {
        unsigned char data[4]{};
        if (!in.seekg(at).read(reinterpret_cast<char*>(data), bytes)) return 0;
        uint32_t value = 0;
        for (unsigned i = 0; i < bytes; ++i) value |= uint32_t(data[i]) << (8 * i);
        return value;
    };
    if (read(0, 2) != 0x5a4d) return {};
    const uint64_t pe = read(0x3c);
    if (read(pe) != 0x4550) return {};
    const auto count      = read(pe + 6, 2);
    const uint64_t header = pe + 24;
    const auto size       = read(pe + 20, 2);
    const auto magic      = read(header, 2);
    if (count > 96 || (magic != 0x10b && magic != 0x20b)) return {};
    const unsigned directories = magic == 0x10b ? 96 : 112;
    if (size < directories + 16 || read(header + directories - 4) < 2) return {};
    const auto table = read(header + directories + 8);
    const auto bytes = read(header + directories + 12);
    if (!table || !bytes) return {};

    struct Section {
        uint32_t address, size, offset;
    };
    std::vector<Section> sections;
    for (unsigned i = 0; i < count; ++i) {
        const auto section = header + size + 40 * i;
        sections.push_back({read(section + 12), read(section + 16), read(section + 20)});
    }
    const auto offset = [&](uint64_t address) -> uint64_t {
        for (const auto& s : sections)
            if (address >= s.address && address - s.address < s.size) return address - s.address + s.offset;
        return 0;
    };
    std::set<std::string> names;
    for (unsigned i = 0; i < std::min(512u, bytes / 20); ++i) {
        const auto descriptor = offset(uint64_t(table) + 20 * i);
        if (!descriptor) return {};
        const auto name = read(descriptor + 12);
        if (!in) return {};
        if (!name) break;
        const auto at = offset(name);
        if (!at || !in.seekg(at)) return {};
        std::string dll;
        for (int c = in.get(); c != 0; c = in.get()) {
            if (c < 32 || c > 126 || c == '/' || c == '\\' || c == ':' || dll.size() >= 255) return {};
            dll += static_cast<char>(c);
        }
        names.insert(lower(dll));
    }
    return names;
}

}  // namespace

std::string dllAdvice(const std::filesystem::path& file) {
    if (lower(file.extension().string()) != ".exe") return {};
    std::ifstream in(file, std::ios::binary);
    auto extra = imports(in);
    // Common system libraries. Others may be installed on this PC but absent on the tester's.
    static const std::set<std::string> system = {
        "advapi32.dll", "bcrypt.dll",   "comctl32.dll", "comdlg32.dll",   "crypt32.dll", "dbghelp.dll", "gdi32.dll",
        "imm32.dll",    "iphlpapi.dll", "kernel32.dll", "kernelbase.dll", "msvcrt.dll",  "ntdll.dll",   "ole32.dll",
        "oleaut32.dll", "powrprof.dll", "psapi.dll",    "rpcrt4.dll",     "secur32.dll", "shell32.dll", "shlwapi.dll",
        "ucrtbase.dll", "user32.dll",   "userenv.dll",  "version.dll",    "winmm.dll",   "ws2_32.dll",  "wtsapi32.dll",
        "winhttp.dll",  "wininet.dll",  "setupapi.dll"};
    std::erase_if(extra, [](const auto& dll) {
        return system.contains(dll) || dll.starts_with("api-ms-") || dll.starts_with("ext-ms-");
    });
    if (extra.empty()) return {};
    std::error_code ec;
    auto dir = file.parent_path();
    if (dir.empty()) dir = ".";
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec)) extra.erase(lower(it->path().filename().string()));
    }
    std::string advice;
    for (const auto& dll : extra) advice += "! Check DLL availability on other computers: " + dll + "\n";
    return advice;
}

std::string ratingListAdvice(const std::string& file, const std::string& name,
                             const std::vector<UciOptionInfo>& options) {
    std::string advice;
    const auto binary = version(file), reported = version(name);
    if (reported.empty()) advice += "! No version detected in id name: " + name + "\n";
    if (binary.empty())
        advice += "! No version detected in file name: " + file + "\n";
    else if (!reported.empty() && binary != reported)
        advice += "! Version mismatch: " + file + " (" + binary + "), id name " + name + " (" + reported + ")\n";

    bool hash = false;
    for (const auto& o : options) {
        auto key = lower(o.name);
        std::erase_if(key, [](char c) { return c == '_' || c == ' ' || c == '-'; });
        const auto lo = integer(o.min), hi = integer(o.max), def = integer(o.default_value);
        if (o.type == "spin" && (!lo || !hi || !def || *lo > *def || *hi < *def))
            advice += "! Check spin bounds and default: " + o.name + "\n";
        if (key == "hash") {
            hash = true;
            if (o.type != "spin" || !lo || !hi || *lo > 256 || *hi < 256) advice += "! Check Hash support for 256 MB\n";
        }
        if (key == "threads" && def && *def > 1)
            advice += "! Threads defaults to " + o.default_value + " (check single-thread settings)\n";
        if (o.type == "check" && lower(o.default_value) == "true" &&
            (key.find("book") != std::string::npos || key.find("learn") != std::string::npos ||
             key.find("limitstrength") != std::string::npos))
            advice += "! Enabled by default: " + o.name + "\n";
    }
    if (!hash) advice += "! No Hash option advertised\n";
    return advice;
}

std::string engineReport(const EngineEntry& e) {
    std::string text = e.name + "\n";
    if (!e.id_name.empty()) text += "id name " + e.id_name + "\n";
    if (!e.id_author.empty()) text += "id author " + e.id_author + "\n";
    const auto result = [&](const char* title, int status, const std::string& when, const std::string& message) {
        if (status >= 0) text += fmt::format("\n{} ({}) {} {}\n", title, when, status ? "OK" : "FAIL", message);
    };
    result(TR("Check"), e.check_ok, e.check_when, e.check_message);
    if (e.check_ok >= 0) text += e.check_report;
    result(TR("Quick test"), e.test_ok, e.test_when, e.test_message);
    return text;
}

}  // namespace fcg
