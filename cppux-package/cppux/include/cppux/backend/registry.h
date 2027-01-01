/** @file registry.h @brief Generic, priority-ordered backend registry. MIT. */
#pragma once
#include "../platform.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <mutex>
#include <algorithm>

namespace cppux {

template<class Interface>
class backend_registry {
public:
  struct entry {
    std::string name;
    int priority = 50;                                   // higher wins
    std::function<bool()> probe;                         // runtime availability
    std::function<std::unique_ptr<Interface>()> make;
    std::string description;
  };

  static backend_registry& instance() { static backend_registry r; return r; }

  void add(entry e) {
    std::lock_guard<std::mutex> lk(m_);
    for (auto& x : entries_) if (x.name == e.name) { x = std::move(e); return; }
    entries_.push_back(std::move(e));
    std::stable_sort(entries_.begin(), entries_.end(),
                     [](const entry& a, const entry& b){ return a.priority > b.priority; });
  }

  std::vector<std::string> names() const {
    std::lock_guard<std::mutex> lk(m_);
    std::vector<std::string> v; for (auto& e : entries_) v.push_back(e.name); return v;
  }

  std::vector<std::string> available() const {
    std::lock_guard<std::mutex> lk(m_);
    std::vector<std::string> v;
    for (auto& e : entries_) if (!e.probe || e.probe()) v.push_back(e.name);
    return v;
  }

  std::unique_ptr<Interface> create(const std::string& name) const {
    std::lock_guard<std::mutex> lk(m_);
    for (auto& e : entries_) if (e.name == name) return e.make();
    return nullptr;
  }

  std::unique_ptr<Interface> create_best() const {
    for (auto& n : available()) if (auto p = create(n)) return p;
    return nullptr;
  }

  // All usable backends, best first — this is what the font adapter chains.
  std::vector<std::unique_ptr<Interface>> create_all() const {
    std::vector<std::unique_ptr<Interface>> out;
    for (auto& n : available()) if (auto p = create(n)) out.push_back(std::move(p));
    return out;
  }

  void clear() { std::lock_guard<std::mutex> lk(m_); entries_.clear(); }
private:
  mutable std::mutex m_;
  std::vector<entry> entries_;
};

/// Helper: define a registration function for a backend class.
#define CPPUX_DECLARE_BACKEND(Name) void register_backend_##Name()
#define CPPUX_DEFINE_BACKEND(Registry, Class, Name, Priority, Probe, Desc)      \
  void register_backend_##Name() {                                             \
    Registry::instance().add({ #Name, Priority, Probe,                         \
      []{ return std::unique_ptr<typename Registry::entry::element_type>(); }, \
      Desc });                                                                 \
  }

} // namespace cppux
