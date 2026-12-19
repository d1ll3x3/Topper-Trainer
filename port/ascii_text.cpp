#include "ascii_text.hpp"

#include <cstdint>

namespace ascii_text {
namespace {
// The spelling of a code point the overlay font lacks; nullptr to keep it as it is.
const char* spelling(std::uint32_t c) {
    switch (c) {
    // Latin-1 Supplement
    case 0xA0: return " ";
    case 0xA1: case 0xBF: return "";                       // inverted ! and ?
    case 0xA9: return "(c)"; case 0xAB: case 0xBB: return "\"";
    case 0xAA: return "a"; case 0xBA: return "o";
    case 0xC0: case 0xC1: case 0xC2: case 0xC3: case 0xC4: case 0xC5: return "A";
    case 0xC6: return "AE"; case 0xC7: return "C";
    case 0xC8: case 0xC9: case 0xCA: case 0xCB: return "E";
    case 0xCC: case 0xCD: case 0xCE: case 0xCF: return "I";
    case 0xD0: return "D"; case 0xD1: return "N";
    case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD6: case 0xD8: return "O";
    case 0xD9: case 0xDA: case 0xDB: case 0xDC: return "U";
    case 0xDD: return "Y"; case 0xDF: return "ss";
    case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE4: case 0xE5: return "a";
    case 0xE6: return "ae"; case 0xE7: return "c";
    case 0xE8: case 0xE9: case 0xEA: case 0xEB: return "e";
    case 0xEC: case 0xED: case 0xEE: case 0xEF: return "i";
    case 0xF0: return "d"; case 0xF1: return "n";
    case 0xF2: case 0xF3: case 0xF4: case 0xF5: case 0xF6: case 0xF8: return "o";
    case 0xF9: case 0xFA: case 0xFB: case 0xFC: return "u";
    case 0xFD: case 0xFF: return "y";
    // Punctuation and symbols
    case 0x2018: case 0x2019: case 0x201A: return "'";
    case 0x201C: case 0x201D: case 0x201E: return "\"";
    case 0x2014: return "-"; case 0x2022: return "*"; case 0x2026: return "...";
    case 0x2190: return "<"; case 0x2192: return ">"; case 0x2191: return "^"; case 0x2193: return "v";
    case 0x20AC: return "EUR";
    default: break;
    }
    // Latin Extended-A, the common ones, by base letter.
    if (c >= 0x100 && c <= 0x17F) {
        static const char* const table =
            "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiJjJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
        const std::uint32_t i = c - 0x100;
        if (i < 0x80) {
            static thread_local char one[2];
            one[0] = table[i < std::char_traits<char>::length(table) ? i : 0];
            one[1] = 0;
            return one;
        }
    }
    return nullptr;
}

bool font_has(std::uint32_t c) {
    return (c >= 0x20 && c <= 0x7E) || c == 0xB0 || c == 0xB5 || c == 0xB7 || c == 0xD7 || c == 0x2013;
}
}  // namespace

std::string fold(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const auto b = static_cast<unsigned char>(text[i]);
        if (b < 0x80) { out += static_cast<char>(b); ++i; continue; }
        // Decode one UTF-8 sequence; a malformed byte is kept as a '?'.
        std::uint32_t c = 0;
        std::size_t len = 0;
        if ((b & 0xE0) == 0xC0) { c = b & 0x1F; len = 2; }
        else if ((b & 0xF0) == 0xE0) { c = b & 0x0F; len = 3; }
        else if ((b & 0xF8) == 0xF0) { c = b & 0x07; len = 4; }
        if (!len || i + len > text.size()) { out += '?'; ++i; continue; }
        bool ok = true;
        for (std::size_t k = 1; k < len; ++k) {
            const auto cont = static_cast<unsigned char>(text[i + k]);
            if ((cont & 0xC0) != 0x80) { ok = false; break; }
            c = (c << 6) | (cont & 0x3F);
        }
        if (!ok) { out += '?'; ++i; continue; }
        if (font_has(c) || c >= 0x2E80) out.append(text.substr(i, len));   // the font has it, or it is a script left alone
        else if (const char* s = spelling(c)) out += s;
        else out += '?';
        i += len;
    }
    return out;
}
}  // namespace ascii_text
