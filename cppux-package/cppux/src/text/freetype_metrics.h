#pragma once
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H

namespace cppux::text {
inline double freetype_x_height(FT_Face face, double size) {
  const auto *os2 = static_cast<const TT_OS2 *>(FT_Get_Sfnt_Table(face, ft_sfnt_os2));
  // sxHeight was introduced in OS/2 version 2; older/missing tables
  // and unspecified (zero) values retain the historical half-em fallback.
  if (os2 && os2->version != 0xffff && os2->version >= 2 &&
      os2->sxHeight > 0 && face->units_per_EM)
    return double(os2->sxHeight) * size / face->units_per_EM;
  return size * .5;
}
} // namespace cppux::text
