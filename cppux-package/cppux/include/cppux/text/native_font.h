#pragma once
#include "font.h"
namespace cppux::text {
/// Open a validated .cxf file. Failure returns nullptr and optionally an error.
/// A8 strikes: no FreeType, complex shaping, color, LCD or synthetic
/// emboldening.
CPPUX_API std::shared_ptr<font_face>
open_native_font(const font_request &, std::string *error = nullptr);
} // namespace cppux::text
