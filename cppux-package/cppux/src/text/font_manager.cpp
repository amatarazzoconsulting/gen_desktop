#include "cppux/text/font_manager.h"
#include "cppux/text/utf8.h"
#include <cstring>
#include <sstream>

namespace cppux::text {

// ---------------------------------------------------------------- option keys
static uint32_t q(double v, double step){ return uint32_t(std::lround(v/step)); }

uint64_t render_options::raster_key() const {
  // Only fields that change the *pixels* participate.
  uint64_t h = 1469598103934665603ull;
  auto mix=[&](uint64_t v){ h ^= v; h *= 1099511628211ull; };
  mix(q(font_size_px*device_scale, 0.25));
  mix(q(dpi,1)); mix(uint32_t(hint)); mix(uint32_t(aa));
  mix(q(gamma,0.05)); mix(q(contrast,0.05)); mix(q(embolden,0.125));
  mix(stem_darkening?1:0);
  return h;
}
uint64_t raster_spec::key() const {
  uint64_t h = opt.raster_key();
  auto mix=[&](uint64_t v){ h ^= v; h *= 1099511628211ull; };
  mix(glyph_id); mix(q(phase_x,0.25)); mix(q(phase_y,0.25));
  return h;
}
std::string font_request::key() const {
  std::ostringstream o;
  for (auto& f : families) o << f << ',';
  o << '|' << uint16_t(w) << '|' << uint8_t(s) << '|' << size_px << '|' << dpi << '|'
    << language << '|' << file;
  return o.str();
}

// ---------------------------------------------------------------- resolved_font
font_face* resolved_font::face_for(char32_t cp) {
  auto it = coverage_.find(cp);
  if (it != coverage_.end()) return it->second;
  font_face* pick = nullptr;
  if (primary && primary->has_codepoint(cp)) pick = primary.get();
  else for (auto& f : chain) if (f && f->has_codepoint(cp)) { pick = f.get(); break; }
  if (!pick) pick = primary ? primary.get() : (chain.empty()?nullptr:chain.front().get());
  coverage_[cp] = pick;
  return pick;
}
std::string resolved_font::description() const {
  std::ostringstream o;
  if (primary) o << primary->backend() << ':' << primary->family();
  for (auto& f : chain) if (f) o << " +" << f->backend() << ':' << f->family();
  return o.str();
}

// ---------------------------------------------------------------- manager
font_manager& font_manager::instance(){ static font_manager m; return m; }

font_manager::font_manager() { adopt_registry_backends(); }

void font_manager::adopt_registry_backends() {
  auto made = font_registry::instance().create_all();
  std::lock_guard<std::shared_mutex> lk(mtx_);
  for (auto& b : made) { enabled_[b->name()] = true; backends_.push_back(std::move(b)); }
}
void font_manager::add_backend(std::unique_ptr<font_backend> b) {
  std::lock_guard<std::shared_mutex> lk(mtx_);
  enabled_[b->name()] = true;
  backends_.insert(backends_.begin(), std::move(b));   // custom backends take precedence
  faces_.clear();
}
std::vector<std::string> font_manager::backend_names() const {
  std::shared_lock<std::shared_mutex> lk(mtx_);
  std::vector<std::string> v; for (auto& b : backends_) v.push_back(b->name()); return v;
}
void font_manager::set_backend_order(const std::vector<std::string>& order) {
  std::lock_guard<std::shared_mutex> lk(mtx_);
  std::stable_sort(backends_.begin(), backends_.end(),
    [&](const auto& a, const auto& b){
      auto ia = std::find(order.begin(),order.end(),a->name());
      auto ib = std::find(order.begin(),order.end(),b->name());
      return (ia==order.end()?size_t(9999):size_t(ia-order.begin())) <
             (ib==order.end()?size_t(9999):size_t(ib-order.begin()));
    });
  faces_.clear();
}
void font_manager::set_enabled(const std::string& n, bool on) {
  std::lock_guard<std::shared_mutex> lk(mtx_); enabled_[n]=on; faces_.clear();
}
font_backend* font_manager::find_backend(const std::string& n) {
  std::shared_lock<std::shared_mutex> lk(mtx_);
  for (auto& b : backends_) if (b->name()==n) return b.get();
  return nullptr;
}
bool font_manager::load_font_file(const std::string& path, const std::string& alias) {
  std::lock_guard<std::shared_mutex> lk(mtx_);
  for (auto& b : backends_) {
    font_request r; r.file = path; r.families = {alias};
    std::string err;
    if (b->name()=="builtin") continue; // builtin accepts anything: it cannot validate a file
    if (auto f = b->open(r,&err)) { files_[alias]=path; faces_.clear(); return true; }
  }
  return false;
}
void font_manager::add_fallback_directory(const std::string&) { /* scanned by OS backends */ }

std::shared_ptr<resolved_font> font_manager::resolve(const font_request& req) {
  const std::string k = req.key();
  { std::shared_lock<std::shared_mutex> lk(mtx_);
    auto it = faces_.find(k); if (it != faces_.end()) return it->second; }

  auto rf = std::make_shared<resolved_font>();
  rf->request = req;
  std::lock_guard<std::shared_mutex> lk(mtx_);

  auto fit = files_.find(req.families.empty()? "" : req.families.front());
  font_request effective=req;
  if (req.file.empty() && fit != files_.end()) effective.file=fit->second;

  for (auto& b : backends_) {
    auto en = enabled_.find(b->name());
    if (en != enabled_.end() && !en->second) continue;
    std::string err;
    auto fallback=effective;
    if (rf->primary && rf->primary->backend()=="native") fallback.file.clear();
    auto f = b->open(fallback, &err);
    if (!f) continue;
    if (!rf->primary) rf->primary = f;
    else rf->chain.push_back(f);            // same family, other backend → fallback
  }
  // Coverage fallbacks for scripts the primary lacks (asked lazily on first miss,
  // but seed with the common non-Latin ranges so itemisation is stable).
  static const char32_t probes[] = {0x4E2D, 0x3042, 0x0627, 0x05D0, 0x03B1, 0x2192, 0x1F600};
  for (char32_t cp : probes) {
    if (rf->primary && rf->primary->has_codepoint(cp)) continue;
    for (auto& b : backends_) {
      if (auto f = b->fallback_for(cp, req)) {
        bool dup=false; for (auto& c : rf->chain) if (c==f) dup=true;
        if (!dup) rf->chain.push_back(f);
        break;
      }
    }
  }
  faces_[k] = rf;
  return rf;
}

// ---------------------------------------------------------------- shaping
std::vector<shaped_run> font_manager::shape(std::string_view utf8,
                                            const std::shared_ptr<resolved_font>& rf,
                                            const render_options& opt) {
  std::vector<shaped_run> runs;
  auto chars = utf8_index(utf8);
  if (chars.empty() || !rf) return runs;

  // 1. itemise by resolved face + direction
  size_t i = 0;
  while (i < chars.size()) {
    font_face* face = rf->face_for(chars[i].cp);
    bool rtl = (opt.dir == direction::rtl) ||
               (opt.dir == direction::auto_ && is_rtl(chars[i].cp));
    size_t j = i + 1;
    while (j < chars.size()) {
      bool r2 = (opt.dir == direction::rtl) ||
                (opt.dir == direction::auto_ && is_rtl(chars[j].cp));
      if (rf->face_for(chars[j].cp) != face || r2 != rtl) break;
      ++j;
    }
    shaped_run run; run.face = face; run.begin = uint32_t(i); run.end = uint32_t(j); run.rtl = rtl;

    std::vector<char32_t> cps; cps.reserve(j-i);
    for (size_t k=i;k<j;++k) cps.push_back(chars[k].cp);

    bool shaped = false;
    if (face && opt.shaping && face->capabilities().complex_shaping) {
      shaped = face->shape(cps, opt, run.glyphs);
      if (shaped) for (auto& g : run.glyphs) { g.cluster += uint32_t(i); run.advance += g.advance; }
    }
    if (!shaped && face) {
      // Engine-side simple shaping: cmap → metrics → pair kerning.
      uint32_t prev_gid = 0;
      for (size_t k=0;k<cps.size();++k) {
        uint32_t gid = face->glyph_index(cps[k]);
        positioned_glyph g;
        g.glyph_id = gid; g.cluster = uint32_t(i+k);
        g.metrics  = face->measure(gid, opt);
        g.advance  = g.metrics.advance_x;
        if (opt.kerning != kerning_mode::none && prev_gid)
          g.x_offset = 0, run.glyphs.back().advance += face->kerning(prev_gid, gid, opt);
        run.advance += g.advance;
        run.glyphs.push_back(g);
        prev_gid = gid;
      }
      if (!run.glyphs.empty()) run.advance = 0;
      for (auto& g : run.glyphs) run.advance += g.advance;
    }
    if (rtl) std::reverse(run.glyphs.begin(), run.glyphs.end());
    runs.push_back(std::move(run));
    i = j;
  }
  return runs;
}

double font_manager::measure(std::string_view s, const std::shared_ptr<resolved_font>& rf,
                             const render_options& opt) {
  auto runs = shape(s, rf, opt);
  double w = 0; size_t n = 0;
  for (auto& r : runs) for (auto& g : r.glyphs) { w += g.advance + opt.letter_spacing; ++n; }
  return w;
}

// ---------------------------------------------------------------- glyph cache
std::shared_ptr<glyph_bitmap> font_manager::rasterize(font_face* face, const raster_spec& spec) {
  if (!face) return nullptr;
  const glyph_key k{face->cache_identity(), spec.key()};
  { std::shared_lock<std::shared_mutex> lk(mtx_);
    auto it = glyphs_.find(k);
    if (it != glyphs_.end()) { ++stats_.glyph_hits; return it->second; } }

  auto bmp = std::make_shared<glyph_bitmap>();
  if (!face->rasterize(spec, *bmp)) return nullptr;

  std::lock_guard<std::shared_mutex> lk(mtx_);
  ++stats_.glyph_misses;
  if (glyphs_.size() >= glyph_cap_) {           // cheap LRU eviction
    for (int i=0;i<64 && !lru_.empty();++i) { glyphs_.erase(lru_.front()); lru_.pop_front(); }
  }
  glyphs_[k] = bmp; lru_.push_back(k);
  return bmp;
}

void font_manager::clear_caches() {
  std::lock_guard<std::shared_mutex> lk(mtx_);
  glyphs_.clear(); lru_.clear(); faces_.clear(); stats_ = {};
}
font_stats font_manager::stats() const {
  std::shared_lock<std::shared_mutex> lk(mtx_);
  font_stats s = stats_;
  s.face_cache_entries = faces_.size(); s.glyph_cache_entries = glyphs_.size();
  return s;
}

} // namespace cppux::text
