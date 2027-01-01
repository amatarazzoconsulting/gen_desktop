// auth — linux/mobile: PAM (guarded) · windows: Hello (WinRT guarded) · macos:
// LocalAuthentication (backend_mac.mm). PIN uses PBKDF2-HMAC-SHA384 when a crypto
// provider is present; capability `biometrics` gates biometric ops. Honest otherwise.
#include <cppux/abi/syslib.hpp>
#include <filesystem>
#if defined(CX_HAVE_PAM)
#include <security/pam_appl.h>
#endif
#if defined(CX_HAVE_OPENSSL)
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#endif
#if defined(CXSYS_WINDOWS)
#include <windows.h>
#if defined(CX_HAVE_WINRT)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Security.Credentials.UI.h>
#endif
#endif
#if defined(CXSYS_MACOS)
cppux::abi::value cppux_auth_biometric_mac();   // defined in backend_mac.mm
#endif
using namespace cppux::abi; using namespace cppux::sys; namespace fs=std::filesystem;
namespace {
std::string home(){ std::string h=env("HOME"); if(!h.empty()) return h; return env("USERPROFILE","."); }
std::string pin_path(){ return home()+"/.config/cppux/pin.json"; }
#if defined(CX_HAVE_OPENSSL)
std::string hex(const unsigned char* d,size_t n){ static const char* h="0123456789abcdef"; std::string s;
  for(size_t i=0;i<n;++i){s+=h[d[i]>>4];s+=h[d[i]&15];} return s; }
std::string unhex(const std::string& s){ std::string o; for(size_t i=0;i+1<s.size();i+=2) o+=char(std::stoi(s.substr(i,2),nullptr,16)); return o; }
std::string pbkdf2(const std::string& pin,const std::string& salt,int iters){ unsigned char out[48];
  PKCS5_PBKDF2_HMAC(pin.c_str(),int(pin.size()),(const unsigned char*)salt.data(),int(salt.size()),iters,EVP_sha384(),48,out);
  return hex(out,48); }
#endif
#if defined(CX_HAVE_PAM)
struct pam_ctx{ std::string pass; };
int conv(int n,const pam_message** msg,pam_response** resp,void* data){
  auto* ctx=static_cast<pam_ctx*>(data);
  auto* r=(pam_response*)calloc(n,sizeof(pam_response)); if(!r) return PAM_CONV_ERR;
  for(int i=0;i<n;++i){ if(msg[i]->msg_style==PAM_PROMPT_ECHO_OFF||msg[i]->msg_style==PAM_PROMPT_ECHO_ON)
      r[i].resp=strdup(ctx->pass.c_str()); }
  *resp=r; return PAM_SUCCESS;
}
value pam_auth(const std::string& user,const std::string& pass,const std::string& service){
  pam_ctx ctx{pass}; pam_conv c{conv,&ctx}; pam_handle_t* h=nullptr;
  int r=pam_start(service.c_str(),user.empty()?nullptr:user.c_str(),&c,&h);
  if(r!=PAM_SUCCESS) return ioerr(std::string("pam_start: ")+pam_strerror(h,r));
  r=pam_authenticate(h,0);
  if(r==PAM_SUCCESS) r=pam_acct_mgmt(h,0);
  pam_end(h,r);
  if(r==PAM_SUCCESS) return ok();
  if(r==PAM_AUTH_ERR||r==PAM_CRED_INSUFFICIENT) return denied("pam: authentication failed");
  if(r==PAM_USER_UNKNOWN) return notfound("pam: user unknown");
  return ioerr(std::string("pam: ")+pam_strerror(nullptr,r));
}
#endif
value session_valid(){
#if defined(CXSYS_WINDOWS)
  DWORD sid=0; ProcessIdToSessionId(GetCurrentProcessId(),&sid);
  return value(sid==WTSGetActiveConsoleSessionId());
#elif defined(CXSYS_HAVE_POSIX)
  std::string s=env("XDG_SESSION_ID");
  if(s.empty()) return value(true);
  auto r=run_argv({"loginctl","show-session",s,"-p","State","--value"},true,3000);
  if(r.get("ok").as_bool()) return value(trim(r.get("stdout").as_str())=="active");
  return value(true);
#else
  return value(true);
#endif
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="session_valid") return session_valid();
  if(m=="pam"){
#if defined(CX_HAVE_PAM)
    std::string user=n?a[0].as_str():""; std::string pass=n>1?a[1].as_str():""; std::string svc=n>2?a[2].as_str():"cppux";
    return pam_auth(user,pass,svc);
#else
    return unsupported("pam: PAM headers not available in this build");
#endif
  }
  if(m=="verify_pin"){
#if defined(CX_HAVE_OPENSSL)
    if(n<1) return invalid("verify_pin: (pin)");
    std::string s; if(!read_file(pin_path(),s)) return notfound("no enrolled PIN");
    auto get=[&](const std::string& k)->std::string{ auto p=s.find("\""+k+"\""); if(p==std::string::npos) return "";
      p=s.find(':',p); auto q=s.find('"',p); auto e=s.find('"',q+1); return s.substr(q+1,e-q-1); };
    std::string salt=unhex(get("salt")), hash=get("hash");
    auto ip=s.find("\"iters\""); int iters=200000; if(ip!=std::string::npos){ auto cp=s.find(':',ip); iters=atoi(s.c_str()+cp+1); }
    std::string got=pbkdf2(a[0].as_str(),salt,iters);
    if(got.size()!=hash.size()||CRYPTO_memcmp(got.data(),hash.data(),got.size())!=0) return denied("invalid PIN");
    return ok();
#else
    return unsupported("verify_pin: no crypto provider for PIN verification");
#endif
  }
  if(m=="enroll"){
#if defined(CX_HAVE_OPENSSL)
    if(n<1) return invalid("enroll: (pin)");
    unsigned char salt[16]; RAND_bytes(salt,16); std::string saltstr((char*)salt,16);
    std::string hash=pbkdf2(a[0].as_str(),saltstr,200000);
    fs::create_directories(home()+"/.config/cppux");
    std::string js="{\"salt\":\""+hex(salt,16)+"\",\"hash\":\""+hash+"\",\"iters\":200000}";
    return write_file(pin_path(),js)?ok():errno_fail("enroll");
#else
    return unsupported("enroll: no crypto provider");
#endif
  }
  if(m=="biometric"){
    if(!granted("biometrics")) return require_grant("biometrics",m);
#if defined(CXSYS_MACOS)
    return cppux_auth_biometric_mac();
#elif defined(CXSYS_WINDOWS)&&defined(CX_HAVE_WINRT)
    using namespace winrt::Windows::Security::Credentials::UI;
    auto res=UserConsentVerifier::RequestVerificationAsync(L"Authenticate to continue").get();
    return res==UserConsentVerificationResult::Verified?ok():denied("biometric verification failed");
#else
    return unsupported("biometric: Hello/fprintd backend pending on this platform");
#endif
  }
  return unsupported(m);
}
bool probe(){ return true; }
const char* id(){
#if defined(CXSYS_WINDOWS)
  return "Hello";
#elif defined(CXSYS_MACOS)
  return "LocalAuthentication";
#else
  return "PAM";
#endif
}
} // namespace
void cppux_sys_register_auth(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({
    {"pam",value(
#if defined(CX_HAVE_PAM)
      true
#else
      false
#endif
    )},
    {"pin",value(
#if defined(CX_HAVE_OPENSSL)
      true
#else
      false
#endif
    )},
    {"biometrics_grant",value(granted("biometrics"))}});}});
}
