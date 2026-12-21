#include "../src/text/freetype_metrics.h"
#include "cppux.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace cppux;
using namespace cppux::text;
void check(bool value, const char *message) {
  if (!value) throw std::runtime_error(message);
}
int main(int argc, char **argv) {
  FT_Library library = nullptr;
  FT_Face face = nullptr;
  try {
    check(argc == 2, "expected reference font");
    check(!FT_Init_FreeType(&library), "FreeType init");
    check(!FT_New_Face(library, argv[1], 0, &face), "reference open");
    register_all_backends();
    auto *backend = font_manager::instance().find_backend("freetype");
    check(backend != nullptr, "FreeType runtime registered");
    for (double size : {12., 16., 31.5}) {
      font_request request;
      request.file = argv[1];
      request.size_px = size;
      std::string error;
      auto actual = backend->open(request, &error);
      check(bool(actual), "runtime open");
      check(std::abs(actual->metrics().x_height - freetype_x_height(face, size)) < 1e-9,
            "runtime uses OS/2 metric");
    }
    // Mutate FreeType's parsed table, not a font file: cover v2 data,
    // old/missing-table sentinel and unspecified x-height deterministically.
    auto *os2 = static_cast<TT_OS2 *>(FT_Get_Sfnt_Table(face, ft_sfnt_os2));
    check(os2 && face->units_per_EM, "SFNT fixture required");
    const auto saved = *os2;
    os2->version = 2;
    os2->sxHeight = face->units_per_EM * 3 / 5;
    check(std::abs(freetype_x_height(face, 31.5) -
          double(os2->sxHeight) * 31.5 / face->units_per_EM) < 1e-9, "scaled x-height");
    os2->sxHeight = 0;
    check(freetype_x_height(face, 16) == 8, "unspecified fallback");
    os2->sxHeight = face->units_per_EM;
    for (auto version : {0, 1, 0xffff}) {
      os2->version = version;
      check(freetype_x_height(face, 16) == 8, "old/missing table fallback");
    }
    *os2 = saved;
    FT_Done_Face(face);
    FT_Done_FreeType(library);
    std::cout << "OS/2 x-height scaling and fallback: PASS\n";
    return 0;
  } catch (const std::exception &e) {
    if (face) FT_Done_Face(face);
    if (library) FT_Done_FreeType(library);
    std::cerr << e.what() << "\n";
    return 1;
  }
}
