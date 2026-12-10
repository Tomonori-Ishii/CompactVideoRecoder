#include "storage/state_file.hpp"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace vr {

namespace {

std::string escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '"') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

// 値の位置（"key": の後ろ）を探す。見つからなければ npos。
std::size_t findValue(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\":";
    const auto pos = json.find(needle);
    if (pos == std::string::npos) return std::string::npos;
    std::size_t i = pos + needle.size();
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    return i;
}

std::optional<std::string> readString(const std::string& json, const std::string& key) {
    auto i = findValue(json, key);
    if (i == std::string::npos || i >= json.size() || json[i] != '"') return std::nullopt;
    ++i;
    std::string out;
    while (i < json.size() && json[i] != '"') {
        if (json[i] == '\\' && i + 1 < json.size()) ++i;
        out.push_back(json[i]);
        ++i;
    }
    if (i >= json.size()) return std::nullopt;
    return out;
}

bool isNullAt(const std::string& json, const std::string& key) {
    auto i = findValue(json, key);
    return i != std::string::npos && json.compare(i, 4, "null") == 0;
}

std::optional<std::uint64_t> readNumber(const std::string& json, const std::string& key) {
    auto i = findValue(json, key);
    if (i == std::string::npos || i >= json.size() || !std::isdigit(static_cast<unsigned char>(json[i]))) {
        return std::nullopt;
    }
    return std::strtoull(json.c_str() + i, nullptr, 10);
}

}  // namespace

std::string toJson(const StateInfo& info) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"version\": " << info.version << ",\n";
    os << "  \"state\": \"" << escape(info.state) << "\",\n";
    os << "  \"startedAt\": \"" << escape(info.startedAt) << "\",\n";
    os << "  \"encoder\": \"" << escape(info.encoder) << "\",\n";
    os << "  \"partialPath\": ";
    if (info.partialPath) {
        os << "\"" << escape(*info.partialPath) << "\"";
    } else {
        os << "null";
    }
    os << ",\n";
    os << "  \"framesRecorded\": " << info.framesRecorded << ",\n";
    os << "  \"fps\": " << info.fps << ",\n";
    os << "  \"fpsChanges\": [";
    for (std::size_t i = 0; i < info.fpsChanges.size(); ++i) {
        if (i) os << ", ";
        os << "[" << info.fpsChanges[i].first << ", " << info.fpsChanges[i].second << "]";
    }
    os << "]\n";
    os << "}\n";
    return os.str();
}

std::optional<StateInfo> fromJson(const std::string& json) {
    StateInfo info;
    const auto version = readNumber(json, "version");
    const auto state = readString(json, "state");
    const auto startedAt = readString(json, "startedAt");
    const auto encoder = readString(json, "encoder");
    const auto frames = readNumber(json, "framesRecorded");
    if (!version || !state || !startedAt || !encoder || !frames) return std::nullopt;

    info.version = static_cast<int>(*version);
    info.state = *state;
    info.startedAt = *startedAt;
    info.encoder = *encoder;
    info.framesRecorded = *frames;
    if (!isNullAt(json, "partialPath")) {
        info.partialPath = readString(json, "partialPath");
        if (!info.partialPath) return std::nullopt;
    }
    return info;
}

bool writeStateFile(const std::filesystem::path& dir, const StateInfo& info, std::error_code& ec) {
    const auto target = dir / "state.json";
    const auto tmp = dir / "state.json.tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            ec = std::make_error_code(std::errc::io_error);
            return false;
        }
        out << toJson(info);
        out.flush();
        if (!out) {
            ec = std::make_error_code(std::errc::io_error);
            return false;
        }
    }
    std::filesystem::rename(tmp, target, ec);
    return !ec;
}

std::optional<StateInfo> readStateFile(const std::filesystem::path& dir) {
    std::ifstream in(dir / "state.json", std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream buf;
    buf << in.rdbuf();
    return fromJson(buf.str());
}

}  // namespace vr
