#pragma once
// Portable load/save/revert state for an edited settings document. A host
// supplies parsing, serialisation, validation, an equality predicate and an
// external-edit check; this owns the dirty comparison, the on-disk snapshot and
// the repair flag.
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
    // is what makes "someone created it behind our back" detectable.
    std::optional<std::string> original;
    bool loaded = false;
    // Set when the file existed but could not be parsed; the draft holds defaults
    // and saving replaces the file.
    bool repair = false;
    std::string warning;
    // The equality predicate is a callable rather than operator== so a host whose
    // types already expose a named comparison does not have to add an operator.
    template <class Equal>
    bool dirty(Equal&& equal) const {
        return loaded && !equal(base, draft);
    }
    template <class Equal>
    void revert(Equal&& equal) {
        (void)equal;
        draft = base;
    }
    // ParseHook: (const std::string& bytes, T& out) -> void, throwing to reject.
    // A rejected file keeps a usable default draft and flags repair rather than
    // failing the load.
    template <class ParseHook>
    void load(const std::optional<std::string>& bytes, ParseHook&& parse) {
        T next{};
        std::string message;
        if (bytes) {
            try {
                parse(*bytes, next);
            } catch (const std::exception& e) {
                message = e.what();
            }
        }
        original = bytes;
        base = next;
        draft = std::move(next);
        loaded = true;
        repair = !message.empty();
        warning = std::move(message);
    }
    // A host may supply an already-parsed value, such as a migration result. This
    // is a distinct name rather than an overload: a template pass-by-forwarding-
    // reference would otherwise be preferred for a non-callable argument and fail
    // inside the body instead of selecting this path.
    void load_value(const std::optional<std::string>& bytes, const T& value) {
        original = bytes;
        base = value;
        draft = value;
        loaded = true;
        repair = false;
        warning.clear();
    }
    // ValidateHook(T&) -> void, throwing on an invalid draft.
    // UnchangedHook(const std::optional<std::string>&) -> void, throwing when the
    // file no longer matches what this session read.
    // SerializeHook(const T&) -> std::string.
    // BeforeWriteHook(const T& committed, const T& draft) -> void, running after
    // validation and before the write. A host that must inspect the committed
    // state, such as deciding whether a change can apply live, does it here.
    // WriteHook(const std::string&) -> void, performing the atomic write.
    // AfterWriteHook(const std::string& bytes) -> void, running once the write has
    // succeeded and the committed state has been updated.
    template <class ValidateHook, class UnchangedHook, class SerializeHook, class BeforeWriteHook, class WriteHook, class AfterWriteHook>
    void save(ValidateHook&& validate, UnchangedHook&& unchanged, SerializeHook&& serialize, BeforeWriteHook&& beforeWrite, WriteHook&& write, AfterWriteHook&& afterWrite) {
        if (!loaded) throw std::runtime_error("Load the settings first");
        validate(draft);
        unchanged(original);
        auto bytes = serialize(draft);
        beforeWrite(base, draft);
        write(bytes);
        original = bytes;
        base = draft;
        repair = false;
        warning.clear();
        afterWrite(bytes);
    }
};
}
