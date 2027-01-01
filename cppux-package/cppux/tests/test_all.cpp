#include "doctest_lite.h"
#include "cppux.h"
#include <memory>
#include <cstdlib>
using namespace cppux;
using namespace cppux::text;

// ------------------------------------------------------------------ basics
TEST(value_units) {
  CHECK_NEAR((10_px).to_px(), 10.0, 1e-9);
  CHECK_NEAR(value(72,unit::pt).to_px(), 96.0, 1e-9);
  CHECK_NEAR((2_em).to_px(0,16), 32.0, 1e-9);
  CHECK_NEAR((50_pct).to_px(200), 100.0, 1e-9);
  CHECK(value("12.5em").units()==unit::em);
  CHECK_NEAR(value("12.5em").num(), 12.5, 1e-9);
  CHECK(value("auto").is_auto());
}
TEST(color_roundtrip) {
  CHECK(color::hex("#FF8000").rgb()==0xFF8000u);
  CHECK(color("red").rgb()==0xFF0000u);
  CHECK_NEAR(color::hsl(120,1,0.5).g(), 1.0, 1e-6);
  CHECK(color::white().darker(0.25).hex()=="#BFBFBF");
  CHECK_NEAR(color::black().alpha(0.3).a(), 0.3, 1e-9);
}
TEST(utf8_indexing) {
  auto v = utf8_index("Aé中😀");
  CHECK(v.size()==4);
  CHECK(v[1].len==2 && v[2].len==3 && v[3].len==4);
  CHECK(v[2].cp==0x4E2D);
  CHECK(utf8_encode(0x1F600)=="\xF0\x9F\x98\x80");
}

TEST(standard_element_builtins) {
  document d; title t("Title"); heading1 h1("One"); heading2 h2("Two"); heading3 h3("Three");
  paragraph p("Paragraph"); cppux::div dv; cppux::span sp; button b("Action"); textbox tb("Enter text");
  CHECK(d.tag()=="doc");CHECK(t.tag()=="title");CHECK(h1.tag()=="h1");CHECK(h2.tag()=="h2");
  CHECK(h3.tag()=="h3");CHECK(p.tag()=="p");CHECK(dv.tag()=="div");CHECK(sp.tag()=="span");
  CHECK(b.tag()=="button");CHECK(tb.tag()=="textbox");CHECK(tb.css().placeholder=="Enter text");
  CHECK(b.css().cursor==cursor_type::hand);CHECK(sp.css().display==display_type::inline_);
}

// ------------------------------------------------------------------ registry
TEST(registry_priority_and_availability) {
  register_all_backends();
  auto names = device_registry::instance().names();
  CHECK(!names.empty());
  auto avail = device_registry::instance().available();
  CHECK(std::find(avail.begin(),avail.end(),"headless")!=avail.end());
  auto d = device_registry::instance().create("headless");
  CHECK(d && d->name()=="headless" && d->headless());
  CHECK(device_registry::instance().create("no-such-backend")==nullptr);
  const auto registered = desktop::manager::registered_backends();
  CHECK(std::find(registered.begin(), registered.end(), "wayland") != registered.end());
  CHECK(canonical_device_backend("xserver") == "x11");
  CHECK(canonical_device_backend("x11") == "x11");
  CHECK(canonical_device_backend("wayland") == "wayland");
}
TEST(custom_backend_registration) {
  struct dummy : device_backend {
    std::string name() const override {return "test-dummy";}
    std::unique_ptr<device_window> create_window(const window_desc&) override {return nullptr;}
  };
  device_registry::instance().add({"test-dummy",500,[]{return true;},
                                   []{return std::make_unique<dummy>();},""});
  CHECK(device_registry::instance().available().front()=="test-dummy");
  device_registry::instance().add({"test-dummy",500,[]{return false;},
                                   []{return std::make_unique<dummy>();},""});
  CHECK(device_registry::instance().available().front()!="test-dummy");
}

// ------------------------------------------------------------------ font adapter
TEST(font_adapter_has_working_backend_everywhere) {
  register_all_backends();
  auto& fm = font_manager::instance();
  auto backend_names=fm.backend_names();
  CHECK(!backend_names.empty());
  CHECK(std::find(backend_names.begin(),backend_names.end(),"builtin")!=backend_names.end());
  font_request r; r.size_px=20;
  auto f = fm.resolve(r);
  CHECK(f && f->primary);
  CHECK(f->metrics().ascender > 0);
  CHECK(f->metrics().space_advance > 0);
}
TEST(font_adapter_fallback_across_backends) {
  // A mock backend that ONLY covers CJK — proves the adapter chains backends.
  struct cjk_face : font_face {
    font_metrics m;
    cjk_face(){ m.ascender=16; m.descender=-4; m.space_advance=10; m.units_per_em=1000; }
    std::string backend() const override {return "mock-cjk";}
    std::string family() const override {return "Mock CJK";}
    font_metrics metrics() const override {return m;}
    bool has_codepoint(char32_t c) const override {return is_cjk(c);}
    uint32_t glyph_index(char32_t c) const override {return uint32_t(c);}
    glyph_metrics measure(uint32_t, const render_options&) const override {
      glyph_metrics g; g.advance_x=20; g.width=18; g.height=18; g.bearing_y=16; return g; }
    bool rasterize(const raster_spec&, glyph_bitmap& o) override { o={}; return true; }
  };
  struct cjk_backend : font_backend {
    std::string name() const override {return "mock-cjk";}
    std::shared_ptr<font_face> open(const font_request&, std::string*) override {return nullptr;}
    std::shared_ptr<font_face> fallback_for(char32_t c, const font_request&) override {
      return is_cjk(c) ? std::make_shared<cjk_face>() : nullptr; }
  };
  auto& fm = font_manager::instance();
  fm.add_backend(std::make_unique<cjk_backend>());
  fm.clear_caches();
  font_request r; r.size_px=20; r.families={"__no_such_family__"};
  auto rf = fm.resolve(r);
  CHECK(rf->face_for(U'A')->backend() != "mock-cjk");
  CHECK(rf->face_for(0x4E2D)->backend() == "mock-cjk");

  auto runs = fm.shape("A中B", rf, render_options{});
  CHECK(runs.size()==3);                       // Latin / CJK / Latin itemisation
  CHECK(runs[1].face->backend()=="mock-cjk");
}
TEST(glyph_cache_reuse) {
  auto& fm = font_manager::instance();
  fm.clear_caches();
  font_request r; r.size_px=18;
  auto rf = fm.resolve(r);
  raster_spec s; s.glyph_id = rf->primary->glyph_index(U'A'); s.opt.font_size_px=18;
  auto a = fm.rasterize(rf->primary.get(), s);
  auto b = fm.rasterize(rf->primary.get(), s);
  CHECK(a && b && a.get()==b.get());
  CHECK(fm.stats().glyph_hits >= 1);
  s.phase_x = 0.5;                              // different subpixel phase → new entry
  auto c = fm.rasterize(rf->primary.get(), s);
  CHECK(c.get()!=a.get());
}

// ------------------------------------------------------------------ positioning
TEST(snapping_policies) {
  CHECK_NEAR(snap_advance(0.0, 10.4, advance_rounding::fractional,1), 10.4, 1e-9);
  CHECK_NEAR(snap_advance(0.0, 10.4, advance_rounding::integer,   1), 10.0, 1e-9);
  CHECK_NEAR(snap_advance(10.4,10.4, advance_rounding::glyph_snap,1), 21.0, 1e-9);
  // integer rounding accumulates error; fractional does not
  double pf=0, pi=0;
  for (int i=0;i<100;++i){ pf=snap_advance(pf,10.4,advance_rounding::fractional,1);
                           pi=snap_advance(pi,10.4,advance_rounding::integer,1); }
  CHECK_NEAR(pf, 1040.0, 1e-6);
  CHECK_NEAR(pi, 1000.0, 1e-6);
  CHECK_NEAR(snap_baseline(13.49, baseline_policy::pixel_snap,1), 13.0, 1e-9);
  CHECK_NEAR(snap_baseline(13.49, baseline_policy::fractional,1), 13.49, 1e-9);
  CHECK_NEAR(snap_baseline(13.49, baseline_policy::half_pixel,1), 13.5, 1e-9);
}
TEST(subpixel_phase_quantisation) {
  double whole=0;
  CHECK_NEAR(quantise_phase(10.30, subpixel_grid::quarter,&whole), 0.25, 1e-9);
  CHECK_NEAR(whole, 10.0, 1e-9);
  CHECK_NEAR(quantise_phase(10.95, subpixel_grid::quarter,&whole), 0.0, 1e-9);
  CHECK_NEAR(whole, 11.0, 1e-9);                 // phase carries into the whole pixel
  CHECK_NEAR(quantise_phase(10.7, subpixel_grid::off,&whole), 0.0, 1e-9);
  CHECK_NEAR(whole, 11.0, 1e-9);
}
TEST(letter_and_word_spacing) {
  auto& fm = font_manager::instance();
  font_request r; r.size_px=16; r.families={"__mono__"};
  auto rf = fm.resolve(r);
  render_options o; o.font_size_px=16; o.wrap=wrap_mode::none;
  layout_constraints c; c.origin={0,0,0,0};
  auto base = layout_text("AAAA", rf, o, c);
  o.letter_spacing = 3.0;
  auto spaced = layout_text("AAAA", rf, o, c);
  CHECK_NEAR(spaced.width - base.width, 12.0, 1e-6);   // 4 glyphs × 3px
}
TEST(kerning_reduces_advance) {
  auto& fm = font_manager::instance();
  fm.set_backend_order({"builtin"});            // deterministic kern table
  fm.clear_caches();
  font_request r; r.size_px=20; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=20; o.wrap=wrap_mode::none;
  layout_constraints c; c.origin={0,0,0,0};
  auto on  = layout_text("AVA", rf, o, c);
  render_options k=o; k.kerning=kerning_mode::none;
  auto off = layout_text("AVA", rf, k, c);
  CHECK(on.width < off.width);
  fm.set_backend_order({});
}
TEST(baseline_is_pixel_snapped) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=17; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=17; o.baseline=baseline_policy::pixel_snap;
  layout_constraints c; c.origin={0,0.37,500,0};
  auto L = layout_text("Hg", rf, o, c);
  CHECK_NEAR(L.first_baseline, std::round(L.first_baseline), 1e-9);
  o.baseline=baseline_policy::fractional;
  auto F = layout_text("Hg", rf, o, c);
  CHECK(std::fabs(F.first_baseline-std::round(F.first_baseline))>1e-9 ||
        std::fabs(F.first_baseline-L.first_baseline)<1e-9);
}
TEST(wrapping_and_alignment) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=16; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=16; o.wrap=wrap_mode::word;
  layout_constraints c; c.max_width=120; c.origin={0,0,120,0};
  auto L = layout_text("the quick brown fox jumps over the lazy dog", rf, o, c);
  CHECK(L.lines.size() > 1);
  for (auto& l : L.lines) CHECK(l.width <= 120.0 + 1e-6);

  o.align=text_align::center; o.wrap=wrap_mode::none;
  layout_constraints w; w.max_width=400; w.origin={0,0,400,0};
  auto C = layout_text("hi", rf, o, w);
  CHECK_NEAR(C.lines[0].x, (400.0 - C.width)*0.5, 1e-6);

  o.align=text_align::right;
  auto Rr = layout_text("hi", rf, o, w);
  CHECK_NEAR(Rr.lines[0].x, 400.0 - Rr.width, 1e-6);
}
TEST(justify_stretches_only_spaces) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=16; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=16; o.wrap=wrap_mode::word; o.align=text_align::justify;
  layout_constraints c; c.max_width=200; c.origin={0,0,200,0};
  auto L = layout_text("alpha beta gamma delta epsilon zeta eta theta", rf, o, c);
  CHECK(L.lines.size()>=2);
  CHECK(L.lines[0].justified);
  CHECK_NEAR(L.lines[0].width, 200.0, 1e-6);
  CHECK(!L.lines.back().justified);            // last line is never stretched
}
TEST(max_lines_and_ellipsis) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=16; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=16; o.max_lines=2; o.overflow=overflow_mode::ellipsis_end;
  layout_constraints c; c.max_width=90; c.origin={0,0,90,0};
  auto L = layout_text("a very long sentence that will certainly not fit in two lines", rf, o, c);
  CHECK(L.truncated);
  CHECK(L.lines.size()==2);
}
TEST(vertical_centering) {
  auto& fm=font_manager::instance();
  font_request r; r.size_px=16; auto rf=fm.resolve(r);
  render_options o; o.font_size_px=16; o.valign=vertical_align::middle;
  layout_constraints c; c.max_width=300; c.max_height=100; c.origin={0,0,300,100};
  auto L = layout_text("X", rf, o, c);
  CHECK(L.first_baseline > 40.0);
}

// ------------------------------------------------------------------ DOM
TEST(dom_ownership_no_double_free) {
  auto root = make<document>();
  auto& b = create<button>("one");             // arena-owned reference
  root->add(b);                                // adopts
  root->add(b);                                // second add is a safe no-op
  CHECK(root->children().size()==1);
  root->add(make<button>("two"));
  CHECK(root->children().size()==2);
  CHECK(root->children()[0]->parent()==root.get());
  root->children()[0]->detach();
  CHECK(root->children().size()==1);
}
TEST(dom_attributes_apply_to_style) {
  auto d = make<cppux::div>();
  d->attr(bg(color::red()), padding(12_px), width(50_pct), font_size(2_em));
  CHECK(d->css().bg.rgb()==0xFF0000u);
  CHECK_NEAR(d->css().padding.to_px(), 12.0, 1e-9);
  CHECK_NEAR(d->css().width.to_px(400), 200.0, 1e-9);
  CHECK(d->get<cppux::padding>() != nullptr);
  CHECK(d->get<cppux::margin>() == nullptr);
}
TEST(dom_serialization_is_not_empty) {
  auto root = make<document>();
  root->attr(bg(color::white()), padding(8_px));
  root->add(create<paragraph>("hello <world> & friends"));
  auto s = root->serialize();
  CHECK(s.find("<doc")==0);
  CHECK(s.find("padding:8")!=std::string::npos);
  CHECK(s.find("&lt;world&gt;")!=std::string::npos);
  CHECK(s.find("</doc>")!=std::string::npos);
}
TEST(event_bubbling) {
  auto root = make<document>();
  auto child = make<button>("x");
  auto* c = child.get();
  int root_hits=0, child_hits=0;
  root->on_click([&](const serialized_event&){ ++root_hits; });
  c->on_click([&](const serialized_event&){ ++child_hits; });
  root->add(std::move(child));
  serialized_event e; e.type=event_type::click;
  c->dispatch(e);
  CHECK(child_hits==1 && root_hits==0);        // handled at child, stops
  auto other = make<cppux::div>();
  auto* o = other.get(); root->add(std::move(other));
  o->dispatch(e);
  CHECK(root_hits==1);                         // bubbled to root
}
TEST(headless_end_to_end_render) {
  register_all_backends();
  auto dev = device_registry::instance().create("headless");
  window_desc d; d.width=200; d.height=80;
  auto win = dev->create_window(d);
  CHECK(win && win->get_surface());
  painter p(win->get_surface());
  win->get_surface()->fill(color::white());
  auto root = make<document>();
  root->attr(bg(color::white()), padding(8_px));
  root->add(create<heading3>("Rendered"));
  root->layout({0,0,200,80}, p);
  root->paint(p);
  win->present();
  // something non-white must have been drawn
  auto* s = win->get_surface();
  bool ink=false;
  for (int y=0;y<s->height() && !ink;++y)
    for (int x=0;x<s->width();++x) {
      const uint8_t* px=s->pixels()+size_t(y)*s->stride()+size_t(x)*4;
      if (px[0]<200||px[1]<200||px[2]<200){ ink=true; break; }
    }
  CHECK(ink);
}


// ------------------------------------------------------------------ vector canvas
TEST(rgba_surface_channel_order_and_alpha_blending) {
  struct rgba_surface final : cppux::surface {
    std::vector<uint8_t> data = std::vector<uint8_t>(4, 0);
    int width() const override { return 1; }
    int height() const override { return 1; }
    int stride() const override { return 4; }
    uint8_t* pixels() override { return data.data(); }
    cppux::pixel_format format() const override { return cppux::pixel_format::rgba8888; }
  } s;
  s.fill(cppux::color::blue());
  CHECK(s.data[0] == 0 && s.data[1] == 0 && s.data[2] == 255 && s.data[3] == 255);
  cppux::canvas::context c(1,1);
  c.fill_rect({0,0,1,1},cppux::canvas::brush::solid({1,0,0,0.5}));
  c.render(s);
  CHECK(s.data[0] >= 126 && s.data[0] <= 129);
  CHECK(s.data[1] == 0);
  CHECK(s.data[2] >= 126 && s.data[2] <= 129);
  CHECK(s.data[3] == 255);
}

TEST(a8_surface_fill_is_byte_safe) {
  struct a8_surface final : cppux::surface {
    uint8_t data[2]={0,0};
    int width() const override { return 2; }
    int height() const override { return 1; }
    int stride() const override { return 2; }
    uint8_t* pixels() override { return data; }
    cppux::pixel_format format() const override { return cppux::pixel_format::a8; }
  } s;
  s.fill(cppux::color::white());
  CHECK(s.data[0]==255 && s.data[1]==255);
  cppux::canvas::context c(2,1);
  c.fill_rect({0,0,2,1},cppux::canvas::brush::solid(cppux::color::red()));
  c.render(s); // A8 is intentionally not a vector-color render target.
  CHECK(s.data[0]==255 && s.data[1]==255);
}

TEST(vector_arc_handles_full_and_extreme_sweeps) {
  using namespace cppux::canvas;
  path full; full.arc(0,0,10,0,6.283185307179586);
  CHECK(full.nodes().size() > 10);
  path extreme; extreme.arc(0,0,10,1e308,-1e308);
  CHECK(extreme.nodes().size() > 10);
  CHECK(extreme.nodes().size() <= 4097);
}

TEST(vector_path_geometry_and_brushes) {
  using namespace cppux::canvas;
  path p; p.move_to(2,2).line_to(20,2).quad_to(24,10,20,18)
      .cubic_to(16,22,8,22,4,18).arc(10,10,4,0,1.0).close();
  CHECK(!p.empty()); CHECK(p.key()!=0); CHECK(p.bounds().w>0 && p.bounds().h>0);
  path e; e.ellipse(10,10,5,3,0.2); CHECK(e.bounds().w>9 && e.bounds().h>5);
  path rr; rr.rounded_rect({1,1,30,20},4); CHECK(rr.bounds().w==30);
  path both; both.add_path(p).add_path(e); CHECK(both.bounds().w>=p.bounds().w);
  auto s=brush::solid(color::red()); CHECK(s.sample({0,0}).rgb()==0xFF0000u);
  auto l=brush::linear({0,0},{10,0},{{0,color::black()},{1,color::white()}});
  CHECK(l.sample({0,0}).r()<l.sample({10,0}).r());
  auto r=brush::radial({0,0},0,{0,0},10,{{0,color::black()},{1,color::white()}});
  CHECK(r.sample({0,0}).r()<r.sample({10,0}).r());
  auto c=brush::conic({0,0},0,{{0,color::red()},{1,color::blue()}});
  CHECK(c.sample({1,0}).r()>c.sample({-1,0}).r());
  auto wrapped=brush::conic({0,0},-3.141592653589793,{{1,color::blue()},{0,color::red()}});
  CHECK(wrapped.sample({-1,0}).r()>0.9);
  auto two_center=brush::radial({0,0},0,{5,0},2,{{0,color::black()},{1,color::white()}});
  CHECK(two_center.sample({5,0}).r()>two_center.sample({0,0}).r());
  auto img=std::make_shared<image_data>();img->width=img->height=1;img->stride=4;img->format=pixel_format::bgra8888;img->pixels={0,0,255,255};
  auto pat=brush::pattern(img,true);CHECK(pat.sample({0,0}).r()>0.9);
}
TEST(vector_context_renders_native_cpu_surface) {
  using namespace cppux::canvas;
  register_all_backends();auto dev=device_registry::instance().create("headless");window_desc wd;wd.width=64;wd.height=64;auto win=dev->create_window(wd);auto* s=win->get_surface();s->fill(color::black());
  context c(64,64);path circle;circle.ellipse(20,20,10,10);c.fill(circle,brush::linear({10,10},{30,10},{{0,color::red()},{1,color::blue()}}));
  path ln;ln.move_to(2,40).line_to(50,40);stroke_style ss;ss.width=3;c.stroke(ln,brush::solid(color::white()),ss);
  c.save();c.translate(20,0);c.fill_rect({0,45,8,8},brush::solid(color::green()));c.restore();
  c.set_opacity(.5);c.fill_rect({40,2,10,10},brush::solid(color::white()));c.set_opacity(1);
  c.set_blend(blend::add);c.fill_rect({2,2,4,4},brush::solid(color::blue()));c.set_blend(blend::normal);
  c.set_shadow({1,1,2,color::black()});c.clear_shadow();
  c.clip(path{}.move_to(0,0).line_to(64,0).line_to(64,64).line_to(0,64).close());
  auto im=std::make_shared<image_data>();im->width=im->height=1;im->stride=4;im->pixels={255,255,0,255};c.draw_image(im,{52,2,8,8});c.draw_icon(im,{52,12,8,8},color::white());
  text_style ts;ts.size=8;c.draw_text("V",{2,55},ts,brush::solid(color::white()));
  int count=0;c.static_layer("cached",[&](context& q){++count;q.fill_rect({55,40,5,5},brush::solid(color::red()));});c.static_layer("cached",[&](context&){++count;});CHECK(count==1);
  c.push_layer({0,0,64,64},.8);c.fill_rect({45,45,8,8},brush::solid(color::yellow()));c.pop_layer();
  path hit;hit.move_to(1,1).line_to(15,1).line_to(15,15).line_to(1,15).close();c.hit_region("hot",hit);CHECK(c.hit_test({5,5})=="hot");CHECK(c.hit_test({30,30}).empty());
  c.invalidate();c.invalidate({0,0,20,20});c.render(*s);
  auto pixel=[&](int x,int y){return s->pixels()+size_t(y)*s->stride()+size_t(x)*4;};
  CHECK(pixel(20,20)[2]>0 || pixel(20,20)[0]>0);CHECK(pixel(4,40)[0]>0);CHECK(pixel(22,47)[1]>0);
  c.clear({0,0,4,4});c.render(*s);
}
TEST(canvas_element_respects_dom_bounds) {
  register_all_backends();auto dev=device_registry::instance().create("headless");window_desc wd;wd.width=32;wd.height=32;auto win=dev->create_window(wd);auto* s=win->get_surface();s->fill(color::black());
  canvas_element ce("bounded");ce.attr(width(10_px),height(10_px));ce.on_paint([](canvas::context& c){c.fill_rect({0,0,20,20},canvas::brush::solid(color::red()));});
  painter p(s);ce.layout({5,5,10,10},p);ce.paint(p);
  auto px=[&](int x,int y){return s->pixels()+size_t(y)*s->stride()+size_t(x)*4;};
  CHECK(px(6,6)[2]>200);CHECK(px(16,6)[0]==0&&px(16,6)[1]==0&&px(16,6)[2]==0);
  CHECK(px(2,2)[0]==0&&px(2,2)[1]==0&&px(2,2)[2]==0);
}

TEST(canvas_element_callback_and_pointer) {
  using namespace cppux;
  canvas_element ce("test-canvas");int paints=0,pointers=0;std::string hit;ce.on_paint([&](canvas::context& c){++paints;c.fill_rect({0,0,8,8},canvas::brush::solid(color::red()));c.hit_region("native-hotspot",canvas::path{}.move_to(0,0).line_to(8,0).line_to(8,8).line_to(0,8).close());});ce.on_pointer([&](const canvas::pointer_event& e){if(e.kind=="down")++pointers;hit=e.hit;});
  register_all_backends();auto dev=device_registry::instance().create("headless");window_desc wd;wd.width=20;wd.height=20;auto win=dev->create_window(wd);painter p(win->get_surface());ce.paint(p);CHECK(paints==1);
  serialized_event e;e.type=event_type::mouse_down;e.button=1;e.mouse_x=4;e.mouse_y=4;ce.dispatch(e);CHECK(pointers==1);CHECK(hit=="native-hotspot");ce.request_frame();ce.set_frame_interval(16);CHECK(ce.frame_interval()==16);
}


TEST(vector_clip_transform_dash_and_shadow) {
  using namespace cppux::canvas;
  register_all_backends();auto dev=device_registry::instance().create("headless");window_desc wd;wd.width=48;wd.height=48;auto win=dev->create_window(wd);auto* s=win->get_surface();s->fill(color::white());
  context c(48,48);path clip;clip.ellipse(12,12,7,7);c.clip(clip);c.fill_rect({0,0,24,24},brush::solid(color::red()));c.render(*s);
  auto px=[&](int x,int y){return s->pixels()+size_t(y)*s->stride()+size_t(x)*4;};
  CHECK(px(12,12)[2]>200);CHECK(px(1,1)[2]>200); // untouched white remains white
  CHECK(px(12,12)[0]<30);CHECK(px(22,22)[0]>200); // outside clip remains white
  s->fill(color::white());context t(48,48);t.translate(10,5);path box;box.move_to(0,0).line_to(8,0).line_to(8,8).line_to(0,8).close();t.fill(box,brush::solid(color::blue()));
  stroke_style dash;dash.width=2;dash.dash={2,2};path line;line.move_to(0,20).line_to(30,20);t.stroke(line,brush::solid(color::black()),dash);
  t.set_shadow({2,2,2,color::black()});t.fill_rect({20,0,6,6},brush::solid(color::red()));t.clear_shadow();t.render(*s);
  CHECK(px(12,5)[0]>200); // transformed blue path
  CHECK(px(34,12)[0]<200 || px(34,12)[1]<200 || px(34,12)[2]<200); // shadow or red body
  path hit;hit.move_to(0,0).line_to(5,0).line_to(5,5).line_to(0,5).close();t.hit_region("moved",hit);CHECK(t.hit_test({11,6})=="moved");
}


TEST(vector_clear_damage_and_rotated_clip) {
  using namespace cppux::canvas;
  register_all_backends();auto dev=device_registry::instance().create("headless");
  window_desc wd;wd.width=40;wd.height=40;auto win=dev->create_window(wd);auto* s=win->get_surface();
  s->fill(color::white());context clear_ctx(40,40);clear_ctx.clear({3,4,5,6});clear_ctx.render(*s);
  auto px=[&](int x,int y){return s->pixels()+size_t(y)*s->stride()+size_t(x)*4;};
  CHECK(px(4,5)[3]==0);CHECK(px(12,12)[3]==255); // clear is confined to its requested rectangle

  s->fill(color::black());context partial(40,40);partial.fill_rect({0,0,40,40},brush::solid(color::red()));
  partial.invalidate({0,0,5,5});partial.render(*s);
  CHECK(px(2,2)[2]>200);CHECK(px(20,20)[0]==0&&px(20,20)[1]==0&&px(20,20)[2]==0);

  s->fill(color::white());context rotated(40,40);rotated.translate(20,0);rotated.rotate(0.7853981633974483);
  path clip;clip.move_to(0,0).line_to(10,0).line_to(10,10).line_to(0,10).close();
  rotated.clip(clip);rotated.fill_rect({-10,-10,30,30},brush::solid(color::red()));rotated.render(*s);
  CHECK(px(15,5)[2]>200); // transformed clip includes the rotated lower-left corner
  CHECK(px(10,15)[0]>200&&px(10,15)[1]>200&&px(10,15)[2]>200); // outside remains white
}

// ---------------------------------------------------------------- text options
TEST(ellipsis_modes_place_marker) {
  auto& fm = font_manager::instance();
  font_request r; r.size_px = 16; r.families = {"__mono__"};
  auto rf = fm.resolve(r);
  const uint32_t ell_gid = uint32_t(U'\u2026') + 1;
  render_options o; o.font_size_px = 16; o.wrap = wrap_mode::word; o.max_lines = 1;
  layout_constraints c; c.max_width = 80; c.origin = {0,0,80,0};
  const std::string text = "the quick brown fox jumps over the lazy dog";

  o.overflow = overflow_mode::ellipsis_end;
  auto E = layout_text(text, rf, o, c);
  CHECK(E.truncated);
  CHECK(!E.glyphs.empty() && E.glyphs.back().glyph_id == ell_gid);

  o.overflow = overflow_mode::ellipsis_start;
  auto S = layout_text(text, rf, o, c);
  CHECK(S.truncated);
  CHECK(!S.glyphs.empty() && S.glyphs.front().glyph_id == ell_gid);

  o.overflow = overflow_mode::ellipsis_middle;
  auto M = layout_text(text, rf, o, c);
  CHECK(M.truncated);
  bool interior = false;
  for (size_t i = 1; i + 1 < M.glyphs.size(); ++i)
    if (M.glyphs[i].glyph_id == ell_gid) interior = true;
  CHECK(interior);
}

TEST(hanging_punctuation_excludes_trailing_marks) {
  auto& fm = font_manager::instance();
  font_request r; r.size_px = 16; r.families = {"__mono__"};
  auto rf = fm.resolve(r);
  render_options o; o.font_size_px = 16; o.wrap = wrap_mode::none;
  layout_constraints c; c.origin = {0,0,0,0};
  auto plain = layout_text("hello!", rf, o, c);
  o.hanging_punctuation = true;
  auto hang = layout_text("hello!", rf, o, c);
  CHECK(hang.width < plain.width);
  CHECK_NEAR(plain.width - hang.width, 16*0.60, 1e-6);   // the '!' advance
}

// ---------------------------------------------------------------- font raster
TEST(builtin_rasterizer_honours_render_options) {
  auto& fm = font_manager::instance();
  font_request r; r.size_px = 16; r.families = {"__mono__"};
  auto rf = fm.resolve(r);
  auto* face = rf->primary.get();
  CHECK(face != nullptr);
  raster_spec spec; spec.glyph_id = face->glyph_index(U'A');

  spec.opt.aa = antialias::none;
  glyph_bitmap none;
  CHECK(face->rasterize(spec, none));
  CHECK(none.fmt == glyph_format::a8 && !none.empty());
  bool binary = true;
  for (auto v : none.pixels) if (v != 0 && v != 255) binary = false;
  CHECK(binary);

  spec.opt.aa = antialias::gray;
  glyph_bitmap gray;
  CHECK(face->rasterize(spec, gray));
  bool soft = false;
  for (auto v : gray.pixels) if (v != 0 && v != 255) soft = true;
  CHECK(soft);

  auto solids = [](const glyph_bitmap& b) {
    int n = 0; for (auto v : b.pixels) if (v >= 100) ++n; return n; };
  spec.opt.embolden = 3.0;
  glyph_bitmap bold;
  CHECK(face->rasterize(spec, bold));
  CHECK(solids(bold) > solids(gray));

  spec.opt.embolden = 0.0;
  spec.opt.aa = antialias::lcd_rgb;
  glyph_bitmap lcd;
  CHECK(face->rasterize(spec, lcd));
  CHECK(lcd.fmt == glyph_format::lcd_rgb && lcd.pitch == lcd.width*3);
  bool coloured = false;
  for (size_t i = 0; i + 2 < lcd.pixels.size(); i += 3)
    if (lcd.pixels[i] != lcd.pixels[i+1] || lcd.pixels[i+1] != lcd.pixels[i+2]) coloured = true;
  CHECK(coloured);
}

// ---------------------------------------------------------------- ui controls
TEST(control_elements_defaults_and_state) {
  label lab("Name"); CHECK(lab.tag()=="label" && lab.text()=="Name");
  link a("Docs"); a.url("https://example.com");
  CHECK(a.tag()=="a" && a.url()=="https://example.com" && a.css().cursor==cursor_type::hand);
  textarea ta("hint"); CHECK(ta.tag()=="textarea" && ta.css().placeholder=="hint");
  list ul; list_item li("one");
  CHECK(ul.tag()=="ul" && li.tag()=="li" && li.text()=="one");
  separator hr; CHECK(hr.tag()=="hr");
  checkbox cb; CHECK(cb.tag()=="checkbox" && !cb.checked()); cb.checked(true); CHECK(cb.checked());
  radio rb; CHECK(rb.tag()=="radio" && !rb.checked()); rb.checked(true); CHECK(rb.checked());
  toggle tg; CHECK(tg.tag()=="toggle" && !tg.checked()); tg.checked(true); CHECK(tg.checked());
  slider sl; CHECK(sl.tag()=="slider"); sl.value(1.5); CHECK_NEAR(sl.value(), 1.0, 1e-9);
  sl.value(-2); CHECK_NEAR(sl.value(), 0.0, 1e-9);
  progress pr; pr.value(0.25); CHECK(pr.tag()=="progress"); CHECK_NEAR(pr.value(), 0.25, 1e-9);
}

TEST(control_elements_toggle_on_click) {
  serialized_event click; click.type = event_type::click;

  checkbox cb; cb.checked(true);
  CHECK(cb.dispatch(click)); CHECK(!cb.checked());
  cb.dispatch(click); CHECK(cb.checked());
  cb.disabled(true); cb.dispatch(click); CHECK(cb.checked());   // disabled ignores clicks

  toggle tg; tg.checked(false);
  tg.dispatch(click); CHECK(tg.checked());

  auto root = make<cppux::div>();
  auto& r1 = create<radio>(); r1.checked(true);  root->add(r1);
  auto& r2 = create<radio>();                    root->add(r2);
  CHECK(r1.checked() && !r2.checked());
  r2.dispatch(click);
  CHECK(r2.checked() && !r1.checked());          // radio group is exclusive
}

TEST(control_elements_paint_accent) {
  register_all_backends();
  auto dev = device_registry::instance().create("headless");
  window_desc d; d.width = 240; d.height = 160;
  auto win = dev->create_window(d);
  CHECK(win && win->get_surface());
  painter p(win->get_surface());
  win->get_surface()->fill(color::white());

  auto root = make<cppux::div>();
  root->attr(padding(4_px));
  auto& pr = create<progress>();  pr.value(0.5);   root->add(pr);
  auto& sl = create<slider>();    sl.value(0.75);  root->add(sl);
  auto& tg = create<toggle>();    tg.checked(true);root->add(tg);
  auto& cb = create<checkbox>();  cb.checked(true);root->add(cb);
  root->add(create<spinner>());
  root->add(create<dialog>("Hi"));
  auto& tbs = create<tabs>(); root->add(tbs);
  auto& tb1 = create<tab>("a"); tbs.add(tb1);
  auto& tb2 = create<tab>("b"); tb2.selected(true); tbs.add(tb2);
  root->layout({0,0,240,160}, p);
  serialized_event se; se.type = event_type::click;
  se.mouse_x = sl.box().x + sl.box().w*0.5;
  sl.dispatch(se);
  CHECK_NEAR(sl.value(), 0.5, 0.05);             // click sets the slider position
  root->paint(p);

  auto* s = win->get_surface();
  bool blue = false;
  for (int y=0;y<s->height() && !blue;++y)
    for (int x=0;x<s->width();++x) {
      const uint8_t* px = s->pixels()+size_t(y)*s->stride()+size_t(x)*4;
      if (px[0] > 150 && px[2] < 120) { blue = true; break; }   // BGR: accent blue
    }
  CHECK(blue);
}

TEST(character_wrap_breaks_inside_words) {
  auto& fm = font_manager::instance();
  font_request r; r.size_px = 16; r.families = {"__mono__"};
  auto rf = fm.resolve(r);
  render_options o; o.font_size_px = 16; o.wrap = wrap_mode::character;
  layout_constraints c; c.max_width = 68; c.origin = {0,0,68,0};
  auto L = layout_text("hello world", rf, o, c);
  CHECK(L.lines.size() > 1);
  for (auto& l : L.lines) CHECK(l.width <= 68.0 + 1e-6);

  o.wrap = wrap_mode::word;            // word wrap breaks at the space instead
  auto Wl = layout_text("hello world", rf, o, c);
  CHECK(Wl.lines.size() > 1);
  CHECK(L.lines[0].width > Wl.lines[0].width);
}

// ---------------------------------------------------------------- new elements
TEST(remaining_elements_defaults) {
  image im("logo"); CHECK(im.tag()=="img" && im.text()=="logo");
  icon ic("i"); CHECK(ic.tag()=="icon" && ic.text()=="i");
  badge bd("3"); CHECK(bd.tag()=="badge" && bd.css().fg.rgb()==0xFFFFFFu);
  card cd; CHECK(cd.tag()=="card" && cd.css().radius.num()>0);
  tooltip tp("tip"); CHECK(tp.tag()=="tooltip" && tp.text()=="tip");
  dialog dl("hi"); CHECK(dl.tag()=="dialog" && dl.text()=="hi");
  spinner sp; CHECK(sp.tag()=="spinner");
  table tb; table_row tr; table_cell tc("x");
  CHECK(tb.tag()=="table" && tr.tag()=="tr" && tc.tag()=="td" && tc.text()=="x");
  menu mn; menu_item mi("open"); CHECK(mn.tag()=="menu" && mi.tag()=="menuitem" && mi.focusable());
  tabs ts; tab t1("one"); CHECK(ts.tag()=="tabs" && t1.tag()=="tab" && t1.focusable());
  t1.selected(true); CHECK(t1.selected() && t1.css().font_weight==600);
  t1.selected(false); CHECK(!t1.selected() && t1.css().font_weight==400);

  dropdown se({"alpha","beta","gamma"});
  CHECK(se.tag()=="select" && se.focusable());
  CHECK(se.selected()==0 && se.value()=="alpha");
  se.select_index(2); CHECK(se.value()=="gamma");
  se.select_index(99); CHECK(se.selected()==2);          // clamped
  se.select_index(-5); CHECK(se.selected()==0);
}

// ---------------------------------------------------------------- focus model
TEST(keyboard_focus_traversal_and_input) {
  auto root = make<cppux::div>();
  auto& t1  = create<textbox>("hint");  root->add(t1);
  auto& cb  = create<checkbox>();       root->add(cb);
  auto& sl  = create<slider>();         root->add(sl);
  auto& se  = create<dropdown>(std::vector<std::string>{"a","b","c"}); root->add(se);
  auto& btn = create<button>("Go");     root->add(btn);
  CHECK(t1.focusable() && cb.focusable() && sl.focusable() && se.focusable() && btn.focusable());

  serialized_event tab; tab.type = event_type::key_down; tab.key_code = uint16_t(key::tab);
  CHECK(root->dispatch_key(tab)); CHECK(t1.focused());
  CHECK(root->dispatch_key(tab)); CHECK(cb.focused() && !t1.focused());
  tab.shift = true;
  CHECK(root->dispatch_key(tab)); CHECK(t1.focused());

  // Space/Enter activate a button-like control.
  cb.focus_self();
  serialized_event space; space.type = event_type::key_down; space.key_code = uint16_t(key::space);
  CHECK(root->dispatch_key(space)); CHECK(cb.checked());

  // Arrows adjust a slider; Home/End jump to the bounds.
  sl.focus_self(); sl.value(0.5);
  serialized_event right; right.type = event_type::key_down; right.key_code = uint16_t(key::right);
  CHECK(root->dispatch_key(right));
  CHECK_NEAR(sl.value(), 0.55, 1e-9);
  serialized_event home; home.type = event_type::key_down; home.key_code = uint16_t(key::home);
  CHECK(root->dispatch_key(home)); CHECK_NEAR(sl.value(), 0.0, 1e-9);

  // Up/Down change the select selection.
  se.focus_self();
  serialized_event down; down.type = event_type::key_down; down.key_code = uint16_t(key::down);
  CHECK(root->dispatch_key(down)); CHECK(se.value()=="b");

  // Typing, cursor movement and deletion in a text field.
  t1.focus_self(); t1.value("");
  serialized_event ch; ch.type = event_type::key_down;
  ch.character = U'h'; CHECK(root->dispatch_key(ch));
  ch.character = U'i'; CHECK(root->dispatch_key(ch));
  CHECK(t1.text()=="hi");
  serialized_event bs; bs.type = event_type::key_down; bs.key_code = uint16_t(key::backspace);
  CHECK(root->dispatch_key(bs)); CHECK(t1.text()=="h");
  serialized_event lf; lf.type = event_type::key_down; lf.key_code = uint16_t(key::left);
  CHECK(root->dispatch_key(lf));
  ch.character = U'X'; CHECK(root->dispatch_key(ch)); CHECK(t1.text()=="Xh");

  // A click focuses a focusable control.
  cb.focus(true);
  serialized_event click; click.type = event_type::click;
  t1.dispatch(click); CHECK(t1.focused() && !cb.focused());
}

TEST(keyboard_focus_events_and_disabled_skip) {
  auto root = make<cppux::div>();
  auto& a = create<textbox>(); root->add(a);
  auto& b = create<textbox>(); root->add(b);
  auto& c = create<button>("c"); root->add(c);

  int focus_events = 0, blur_events = 0;
  a.on(event_type::focus, [&](const serialized_event&){ ++focus_events; });
  a.on(event_type::blur,  [&](const serialized_event&){ ++blur_events; });
  a.focus_self(); CHECK(focus_events==1 && blur_events==0);
  b.focus_self(); CHECK(blur_events==1);
  a.focus_self(); CHECK(focus_events==2);

  c.disabled(true);
  serialized_event tab; tab.type = event_type::key_down; tab.key_code = uint16_t(key::tab);
  a.focus_self();
  CHECK(root->dispatch_key(tab)); CHECK(b.focused());     // skips the disabled button
  CHECK(root->dispatch_key(tab)); CHECK(a.focused());     // wraps back to the first
}

TEST(menu_and_tabs_keyboard_navigation) {
  auto root = make<cppux::div>();
  auto& mn = create<menu>(); root->add(mn);
  auto& m1 = create<menu_item>("one"); mn.add(m1);
  auto& m2 = create<menu_item>("two"); mn.add(m2);
  auto& m3 = create<menu_item>("three"); mn.add(m3);
  serialized_event down; down.type = event_type::key_down; down.key_code = uint16_t(key::down);
  serialized_event up;   up.type   = event_type::key_down; up.key_code   = uint16_t(key::up);
  m1.focus_self();
  CHECK(root->dispatch_key(down)); CHECK(m2.focused());
  CHECK(root->dispatch_key(up));   CHECK(m1.focused());
  CHECK(root->dispatch_key(up));   CHECK(m3.focused());   // wraps

  auto& ts = create<tabs>(); root->add(ts);
  auto& t1 = create<tab>("a"); ts.add(t1);
  auto& t2 = create<tab>("b"); ts.add(t2);
  t1.selected(true); t1.focus_self();
  serialized_event right; right.type = event_type::key_down; right.key_code = uint16_t(key::right);
  CHECK(root->dispatch_key(right));
  CHECK(t2.focused() && t2.selected() && !t1.selected());
}


// ---------------------------------------------------------------- desktop host
TEST(desktop_host_window_lifecycle_and_taskbar) {
  desktop::manager dm;
  CHECK(dm.init(800, 600, "headless"));
  int paints = 0;
  desktop::window_desc d; d.title = "Editor"; d.bounds = {40, 30, 360, 260};
  d.paint = [&](canvas::context& c, const rect& r) {
    ++paints; c.fill_rect(r, canvas::brush::solid(color::white()));
  };
  const auto id = dm.create_window(std::move(d));
  CHECK(id != 0); CHECK(dm.contains(id)); CHECK(dm.window_count() == 1);
  CHECK(dm.focused_window() == id);
  dm.render_once(); CHECK(paints == 1);
  CHECK(dm.minimize_window(id)); CHECK(dm.minimized(id));
  serialized_event click_task; click_task.type=event_type::mouse_down;
  click_task.button=uint8_t(mouse_button::left); click_task.mouse_x=100; click_task.mouse_y=570;
  CHECK(dm.dispatch(click_task)); CHECK(!dm.minimized(id)); CHECK(dm.focused_window()==id);
  CHECK(dm.close_window(id)); CHECK(!dm.contains(id)); CHECK(dm.window_count()==0);
}

TEST(desktop_host_show_hide_and_restore_visibility) {
  desktop::manager dm; CHECK(dm.init(640, 480, "headless"));
  desktop::window_desc d; d.title = "visibility"; d.bounds = {40, 40, 320, 220};
  const auto id = dm.create_window(std::move(d));
  CHECK(id != 0); CHECK(dm.contains(id));
  CHECK(dm.show_window(id, false)); CHECK(!dm.focused_window());
  CHECK(dm.show_window(id, true)); CHECK(dm.focused_window() == id);
  CHECK(dm.minimize_window(id)); CHECK(dm.minimized(id));
  CHECK(dm.restore_window(id)); CHECK(!dm.minimized(id));
  CHECK(dm.close_window(id)); CHECK(!dm.contains(id));
}

TEST(desktop_host_backend_api_and_explicit_selection) {
  CHECK(std::string(desktop::backend_name(desktop::backend_kind::wayland)) == "wayland");
  CHECK(std::string(desktop::backend_name(desktop::backend_kind::xserver)) == "xserver");
  desktop::manager dm;
  // Explicit unavailable display backends must fail, not silently select headless.
  const auto available = desktop::manager::available_backends();
  if (std::getenv("CPPUX_REQUIRE_WAYLAND"))
    CHECK(std::find(available.begin(), available.end(), "wayland") != available.end());
  if (std::getenv("CPPUX_REQUIRE_XSERVER"))
    CHECK(std::find(available.begin(), available.end(), "x11") != available.end());
  if (std::find(available.begin(), available.end(), "wayland") == available.end()) {
    CHECK(!dm.init(320, 240, desktop::backend_kind::wayland));
  } else {
    CHECK(dm.init(320, 240, desktop::backend_kind::wayland));
    CHECK(dm.selected_backend() == "wayland");
    int paints = 0;
    desktop::window_desc app; app.title = "Wayland integration";
    app.paint = [&](canvas::context& c, const rect& r) {
      ++paints; c.fill_rect(r, canvas::brush::solid(color::white()));
    };
    CHECK(dm.create_window(std::move(app)) != 0);
    dm.render_once(); CHECK(paints == 1);
    CHECK(dm.pump_once());
    dm.stop();
  }
  if (std::find(available.begin(), available.end(), "x11") == available.end()) {
    CHECK(!dm.init(320, 240, desktop::backend_kind::xserver));
  } else {
    CHECK(dm.init(320, 240, desktop::backend_kind::xserver));
    CHECK(dm.selected_backend() == "x11");
    int paints = 0;
    desktop::window_desc app; app.title = "X-server integration";
    app.paint = [&](canvas::context& c, const rect& r) {
      ++paints; c.fill_rect(r, canvas::brush::solid(color::white()));
    };
    CHECK(dm.create_window(std::move(app)) != 0);
    dm.render_once(); CHECK(paints == 1);
    CHECK(dm.pump_once());
    dm.stop();
  }
  CHECK(dm.init(320, 240, desktop::backend_kind::automatic));
  if (std::find(available.begin(), available.end(), "wayland") != available.end())
    CHECK(dm.selected_backend() == "wayland");
  else if (std::find(available.begin(), available.end(), "x11") != available.end())
    CHECK(dm.selected_backend() == "x11");
  else
    CHECK(dm.selected_backend() == "headless");

  CHECK(dm.init(320, 240, desktop::backend_kind::headless));
  CHECK(dm.selected_backend() == "headless");
}

TEST(desktop_host_titlebar_actions_and_restore_bounds) {
  desktop::manager dm; CHECK(dm.init(900, 640, "headless"));
  desktop::window_desc d; d.title="Properties"; d.bounds={70,50,420,300};
  const auto id=dm.create_window(std::move(d));
  const rect original=dm.bounds(id);
  auto press_click=[&](double x,double y) {
    serialized_event e; e.type=event_type::mouse_down; e.button=uint8_t(mouse_button::left); e.mouse_x=x; e.mouse_y=y; dm.dispatch(e);
    e.type=event_type::mouse_up; dm.dispatch(e);
    e.type=event_type::click; dm.dispatch(e);
  };
  press_click(original.right()-43, original.y+16);
  CHECK(dm.maximized(id)); CHECK(dm.bounds(id).x==0); CHECK(dm.bounds(id).y==0);
  const rect maxb=dm.bounds(id);
  press_click(maxb.right()-43, maxb.y+16);
  CHECK(!dm.maximized(id));
  CHECK_NEAR(dm.bounds(id).x, original.x, 1e-9);
  CHECK_NEAR(dm.bounds(id).y, original.y, 1e-9);
  press_click(original.right()-19, original.y+16);
  CHECK(!dm.contains(id));
}

TEST(desktop_host_drag_resize_and_focus_z_order) {
  desktop::manager dm; CHECK(dm.init(1000, 700, "headless"));
  desktop::window_desc a; a.title="A"; a.bounds={40,40,360,260};
  const auto aid=dm.create_window(std::move(a));
  desktop::window_desc b; b.title="B"; b.bounds={180,100,360,260};
  const auto bid=dm.create_window(std::move(b));
  CHECK(dm.focused_window()==bid);
  serialized_event down; down.type=event_type::mouse_down; down.button=uint8_t(mouse_button::left);
  down.mouse_x=220; down.mouse_y=112; CHECK(dm.dispatch(down));
  serialized_event move=down; move.type=event_type::mouse_move; move.mouse_x=270; move.mouse_y=152;
  CHECK(dm.dispatch(move));
  serialized_event up=move; up.type=event_type::mouse_up; dm.dispatch(up);
  CHECK_NEAR(dm.bounds(bid).x,230,1e-9); CHECK_NEAR(dm.bounds(bid).y,140,1e-9);
  const rect before=dm.bounds(bid);
  down.mouse_x=before.right()-10; down.mouse_y=before.bottom()-10; CHECK(dm.dispatch(down));
  move=down; move.type=event_type::mouse_move; move.mouse_x=before.right()+30; move.mouse_y=before.bottom()+20;
  CHECK(dm.dispatch(move)); up=move; up.type=event_type::mouse_up; dm.dispatch(up);
  CHECK(dm.bounds(bid).w>=before.w+39); CHECK(dm.bounds(bid).h>=before.h+19);
  CHECK(dm.focus_window(aid)); CHECK(dm.focused_window()==aid);
}


TEST(desktop_host_paint_callback_can_close_its_window) {
  desktop::manager dm; CHECK(dm.init(640, 480, "headless"));
  desktop::window_id id=0;
  desktop::window_desc d; d.title="Self closing"; d.bounds={30,30,300,220};
  d.paint=[&](canvas::context&, const rect&) { CHECK(dm.close_window(id)); };
  id=dm.create_window(std::move(d)); CHECK(id!=0);
  dm.render_once();
  CHECK(!dm.contains(id)); CHECK(dm.window_count()==0);
}


TEST(desktop_host_dispatches_final_events_before_backend_shutdown) {
  struct test_surface final : surface {
    int w = 320, h = 240;
    std::vector<uint8_t> data = std::vector<uint8_t>(size_t(w) * size_t(h) * 4, 0);
    int width() const override { return w; }
    int height() const override { return h; }
    int stride() const override { return w * 4; }
    uint8_t* pixels() override { return data.data(); }
  };
  struct test_window final : device_window {
    test_surface frame;
    bool sent = false;
    surface* get_surface() override { return &frame; }
    void present(const rect*) override {}
    void set_title(const std::string&) override {}
    void resize(int w, int h) override { frame.w = w; frame.h = h; frame.data.resize(size_t(w) * size_t(h) * 4); }
    void show(bool) override {}
    bool pump(std::deque<serialized_event>& out) override {
      if (!sent) {
        serialized_event e{}; e.type = event_type::mouse_down;
        e.button = uint8_t(mouse_button::left); e.mouse_x = 80; e.mouse_y = 90;
        out.push_back(e); sent = true;
      }
      // Simulate X11 WM_DELETE_WINDOW / Wayland xdg_toplevel.close: the
      // final event batch can accompany a false return from pump().
      return false;
    }
  };
  struct test_device final : device_backend {
    std::string name() const override { return "test-final-events"; }
    std::unique_ptr<device_window> create_window(const cppux::window_desc&) override {
      return std::make_unique<test_window>();
    }
  };
  device_registry::instance().add({"test-final-events", 700, [] { return true; },
    [] { return std::make_unique<test_device>(); }, "final-event regression fixture"});
  desktop::manager dm;
  CHECK(dm.init(320, 240, "test-final-events"));
  int delivered = 0;
  desktop::window_desc app; app.title = "final event"; app.bounds = {20, 20, 260, 180};
  app.event = [&](const serialized_event& e) {
    if (e.type == event_type::mouse_down) {
      ++delivered;
      CHECK_NEAR(e.mouse_x, 80.0 - 20.0 - 1.0, 1e-9);
      const double clamped_y = dm.bounds(1).y;
      CHECK_NEAR(e.mouse_y, 90.0 - clamped_y - desktop::manager::titlebar_height, 1e-9);
    }
  };
  CHECK(dm.create_window(std::move(app)) != 0);
  CHECK(!dm.pump_once());
  CHECK(delivered == 1);
}

int main(){ std::printf("CPPUX %s test suite (%s)\n\n", CPPUX_VERSION, CPPUX_OS_NAME); return tl::run(); }
