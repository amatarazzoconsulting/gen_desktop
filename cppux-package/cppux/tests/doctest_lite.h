#pragma once
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
#include <functional>

namespace tl {
struct test { const char* name; std::function<void()> fn; };
inline std::vector<test>& all(){ static std::vector<test> v; return v; }
inline int& failures(){ static int f=0; return f; }
struct reg { reg(const char* n, std::function<void()> f){ all().push_back({n,std::move(f)}); } };
inline void fail(const char* file,int line,const char* expr){
  std::printf("  FAIL %s:%d  %s\n", file, line, expr); ++failures();
}
inline int run(){
  int passed=0;
  for (auto& t : all()) {
    int before=failures(); t.fn();
    if (failures()==before) { ++passed; std::printf("  ok   %s\n", t.name); }
    else std::printf("  ^^^  %s\n", t.name);
  }
  std::printf("\n%d passed, %d failed\n", passed, failures());
  return failures()?1:0;
}
} // namespace tl
#define TEST(name) static void name(); static tl::reg reg_##name(#name,name); static void name()
#define CHECK(e) do{ if(!(e)) tl::fail(__FILE__,__LINE__,#e); }while(0)
#define CHECK_NEAR(a,b,tol) do{ double _a=(a),_b=(b); \
  if(std::fabs(_a-_b)>(tol)){ std::printf("  (%.6f vs %.6f)\n",_a,_b); \
  tl::fail(__FILE__,__LINE__,#a" ~= "#b);} }while(0)
