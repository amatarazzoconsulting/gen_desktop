#include "../tools/font_atlas.h"
#include <iostream>
#include <limits>
int main() {
  using cppux::tools::atlas_height;
  if (atlas_height(8190, 1) != 8192 || atlas_height(8191, 0) != 8192)
    return 1;
  for (auto y : {8191u, 8192u, std::numeric_limits<unsigned>::max()}) {
    try {
      (void)atlas_height(y, 1);
      std::cerr << "Accepted atlas exceeding padded height limit\n";
      return 1;
    } catch (const std::runtime_error &) {}
  }
  try {
    (void)atlas_height(8192, 0);
    return 1;
  } catch (const std::runtime_error &) {}
  std::cout << "8192 padded rows accepted; 8193+ rejected\n";
}
