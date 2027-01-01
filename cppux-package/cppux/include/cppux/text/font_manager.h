/** @file font_manager.h @brief Multiplexes N font backends behind one facade. MIT. */
#pragma once
#include "font.h"
#include <shared_mutex>
#include <list>
#include <map>

namespace cppux::text {

/// One logical font = primary face + ordered fallback chain, possibly from
/// *different* backends (e.g. DirectWrite Latin + FreeType CJK + builtin symbols).
class CPPUX_API resolved_font {
public:
  std::shared_ptr<font_face> primary;
  std::vector<std::shared_ptr<font_face>> chain;
  font_request request;

  font_face* face_for(char32_t cp);
  font_metrics metrics() const { return primary ? primary->metrics() : font_metrics{}; }
  std::string description() const;
private:
  std::unordered_map<char32_t, font_face*> coverage_;
};

struct shaped_run {
  font_face* face = nullptr;
  uint32_t begin = 0, end = 0;         ///< range of source characters
  bool rtl = false;
  std::vector<positioned_glyph> glyphs;
  double advance = 0;
};

struct font_stats {
  size_t face_cache_entries = 0, glyph_cache_entries = 0;
  uint64_t glyph_hits = 0, glyph_misses = 0, fallback_lookups = 0;
};

class CPPUX_API font_manager {
public:
  static font_manager& instance();

  // --- backend plumbing -------------------------------------------------
  void add_backend(std::unique_ptr<font_backend> b);
  void adopt_registry_backends();                       // pull from font_registry
  std::vector<std::string> backend_names() const;
  void set_backend_order(const std::vector<std::string>& order);
  void set_enabled(const std::string& name, bool on);
  font_backend* find_backend(const std::string& name);

  // --- resolution -------------------------------------------------------
  std::shared_ptr<resolved_font> resolve(const font_request&);
  void add_fallback_directory(const std::string& dir);  // load extra .ttf/.otf
  bool load_font_file(const std::string& path, const std::string& alias);

  // --- text services ----------------------------------------------------
  std::vector<shaped_run> shape(std::string_view utf8,
                                const std::shared_ptr<resolved_font>&,
                                const render_options&);
  double measure(std::string_view utf8, const std::shared_ptr<resolved_font>&,
                 const render_options&);
  std::shared_ptr<glyph_bitmap> rasterize(font_face*, const raster_spec&);

  void clear_caches();
  void set_glyph_cache_capacity(size_t n) { glyph_cap_ = n; }
  font_stats stats() const;

private:
  font_manager();
  mutable std::shared_mutex mtx_;
  std::vector<std::unique_ptr<font_backend>> backends_;
  std::unordered_map<std::string, bool> enabled_;
  std::unordered_map<std::string, std::shared_ptr<resolved_font>> faces_;
  std::unordered_map<std::string, std::string> files_; // alias -> reopen at requested size
  using glyph_key = std::pair<uint64_t,uint64_t>; // face identity + raster identity
  mutable std::map<glyph_key, std::shared_ptr<glyph_bitmap>> glyphs_;
  mutable std::list<glyph_key> lru_;
  size_t glyph_cap_ = 8192;
  mutable font_stats stats_;
};

} // namespace cppux::text
