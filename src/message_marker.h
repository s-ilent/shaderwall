#pragma once
// Marks English text that is translated where it is shown, not where it is
// produced. The runtime returns it unchanged; xgettext extracts it through the
// N_ keyword, so the message still reaches a catalogue.
constexpr const char* N_(const char* text) noexcept { return text; }
