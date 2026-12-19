// PengVIn's overlay font has the printable ASCII range and a few symbols (degree, micro, middle dot, multiplication sign,
// en dash) and nothing else: any other character is drawn as "?". The menu's text goes through fold() on its way out,
// so Spanish reads "Cambiando el dinero..." and not "Cambiando el dinero?" and the n with a tilde as a plain n.
#pragma once

#include <string>
#include <string_view>

namespace ascii_text {
// The same text with every character the overlay font lacks replaced by its nearest ASCII spelling.
// Characters from scripts the font may get later (CJK and above) are left alone.
std::string fold(std::string_view text);
}
