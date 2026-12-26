// installer — portable policy engine (L1, capability `policy`). Reads a policy file
// + local repo index; install/remove/update/download need the `policy` grant and are
// allow/deny-checked. Remote fetch is typed `unsupported:` until a transport is wired.
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#include <cctype>
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
// ---- minimal JSON parser (promote to syslib if other libs need it) ----
struct JP { const std::string& s; size_t i=0; std::string err;
  explicit JP(const std::string& str):s(str){}
  void ws(){ while(i<s.size()&&isspace((unsigned char)s[i])) ++i; }
  value parse(){ ws(); value v=pv(); ws(); return v; }
  value pv(){ ws(); if(i>=s.size()){err="eof";return value();}
    char c=s[i];
    if(c=='{') return obj(); if(c=='[') return arr();
    if(c=='"') return value(str());
    if(c=='t'||c=='f'){ bool b=c=='t'; i+= b?4:5; return value(b); }
    if(c=='n'){ i+=4; return value(); }
    return num(); }
  value obj(){ value o=value::record({}); ++i; ws();
    if(i<s.size()&&s[i]=='}'){++i;return o;}
    for(;;){ ws(); std::string k=str(); ws(); if(i<s.size()&&s[i]==':')++i; value v=pv(); o.set(k,v);
      ws(); if(i<s.size()&&s[i]==','){++i;continue;} if(i<s.size()&&s[i]=='}'){++i;break;} err="obj";break; }
    return o; }
  value arr(){ value a=value::array(); ++i; ws();
    if(i<s.size()&&s[i]==']'){++i;return a;}
    for(;;){ a.push(pv()); ws(); if(i<s.size()&&s[i]==','){++i;continue;} if(i<s.size()&&s[i]==']'){++i;break;} err="arr";break; }
    return a; }
  std::string str(){ std::string o; if(i>=s.size()||s[i]!='"'){err="str";return o;} ++i;
    while(i<s.size()&&s[i]!='"'){ char c=s[i++]; if(c=='\\'&&i<s.size()){ char e=s[i++];
        o+= e=='n'?'\n':e=='t'?'\t':e=='r'?'\r':e; } else o+=c; }
    if(i<s.size())++i; return o; }
  value num(){ size_t st=i; while(i<s.size()&&(isdigit((unsigned char)s[i])||s[i]=='-'||s[i]=='+'||s[i]=='.'||s[i]=='e'||s[i]=='E'))++i;
    return value(atof(s.substr(st,i-st).c_str())); }
};
std::string home(){ std::string h=env("HOME"); if(!h.empty()) return h; return env("USERPROFILE","."); }
value policy(){ std::string p=env("CPPUX_INSTALL_POLICY");
  if(p.empty()) p=home()+"/.config/cppux/install_policy.json";
  std::string s; if(!read_file(p,s)) return value::record({});
  JP jp(s); return jp.parse(); }
std::string repo_dir(){ value pol=policy(); std::string d=pol.get("repo_dir").as_str();
  return d.empty()?home()+"/.local/share/cppux/repo":d; }
std::string plugin_dir(){ std::string d=env("CPPUX_PLUGIN_DIR");
  return d.empty()?home()+"/.local/share/cppux/plugins":d; }
value index(){ std::string s; if(!read_file(repo_dir()+"/index.json",s)) return value::array();
  JP jp(s); value v=jp.parse(); return v.get("packages").is_arr()?v.get("packages"):value::array(); }
bool allowed(const std::string& name){ value pol=policy();
  for(auto& d:pol.get("deny").as_arr()) if(d.as_str()==name) return false;
  value allow=pol.get("allow");
  if(!allow.is_arr()||allow.size()==0) return false;   // deny-by-default
  for(auto& a:allow.as_arr()) if(a.as_str()=="*"||a.as_str()==name) return true;
  return false; }
value find_pkg(const std::string& name){ for(auto& p:index().as_arr()) if(p.get("name").as_str()==name) return p; return value(); }
value sha256_of(const std::string& path){
#if defined(CXSYS_WINDOWS)
  auto r=run_argv({"certutil","-hashfile",path,"SHA256"},true,15000);
#else
  auto r=run_argv({"sha256sum",path},true,15000);
#endif
  if(!r.get("ok").as_bool()) return ioerr("sha256 tool unavailable");
  auto lines=split(trim(r.get("stdout").as_str()),'\n');
  std::string h=trim(lines.size()>1?lines[1]:lines[0]);
  auto sp=h.find(' '); if(sp!=std::string::npos) h=h.substr(0,sp);
  return value(h);
}
value call(std::string_view m,const value* a,size_t n){
  std::string name=n?a[0].as_str():"";
  if(m=="channels"){ value c=policy().get("channels"); return c.is_arr()?c:value::array({value("stable")}); }
  if(m=="list"){ value out=value::array(); std::error_code ec;
    for(auto& e:fs::directory_iterator(plugin_dir(),ec))
      if(e.path().extension()==".cxmanifest"){ std::string s; if(read_file(e.path().string(),s)){
        JP jp(s); value v=jp.parse(); out.push(rec({{"name",v.get("name")},{"version",v.get("version")},{"level",v.get("level")}})); } }
    return out; }
  if(m=="search"){ value out=value::array(); for(auto& p:index().as_arr())
      if(p.get("name").as_str().find(name)!=std::string::npos&&allowed(p.get("name").as_str())) out.push(p);
    return out; }
  if(m=="info"){ value p=find_pkg(name); if(p.is_null()) return notfound("package "+name);
    bool inst=fs::exists(plugin_dir()+"/"+name+".cxmanifest"); p.set("installed",value(inst)); return p; }
  if(m=="install"||m=="update"||m=="download"){
    if(!granted("policy")) return require_grant("policy",m);
    if(!allowed(name)) return denied("policy does not allow '"+name+"'");
    value p=find_pkg(name); if(p.is_null()) return notfound("package "+name);
    std::string file=p.get("file").as_str();
    if(file.empty()||starts(file,"http")) return unsupported(std::string(m)+": remote transport not configured");
    std::string src=repo_dir()+"/"+file;
    if(!fs::exists(src)) return notfound("repo file "+src);
    value want=p.get("sha256");
    if(want.is_str()&&!want.as_str().empty()){ value got=sha256_of(src);
      if(!got.is_str()) return got;
      if(got.as_str()!=want.as_str()) return denied("sha256 mismatch for "+name); }
    if(m=="download"){ std::string dst=home()+"/.cache/cppux/downloads"; fs::create_directories(dst);
      std::error_code ec; fs::copy_file(src,dst+"/"+fs::path(file).filename().string(),fs::copy_options::overwrite_existing,ec);
      return ec?ioerr("download: "+ec.message()):ok({{"path",value(dst+"/"+fs::path(file).filename().string())}}); }
    fs::create_directories(plugin_dir()); std::error_code ec;
    fs::copy_file(src,plugin_dir()+"/"+fs::path(file).filename().string(),fs::copy_options::overwrite_existing,ec);
    if(ec) return ioerr("install: "+ec.message());
    std::string man; if(read_file(src+".cxmanifest",man)) write_file(plugin_dir()+"/"+name+".cxmanifest",man);
    else write_file(plugin_dir()+"/"+name+".cxmanifest",rec({{"name",value(name)},{"version",p.get("version")}}).to_json());
    return ok({{"installed",value(name)},{"version",p.get("version")}});
  }
  if(m=="remove"){ if(!granted("policy")) return require_grant("policy",m);
    std::error_code ec; fs::remove(plugin_dir()+"/"+name+".cxmanifest",ec);
    value p=find_pkg(name); if(p.is_obj()) fs::remove(plugin_dir()+"/"+fs::path(p.get("file").as_str()).filename().string(),ec);
    return ok(); }
  return unsupported(m);
}
} // namespace
void cppux_sys_register_installer(cppux::sys::facade& fx){
  fx.add({"policy engine",[]{return true;},call,nullptr,[]{return rec({
    {"grant",value(granted("policy"))},{"remote",value(false)},
    {"default",value("deny-by-default allow-list")}});}});
}
