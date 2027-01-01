// cppux/value.hpp - dynamic script value + cx_pod marshalling for plugin TUs.
// Plugin TUs include this, never cppux/common.h (whose `value` is the CSS scalar).
#pragma once
#include "plugin_sdk.h"
#include <string>
#include <string_view>
#include <vector>
#include <variant>
#include <memory>
#include <functional>
#include <cstdio>
#include <utility>
namespace cppux::abi {
class value {
public:
  enum class kind { null, boolean, number, string, array, object, handle };
  using array_t  = std::vector<value>;
  using object_t = std::vector<std::pair<std::string, value>>;
  value() = default;
  value(bool b): v_(b) {}
  value(int n): v_(double(n)) {}
  value(long n): v_(double(n)) {}
  value(long long n): v_(double(n)) {}
  value(unsigned n): v_(double(n)) {}
  value(unsigned long n): v_(double(n)) {}
  value(unsigned long long n): v_(double(n)) {}
  value(double n): v_(n) {}
  value(const char* s): v_(std::string(s?s:"")) {}
  value(std::string s): v_(std::move(s)) {}
  value(std::string_view s): v_(std::string(s)) {}
  value(array_t a): v_(std::move(a)) {}
  value(object_t o): v_(std::move(o)) {}
  static value null(){ return value(); }
  static value array(std::initializer_list<value> a = {}){ return value(array_t(a)); }
  static value record(std::initializer_list<std::pair<std::string,value>> o){ return value(object_t(o)); }
  static value box(std::shared_ptr<void> p){ value r; r.v_=std::move(p); return r; }
  kind type() const { return static_cast<kind>(v_.index()); }
  bool is_null() const { return type()==kind::null; }
  bool is_bool() const { return type()==kind::boolean; }
  bool is_num()  const { return type()==kind::number; }
  bool is_str()  const { return type()==kind::string; }
  bool is_arr()  const { return type()==kind::array; }
  bool is_obj()  const { return type()==kind::object; }
  bool is_handle() const { return type()==kind::handle; }
  bool as_bool(bool d=false) const { return is_bool()?std::get<bool>(v_):(is_num()?as_num()!=0:d); }
  double as_num(double d=0) const { return is_num()?std::get<double>(v_):(is_bool()?(std::get<bool>(v_)?1:0):d); }
  const std::string& as_str() const { static const std::string e; return is_str()?std::get<std::string>(v_):e; }
  const array_t& as_arr() const { static const array_t e; return is_arr()?std::get<array_t>(v_):e; }
  const object_t& as_obj() const { static const object_t e; return is_obj()?std::get<object_t>(v_):e; }
  std::shared_ptr<void> handle_ptr() const { return is_handle()?std::get<std::shared_ptr<void>>(v_):nullptr; }
  const value& get(std::string_view key) const {
    static const value n;
    for (auto& kv : as_obj()) if (kv.first==key) return kv.second;
    return n;
  }
  const value& at(size_t i) const { static const value n; auto& a=as_arr(); return i<a.size()?a[i]:n; }
  size_t size() const { return is_arr()?as_arr().size():(is_obj()?as_obj().size():0); }
  void set(std::string key, value val){
    if(!is_obj()) v_=object_t{};
    for(auto& kv: std::get<object_t>(v_)) if(kv.first==key){ kv.second=std::move(val); return; }
    std::get<object_t>(v_).emplace_back(std::move(key), std::move(val));
  }
  void push(value val){ if(!is_arr()) v_=array_t{}; std::get<array_t>(v_).push_back(std::move(val)); }
  static std::string json_escape(std::string_view s) {
    std::string o; o.reserve(s.size() + 2);
    for (char c : s) {
      switch (c) {
        case '"': o += "\\\""; break; case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break; case '\r': o += "\\r"; break; case '\t': o += "\\t"; break;
        default:
          if ((unsigned char)c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
          else o += c;
      }
    }
    return o;
  }
  std::string to_json() const {
    switch(type()){
      case kind::null: return "null";
      case kind::boolean: return as_bool()?"true":"false";
      case kind::number: { char b[40]; snprintf(b,sizeof b,"%.17g",as_num()); return b; }
      case kind::string: return std::string(1,'"') + json_escape(as_str()) + '"';
      case kind::handle: return "null";
      case kind::array: {
        std::string s="["; bool first=true;
        for(auto& e: as_arr()){ if(!first) s+=","; first=false; s+=e.to_json(); }
        return s+"]";
      }
      case kind::object: {
        std::string s="{"; bool first=true;
        for(auto& kv: as_obj()){ if(!first) s+=","; first=false; s+= '"'+json_escape(kv.first)+'"'+":"+kv.second.to_json(); }
        return s+"}";
      }
    }
    return "null";
  }
private:
  std::variant<std::monostate,bool,double,std::string,array_t,object_t,std::shared_ptr<void>> v_;
};
using resume_fn = std::function<void(value, std::string)>;
// Outgoing handles own a shared_ptr box. Incoming calls borrow that box and
// retain its pointee, rather than wrapping/deleting the box on every call.
inline void destroy_shared_handle(void* p) { delete static_cast<std::shared_ptr<void>*>(p); }
inline cx_pod marshal(const value& v){
  switch(v.type()){
    case value::kind::null: return cx_null();
    case value::kind::boolean: return cx_bool(v.as_bool()?1:0);
    case value::kind::number: return cx_num(v.as_num());
    case value::kind::string: return cx_strn(v.as_str().data(), v.as_str().size());
    case value::kind::array: {
      std::vector<cx_pod> items; items.reserve(v.size());
      for(auto& e: v.as_arr()) items.push_back(marshal(e));
      return cx_arr(items.data(), items.size());
    }
    case value::kind::object: {
      std::vector<cx_pair> f; f.reserve(v.size());
      for(auto& kv: v.as_obj()) f.push_back(cx_pair{kv.first.c_str(), marshal(kv.second)});
      return cx_obj(f.data(), f.size());
    }
    case value::kind::handle: {
      auto* box = new std::shared_ptr<void>(v.handle_ptr());
      return cx_handle(box, destroy_shared_handle);
    }
  }
  return cx_null();
}
inline value unmarshal(cx_pod p){
  switch(p.type){
    case CX_BOOL: return value(p.as.b!=0);
    case CX_NUM: return value(p.as.num);
    case CX_STR: return value(std::string(p.as.str.ptr?p.as.str.ptr:"", p.as.str.len));
    case CX_ARR: {
      value::array_t a; a.reserve(p.as.arr.count);
      for(size_t i=0;i<p.as.arr.count;++i) a.push_back(unmarshal(p.as.arr.items[i]));
      return value(std::move(a));
    }
    case CX_OBJ: {
      value::object_t o; o.reserve(p.as.obj.count);
      for(size_t i=0;i<p.as.obj.count;++i) o.emplace_back(p.as.obj.fields[i].key, unmarshal(p.as.obj.fields[i].val));
      return value(std::move(o));
    }
    case CX_HANDLE: {
      void* ptr=p.as.handle.ptr; void(*dtor)(void*)=p.as.handle.dtor;
      if (ptr && dtor == destroy_shared_handle)
        return value::box(*static_cast<std::shared_ptr<void>*>(ptr));
      return value::box(std::shared_ptr<void>(ptr, [dtor,ptr](void*){ if(dtor) dtor(ptr); }));
    }
    default: return value::null();
  }
}
} // namespace cppux::abi
