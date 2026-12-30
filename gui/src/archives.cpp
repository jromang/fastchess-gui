#include "archives.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iterator>

#include "zip.hpp"

extern "C" int stbi_zlib_decode_noheader_buffer(char* obuffer, int olen, const char* ibuffer, int ilen);

namespace fcg::archives {
namespace {
constexpr auto BAD = "invalid release archive";

std::string tar(std::string_view bytes, const Entry& each) {
    while (bytes.size() >= 512) {
        const auto header = bytes.substr(0, 512);
        if (header.find_first_not_of('\0') == std::string_view::npos) return {};
        const auto name   = header.substr(0, 100);
        std::size_t size  = 0;
        const auto length = header.data() + 124;
        if (std::from_chars(length, length + 12, size, 8).ec != std::errc{}) return BAD;
        bytes.remove_prefix(512);
        if (size > bytes.size()) return BAD;
        const auto padded = (size + 511) / 512 * 512;
        if (padded > bytes.size()) return BAD;
        if (header[156] == '0' || header[156] == '\0') {
            if (!each(std::string(name.substr(0, name.find('\0'))), bytes.substr(0, size))) return {};
        } else if (header[156] != '5')
            return BAD;
        bytes.remove_prefix(padded);
    }
    return BAD;
}

// Info-ZIP writes the sizes into each local header when writing a regular file. Reject streamed entries.
std::string zip(std::string_view bytes, const Entry& each) {
    const auto word  = [&](size_t i) { return uint32_t(uint8_t(bytes[i])) | (uint32_t(uint8_t(bytes[i + 1])) << 8); };
    const auto dword = [&](size_t i) { return word(i) | (word(i + 2) << 16); };
    while (bytes.size() >= 30) {
        if (dword(0) == 0x02014b50) return {};
        if (dword(0) != 0x04034b50 || (word(6) & 9)) return BAD;
        const auto method = word(8), packed = dword(18), size = dword(22);
        const auto offset = 30 + word(26) + word(28);
        if (offset > bytes.size() || packed > bytes.size() - offset || size > 256u * 1024 * 1024) return BAD;
        const std::string name(bytes.substr(30, word(26)));
        auto data = bytes.substr(offset, packed);
        bytes.remove_prefix(offset + packed);
        if (name.empty()) return BAD;
        if (name.back() == '/') continue;
        std::string decoded;
        if (method == 8) {
            decoded.resize(size);
            if (stbi_zlib_decode_noheader_buffer(decoded.data(), static_cast<int>(size), data.data(),
                                                 static_cast<int>(packed)) != static_cast<int>(size))
                return BAD;
            data = decoded;
        } else if (method != 0 || packed != size)
            return BAD;
        if (!each(name, data)) return {};
    }
    return BAD;
}
}  // namespace

std::string readFiles(const std::filesystem::path& file, const Entry& each) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return "cannot read the archive";
    const std::string bytes{std::istreambuf_iterator<char>(in), {}};
    if (bytes.starts_with("PK")) return zip(bytes, each);
    const auto data = gunzipped(bytes);
    return data ? tar(*data, each) : BAD;
}
}  // namespace fcg::archives
