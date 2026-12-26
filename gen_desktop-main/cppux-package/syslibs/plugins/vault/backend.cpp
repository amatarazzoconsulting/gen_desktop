// vault — portable everywhere. Local root + pin manifest; cloud hydrate/sync are
// typed `unsupported:` until a remote is configured (honest, per ai doc §9).
#include <cppux/abi/syslib.hpp>
#include <filesystem>
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
std::string root(){ std::string r=env("CPPUX_VAULT_ROOT");
  if(!r.empty()) return r;
  std::string home=env("HOME");
  if(home.empty()) home=env("USERPROFILE",".");
  return home+"/.local/share/cppux/vault"; }
std::string key_path(const std::string& k){ return root()+"/"+k; }
value call(std::string_view m,const value* a,size_t n){
  std::error_code ec; fs::create_directories(root(),ec);
  auto K=[&](size_t i)->std::string{ return i<n?a[i].as_str():""; };
  if(m=="list"){ value out=value::array();
    for(auto& e:fs::recursive_directory_iterator(root(),ec))
      if(e.is_regular_file()) out.push(value(fs::relative(e.path(),root()).string()));
    return out; }
  if(m=="stat"){ std::string p=key_path(K(0)); auto st=fs::status(p,ec);
    if(ec||!fs::exists(st)) return notfound("vault "+K(0));
    return rec({{"key",value(K(0))},{"size",value(double(fs::file_size(p,ec)))},
                {"pinned",value(fs::exists(p+".pin"))}}); }
  if(m=="read"){ std::string s; if(!read_file(key_path(K(0)),s)) return notfound("vault "+K(0)); return value(s); }
  if(m=="write"){ if(!granted("vault.write")) return require_grant("vault.write",m);
    if(n<2) return invalid("write: (key, data)");
    fs::create_directories(fs::path(key_path(K(0))).parent_path(),ec);
    if(!write_file(key_path(K(0)),a[1].as_str())) return errno_fail("vault write "+K(0));
    return ok(); }
  if(m=="search"){ std::string q=K(0); value out=value::array();
    for(auto& e:fs::recursive_directory_iterator(root(),ec))
      if(e.is_regular_file()){ auto rel=fs::relative(e.path(),root()).string();
        if(rel.find(q)!=std::string::npos) out.push(value(rel)); }
    return out; }
  if(m=="pin"){ if(!granted("vault.write")) return require_grant("vault.write",m);
    if(!fs::exists(key_path(K(0)))) return notfound("vault "+K(0));
    write_file(key_path(K(0))+".pin","1"); return ok(); }
  if(m=="unpin"){ if(!granted("vault.write")) return require_grant("vault.write",m);
    fs::remove(key_path(K(0))+".pin",ec); return ok(); }
  if(m=="evict"){ if(fs::exists(key_path(K(0))+".pin")) return denied("evict: key is pinned");
    return unsupported("evict: local-only key (no cloud copy to evict)"); }
  if(m=="hydrate"||m=="sync") return unsupported(std::string(m)+": no cloud remote configured");
  if(m=="index_status"){ int entries=0,pinned=0;
    for(auto& e:fs::recursive_directory_iterator(root(),ec))
      if(e.is_regular_file()){ auto s=e.path().string();
        if(s.size()>4&&s.substr(s.size()-4)==".pin") ++pinned; else ++entries; }
    return rec({{"root",value(root())},{"entries",value(double(entries))},{"pinned",value(double(pinned))}}); }
  return unsupported(m);
}
} // namespace
void cppux_sys_register_vault(cppux::sys::facade& fx){
  fx.add({"portable",[]{return true;},call,nullptr,[]{return rec({{"cloud",value(false)},{"write_grant",value(granted("vault.write"))}});}});
}
