// math — libm everywhere (L0). Domain errors are typed `invalid:` failures.
#include <cppux/abi/syslib.hpp>
#include <cmath>
#include <random>
// needs more
using namespace cppux::abi; using namespace cppux::sys;
namespace {       
std::mt19937_64& rng(){ static std::mt19937_64 r{std::random_device{}()}; return r; }
double A(const value* a,size_t n,size_t i,double d=0){ return i<n?a[i].as_num(d):d; }
value unary(std::string_view m,double x){
  double r=0;
  if(m=="sqrt"){ if(x<0) return invalid("sqrt: negative"); r=std::sqrt(x);}
  else if(m=="abs") r=std::fabs(x); else if(m=="floor") r=std::floor(x);
  else if(m=="ceil") r=std::ceil(x); else if(m=="round") r=std::round(x);
  else if(m=="trunc") r=std::trunc(x); else if(m=="sign") r=double((x>0)-(x<0));
  else if(m=="sin") r=std::sin(x); else if(m=="cos") r=std::cos(x); else if(m=="tan") r=std::tan(x);
  else if(m=="asin"){ if(x<-1||x>1) return invalid("asin: domain"); r=std::asin(x);}
  else if(m=="acos"){ if(x<-1||x>1) return invalid("acos: domain"); r=std::acos(x);}
  else if(m=="atan") r=std::atan(x);
  else if(m=="log"){ if(x<=0) return invalid("log: domain"); r=std::log(x);}
  else if(m=="log10"){ if(x<=0) return invalid("log10: domain"); r=std::log10(x);}
  else if(m=="exp") r=std::exp(x); else if(m=="is_nan") return value(std::isnan(x));
  else return unsupported(m);
  return value(r);
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="pow") return value(std::pow(A(a,n,0),A(a,n,1)));
  if(m=="atan2") return value(std::atan2(A(a,n,0),A(a,n,1)));
  if(m=="hypot") return value(std::hypot(A(a,n,0),A(a,n,1)));
  if(m=="fmod"){ double y=A(a,n,1); if(y==0) return invalid("fmod: zero divisor"); return value(std::fmod(A(a,n,0),y)); }
  if(m=="min"||m=="max"){ if(!n) return invalid(std::string(m)+": no arguments");
    double r=a[0].as_num(); for(size_t i=1;i<n;++i) r=(m=="min")?std::fmin(r,a[i].as_num()):std::fmax(r,a[i].as_num()); return value(r); }
  if(m=="clamp"){ if(n<3) return invalid("clamp: (x, lo, hi)"); return value(std::fmin(std::fmax(A(a,n,0),A(a,n,1)),A(a,n,2))); }
  if(m=="lerp"){ if(n<3) return invalid("lerp: (a, b, t)"); double x=A(a,n,0),y=A(a,n,1),t=A(a,n,2); return value(x+(y-x)*t); }
  if(m=="random"){ if(n==1) return value(std::uniform_real_distribution<double>(0.0,a[0].as_num(1))(rng()));
    if(n>=2) return value(std::uniform_real_distribution<double>(A(a,n,0),A(a,n,1))(rng()));
    return value(std::uniform_real_distribution<double>(0.0,1.0)(rng())); }
  if(m=="seed"){ rng().seed(static_cast<uint64_t>(A(a,n,0))); return ok(); }
  return n>=1?unary(m,A(a,n,0)):unsupported(m);
}
} // namespace
void cppux_sys_register_math(cppux::sys::facade& fx){
  fx.add({"libm",[]{return true;},call,nullptr,[]{return rec({{"precision",value("double")},{"domain_errors",value("invalid:")}});}});
}
