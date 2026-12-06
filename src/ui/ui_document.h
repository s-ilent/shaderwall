#pragma once
// Portable load/save/revert state for an edited settings document. A host
// supplies parse, serialize, validate and an external-edit check; this owns the
// dirty comparison, the optional on-disk snapshot and the repair flag.
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
namespace swui {
template <class T>
struct Document {
    T base{}, draft{};
    // The bytes last read or written. Absent means the file did not exist, which
    // is what makes "the user created it behind our back" detectable.
    std::optional<std::string> original;
    bool loaded = false;
    // Set when the file existed but could not be parsed; the draft is defaults and
    // saving replaces the file.
    bool repair = false;
    std::string warning;
    bool dirty() const { return loaded && base != draft; }
    void revert() {
        draft = base;
        warning.clear();
    }
    // ParseHook: (const std::string& bytes, T& out) -> std::string warning.
    // A warning keeps a usable default draft and flags repair instead of failing.
    template <class ParseHook>
    void load(std::optional<std::string> bytes, ParseHook&& parse) {
        T next{};
        std::string message;
        if (bytes) {
            try {
                parse(*bytes, next);
            } catch (const std::exception& e) {
                message = e.what();
            }
        }
        original = std::move(bytes);
        base = next;
        draft = std::move(next);
        loaded = true;
        repair = !message.empty();
        warning = std::move(message);
    }
    // ValidateHook(T&) -> void, throwing on an invalid draft.
    // UnchangedHook(const std::optional<std::string>&) -> void, throwing when the
    // file changed since it was read.
    // WriteHook(const std::string&) -> void, performing the atomic write.
    // CommitHook(const std::string&) -> void, running after the file is committed.
    template <class ValidateHook, class UnchangedHook, class SerializeHook, class WriteHook, class CommitHook>
    void save(ValidateHook&& validate, UnchangedHook&& unchanged, SerializeHook&& serialize, WriteHook&& write, CommitHook&& commit) {
        if (!loaded) throw std::runtime_error("Load the settings first");
        validate(draft);
        unchanged(original);
        auto bytes = serialize(draft);
        write(bytes);
        original = bytes;
        base = draft;
        repair = false;
        warning.clear();
        commit(bytes);
    }
};
}
