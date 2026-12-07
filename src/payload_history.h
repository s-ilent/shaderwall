#pragma once
// Known historical payload identities for the bundled shaders.
//
// Adoption compares a legacy library copy against the payload that ships now, so
// it can only recognise a copy of the *current* version. Once a bundled shader has
// been updated, an untouched older copy no longer matches and the conservative
// refusal would keep it forever. This file records the fingerprints of payloads
// that shipped in earlier releases, so those copies are still recognised as
// untouched.
//
// The fingerprints are generated from repository history by
// `tools/payload_history.py` and committed with the release. A fingerprint is a
// change detector, not a security boundary: it decides only whether a file is
// byte-for-byte one ShaderWall shipped, and a false match is recoverable because
// adoption renames the copy aside rather than deleting it.
//
// Portable: no Windows, renderer or ImGui dependency.
#include "settings.h"
#include "config_toml.h"
#include "file_io.h"
#include "../third_party/tomlplusplus/toml.hpp"
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
namespace swpayload {
inline constexpr size_t maxBytes = 256 * 1024, maxIds = 256, maxEntriesPerId = 64;

// Fingerprint of a payload. Mirrors the FNV-1a used for thumbnail stamps so one
// definition of "same bytes" covers both.
inline uint64_t fingerprint(const std::string& bytes) {
    uint64_t hash = 1469598103934665603ull;
    const auto mix = [&hash](const char* data, size_t size) {
        for (size_t i = 0; i < size; ++i) {
            hash ^= static_cast<unsigned char>(data[i]);
            hash *= 1099511628211ull;
        }
    };
    const std::string length = std::to_string(bytes.size());
    mix(length.data(), length.size());
    mix(bytes.data(), bytes.size());
    return hash;
}
inline std::string text(uint64_t value) {
    // Fixed width so a fingerprint is stable as a file entry and as a comparison.
    static constexpr char digits[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) {
        out[static_cast<size_t>(i)] = digits[value & 0xf];
        value >>= 4;
    }
    return out;
}

struct History {
    // id -> fingerprints of payloads that shipped under that id previously.
    std::map<std::string, std::vector<std::string>> known;
    bool recognises(const std::string& id, const std::string& fingerprint) const {
        const auto found = known.find(id);
        if (found == known.end()) return false;
        for (const auto& value : found->second)
            if (value == fingerprint) return true;
        return false;
    }
    bool empty() const noexcept { return known.empty(); }
};

// Schema:
//   version = 1
//   [payload]
//   aurora = ["<fingerprint>", ...]
inline History parse(const std::string& source) {
    const auto table = swconfig::parse(source, maxBytes);
    swconfig::version(table, 1);
    History history;
    for (const auto& [key, node] : table) {
        if (key.str() == "version") continue;
        if (key.str() != "payload") throw std::runtime_error("Unknown payload history key: " + std::string(key.str()));
        const auto* ids = node.as_table();
        if (!ids) throw std::runtime_error("payload history requires a payload table");
        if (ids->size() > maxIds) throw std::runtime_error("payload history has too many ids");
        for (const auto& [idNode, listNode] : *ids) {
            if (!swsettings::bundled_id_valid(idNode.str())) throw std::runtime_error("Invalid payload history id: " + std::string(idNode.str()));
            const auto* list = listNode.as_array();
            if (!list || list->size() > maxEntriesPerId) throw std::runtime_error("payload history entry must be a bounded array");
            std::vector<std::string> fingerprints;
            fingerprints.reserve(list->size());
            for (const auto& item : *list) {
                const auto value = swconfig::exact<std::string>(item, idNode.str());
                // A malformed fingerprint can only ever fail to match, so reject it
                // here rather than silently ignoring it.
                if (value.size() != 16 || value.find_first_not_of("0123456789abcdef") != std::string::npos)
                    throw std::runtime_error("Invalid payload fingerprint: " + value);
                fingerprints.push_back(value);
            }
            history.known.emplace(idNode.str(), std::move(fingerprints));
        }
    }
    return history;
}
// A missing or rejected history file is not an error: adoption then falls back to
// the conservative byte comparison against the current payload.
inline History load_optional(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec || !std::filesystem::is_regular_file(status)) return {};
    try {
        return parse(swfile::read(path, maxBytes, "payload history file"));
    } catch (const std::exception&) {
        return {};
    }
}
}
