// AUTO-GENERATED facade for lib::ui (L0 foundation) — do not edit.
#include <cppux/abi/component.hpp>
#include <cppux/abi/syslib.hpp>
void cppux_sys_register_ui(cppux::sys::facade& fx);
struct Sys_ui : cppux::abi::library_component<Sys_ui> {
  static constexpr std::string_view kind_name = "library";
  static constexpr std::string_view name = "ui";
  static constexpr std::string_view version = "1.0.0";
  static constexpr std::array<cppux::abi::method_sig, 67> methods = {{
    {"window", "(...)->any", false},
    {"column", "(...)->any", false},
    {"row", "(...)->any", false},
    {"grid", "(...)->any", false},
    {"stack", "(...)->any", false},
    {"flow", "(...)->any", false},
    {"scroll", "(...)->any", false},
    {"spacer", "(...)->any", false},
    {"label", "(...)->any", false},
    {"button", "(...)->any", false},
    {"textfield", "(...)->any", false},
    {"toggle", "(...)->any", false},
    {"checkbox", "(...)->any", false},
    {"radio_group", "(...)->any", false},
    {"slider", "(...)->any", false},
    {"image", "(...)->any", false},
    {"panel", "(...)->any", false},
    {"menu", "(...)->any", false},
    {"popover", "(...)->any", false},
    {"canvas", "(...)->any", false},
    {"copilot", "(...)->any", false},
    {"gauge", "(...)->any", false},
    {"trend_chart", "(...)->any", false},
    {"sparkline", "(...)->any", false},
    {"table", "(...)->any", false},
    {"tree_view", "(...)->any", false},
    {"tabs", "(...)->any", false},
    {"toast_host", "(...)->any", false},
    {"on_screen_keyboard", "(...)->any", false},
    {"pin_pad", "(...)->any", false},
    {"add", "(...)->any", false},
    {"remove", "(...)->any", false},
    {"set", "(...)->any", false},
    {"get", "(...)->any", false},
    {"show", "(...)->any", false},
    {"hide", "(...)->any", false},
    {"focus", "(...)->any", false},
    {"focus_next", "(...)->any", false},
    {"focus_prev", "(...)->any", false},
    {"focus_row", "(...)->any", false},
    {"activate_focused", "(...)->any", false},
    {"close_window", "(...)->any", false},
    {"minimize_window", "(...)->any", false},
    {"restore_window", "(...)->any", false},
    {"maximize_window", "(...)->any", false},
    {"focus_window", "(...)->any", false},
    {"tween", "(...)->any", false},
    {"safe_area", "(...)->any", false},
    {"semantics", "(...)->any", false},
    {"render", "(...)->any", false},
    {"cite", "(...)->any", false},
    {"toast", "(...)->any", false},
    {"confirm", "(...)->any cb(any,string)", true},
    {"prompt", "(...)->any cb(any,string)", true},
    {"dialog", "(...)->any", false},
    {"config", "(...)->any", false},
    {"instance", "(...)->any", false},
    {"ai", "(...)->any", false},
    {"reduce_motion", "(...)->any", false},
    {"on", "(...)->any", false},
    {"screen_off", "(...)->any", false},
    {"frame_ms", "(...)->any", false},
    {"method", "(...)->any", false},
    {"available", "()->bool", false},
    {"caps", "()->record", false},
    {"backend", "()->string", false},
    {"version", "()->string", false},
  }};
  cppux::sys::facade fx{"ui","L0","foundation","",{"linux", "windows", "macos"},{"confirm", "prompt"}};
  int on_load() { cppux_sys_register_ui(fx); fx.select(); return 0; }
  bool probe() { return fx.available(); }
  std::string backend_name() { return fx.backend_id(); }
  cppux::abi::value capabilities() { return fx.caps(); }
  cppux::abi::value invoke(std::string_view m, const cppux::abi::value* a, size_t n) { return fx.call(m,a,n); }
  void invoke_async(std::string_view m, const cppux::abi::value* a, size_t n, cppux::abi::resume_fn r) { fx.call_async(m,a,n,std::move(r)); }
};
CPPUX_EXPORT_COMPONENT(Sys_ui)
CPPUX_EXPORT_SYNC(window)
CPPUX_EXPORT_SYNC(column)
CPPUX_EXPORT_SYNC(row)
CPPUX_EXPORT_SYNC(grid)
CPPUX_EXPORT_SYNC(stack)
CPPUX_EXPORT_SYNC(flow)
CPPUX_EXPORT_SYNC(scroll)
CPPUX_EXPORT_SYNC(spacer)
CPPUX_EXPORT_SYNC(label)
CPPUX_EXPORT_SYNC(button)
CPPUX_EXPORT_SYNC(textfield)
CPPUX_EXPORT_SYNC(toggle)
CPPUX_EXPORT_SYNC(checkbox)
CPPUX_EXPORT_SYNC(radio_group)
CPPUX_EXPORT_SYNC(slider)
CPPUX_EXPORT_SYNC(image)
CPPUX_EXPORT_SYNC(panel)
CPPUX_EXPORT_SYNC(menu)
CPPUX_EXPORT_SYNC(popover)
CPPUX_EXPORT_SYNC(canvas)
CPPUX_EXPORT_SYNC(copilot)
CPPUX_EXPORT_SYNC(gauge)
CPPUX_EXPORT_SYNC(trend_chart)
CPPUX_EXPORT_SYNC(sparkline)
CPPUX_EXPORT_SYNC(table)
CPPUX_EXPORT_SYNC(tree_view)
CPPUX_EXPORT_SYNC(tabs)
CPPUX_EXPORT_SYNC(toast_host)
CPPUX_EXPORT_SYNC(on_screen_keyboard)
CPPUX_EXPORT_SYNC(pin_pad)
CPPUX_EXPORT_SYNC(add)
CPPUX_EXPORT_SYNC(remove)
CPPUX_EXPORT_SYNC(set)
CPPUX_EXPORT_SYNC(get)
CPPUX_EXPORT_SYNC(show)
CPPUX_EXPORT_SYNC(hide)
CPPUX_EXPORT_SYNC(focus)
CPPUX_EXPORT_SYNC(focus_next)
CPPUX_EXPORT_SYNC(focus_prev)
CPPUX_EXPORT_SYNC(focus_row)
CPPUX_EXPORT_SYNC(activate_focused)
CPPUX_EXPORT_SYNC(close_window)
CPPUX_EXPORT_SYNC(minimize_window)
CPPUX_EXPORT_SYNC(restore_window)
CPPUX_EXPORT_SYNC(maximize_window)
CPPUX_EXPORT_SYNC(focus_window)
CPPUX_EXPORT_SYNC(tween)
CPPUX_EXPORT_SYNC(safe_area)
CPPUX_EXPORT_SYNC(semantics)
CPPUX_EXPORT_SYNC(render)
CPPUX_EXPORT_SYNC(cite)
CPPUX_EXPORT_SYNC(toast)
CPPUX_EXPORT_ASYNC(confirm)
CPPUX_EXPORT_ASYNC(prompt)
CPPUX_EXPORT_SYNC(dialog)
CPPUX_EXPORT_SYNC(config)
CPPUX_EXPORT_SYNC(instance)
CPPUX_EXPORT_SYNC(ai)
CPPUX_EXPORT_SYNC(reduce_motion)
CPPUX_EXPORT_SYNC(on)
CPPUX_EXPORT_SYNC(screen_off)
CPPUX_EXPORT_SYNC(frame_ms)
CPPUX_EXPORT_SYNC(method)
