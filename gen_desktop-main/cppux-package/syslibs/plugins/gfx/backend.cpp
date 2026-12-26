// gfx — portable vector path engine (L3). Handles box path objects; rasterize is a
// scanline even-odd fill; save_png writes a minimal valid PNG (stored deflate).
#include <cppux/abi/syslib.hpp>
#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>
using namespace cppux::abi; using namespace cppux::sys;
namespace {
struct pt{ double x,y; };
struct seg{ char t; std::vector<pt> p; };
struct path{ std::vector<seg> s; pt cur{0,0}; pt start{0,0}; bool closed=false; };
path* H(const value& v){ return v.is_handle()?static_cast<path*>(v.handle_ptr().get()):nullptr; }
double N(const value* a,size_t n,size_t i){ return i<n?a[i].as_num():0; }
std::vector<std::vector<pt>> flatten(const path& P){
  std::vector<std::vector<pt>> out; std::vector<pt> cur; pt c{0,0},st{0,0};
  auto flush=[&]{ if(cur.size()>1) out.push_back(cur); cur.clear(); };
  for(auto& s:P.s){
    if(s.t=='M'){ flush(); c=s.p[0]; st=c; cur.push_back(c); }
    else if(s.t=='L'){ c=s.p[0]; cur.push_back(c); }
    else if(s.t=='C'){ pt p0=c,p1=s.p[0],p2=s.p[1],p3=s.p[2];
      for(int i=1;i<=24;++i){ double t=i/24.0,u=1-t;
        pt q{u*u*u*p0.x+3*u*u*t*p1.x+3*u*t*t*p2.x+t*t*t*p3.x,
             u*u*u*p0.y+3*u*u*t*p1.y+3*u*t*t*p2.y+t*t*t*p3.y}; cur.push_back(q); }
      c=p3; }
    else if(s.t=='A'){ pt cen=s.p[0]; double r=s.p[1].x,a0=s.p[1].y,a1=s.p[2].x;
      int steps=std::max(8,int(std::fabs(a1-a0)*r/2)); for(int i=0;i<=steps;++i){
        double a=a0+(a1-a0)*i/steps; pt q{cen.x+r*std::cos(a),cen.y+r*std::sin(a)}; cur.push_back(q); }
      c=cur.back(); }
    else if(s.t=='Z'){ if(cur.size()) cur.push_back(st); flush(); c=st; }
  }
  flush(); return out;
}
value bounds(const path& P){ auto subs=flatten(P); double x0=1e30,y0=1e30,x1=-1e30,y1=-1e30; bool any=false;
  for(auto& s:subs) for(auto& q:s){ any=true; x0=std::min(x0,q.x); y0=std::min(y0,q.y); x1=std::max(x1,q.x); y1=std::max(y1,q.y); }
  if(!any) return rec({{"x",value(0.0)},{"y",value(0.0)},{"w",value(0.0)},{"h",value(0.0)}});
  return rec({{"x",value(x0)},{"y",value(y0)},{"w",value(x1-x0)},{"h",value(y1-y0)}}); }
bool contains(const path& P,double x,double y){ auto subs=flatten(P); bool in=false;
  for(auto& s:subs){ size_t n=s.size(); for(size_t i=0,j=n-1;i<n;j=i++){
    if((s[i].y>y)!=(s[j].y>y)){ double xint=(s[j].x-s[i].x)*(y-s[i].y)/(s[j].y-s[i].y)+s[i].x; if(x<xint) in=!in; } } }
  return in; }
double area(const path& P){ auto subs=flatten(P); double A=0;
  for(auto& s:subs){ double a=0; for(size_t i=0;i<s.size();++i){ auto& p=s[i]; auto& q=s[(i+1)%s.size()]; a+=p.x*q.y-q.x*p.y; } A+=std::fabs(a)/2; }
  return A; }
std::vector<uint8_t> raster(const path& P,int w,int h){ std::vector<uint8_t> px(size_t(w*h)*4,0); auto subs=flatten(P);
  for(int y=0;y<h;++y){ std::vector<double> xs;
    for(auto& s:subs){ size_t n=s.size(); for(size_t i=0,j=n-1;i<n;j=i++){
      double yi=s[i].y,yj=s[j].y; if((yi>y)!=(yj>y)) xs.push_back((s[j].x-s[i].x)*(y-yi)/(yj-yi)+s[i].x); } }
    std::sort(xs.begin(),xs.end());
    for(size_t k=0;k+1<xs.size();k+=2){ int xa=std::max(0,int(std::ceil(xs[k]))),xb=std::min(w-1,int(std::floor(xs[k+1])));
      for(int x=xa;x<=xb;++x){ size_t o=(size_t(y*w)+x)*4; px[o+3]=255; } } }
  return px; }
uint32_t crc_table[256]; bool crc_init=false;
uint32_t crc32(const uint8_t* d,size_t n){ if(!crc_init){ for(uint32_t i=0;i<256;++i){ uint32_t c=i; for(int k=0;k<8;++k) c=c&1?0xEDB88320^(c>>1):c>>1; crc_table[i]=c; } crc_init=true; }
  uint32_t c=0xFFFFFFFF; for(size_t i=0;i<n;++i) c=crc_table[(c^d[i])&0xFF]^(c>>8); return c^0xFFFFFFFF; }
void put32(std::string& s,uint32_t v){ s+=char(v>>24);s+=char(v>>16);s+=char(v>>8);s+=char(v); }
void chunk(std::string& out,const char* type,const std::string& data){ put32(out,uint32_t(data.size()));
  std::string td=type+data; out+=td; put32(out,crc32(reinterpret_cast<const uint8_t*>(td.data()),td.size())); }
std::string make_png(int w,int h,const std::vector<uint8_t>& px){
  std::string raw; for(int y=0;y<h;++y){ raw+=char(0); raw.append(reinterpret_cast<const char*>(px.data()+size_t(y*w)*4),size_t(w)*4); }
  uint32_t a=1,b=0; for(uint8_t c:raw){ a=(a+c)%65521; b=(b+a)%65521; } uint32_t adler=(b<<16)|a;
  std::string zs; zs+=char(0x78); zs+=char(0x01); size_t pos=0;
  while(pos<raw.size()){ size_t blk=std::min<size_t>(65535,raw.size()-pos); bool last=pos+blk>=raw.size();
    zs+=char(last?1:0); zs+=char(blk&0xFF); zs+=char(blk>>8); zs+=char(~blk&0xFF); zs+=char((~blk>>8)&0xFF); zs+=raw.substr(pos,blk); pos+=blk; }
  put32(zs,adler);
  std::string out="\x89PNG\r\n\x1a\n"; std::string ihdr; put32(ihdr,w); put32(ihdr,h); ihdr+=char(8); ihdr+=char(6); ihdr+=char(0);ihdr+=char(0);ihdr+=char(0);
  chunk(out,"IHDR",ihdr); chunk(out,"IDAT",zs); chunk(out,"IEND",""); return out;
}
value call(std::string_view m,const value* a,size_t n){
  if(m=="path_new") return ok({{"handle",value::box(std::make_shared<path>())}});
  path* P=n?H(a[0]):nullptr;
  if(m=="move_to"){ if(!P||n<3) return invalid("move_to: (h,x,y)"); P->s.push_back({'M',{{N(a,n,1),N(a,n,2)}}}); P->cur={N(a,n,1),N(a,n,2)}; P->start=P->cur; return ok(); }
  if(m=="line_to"){ if(!P||n<3) return invalid("line_to: (h,x,y)"); P->s.push_back({'L',{{N(a,n,1),N(a,n,2)}}}); P->cur={N(a,n,1),N(a,n,2)}; return ok(); }
  if(m=="cubic_to"){ if(!P||n<7) return invalid("cubic_to: (h,cx1,cy1,cx2,cy2,x,y)");
    P->s.push_back({'C',{{N(a,n,1),N(a,n,2)},{N(a,n,3),N(a,n,4)},{N(a,n,5),N(a,n,6)}}}); P->cur={N(a,n,5),N(a,n,6)}; return ok(); }
  if(m=="arc"){ if(!P||n<6) return invalid("arc: (h,cx,cy,r,a0,a1)");
    P->s.push_back({'A',{{N(a,n,1),N(a,n,2)},{N(a,n,3),0},{N(a,n,4),N(a,n,5)}}}); return ok(); }
  if(m=="close"){ if(!P) return invalid("close: (h)"); P->s.push_back({'Z',{}}); P->closed=true; return ok(); }
  if(m=="bounds"){ if(!P) return invalid("bounds: (h)"); return bounds(*P); }
  if(m=="contains"){ if(!P||n<3) return invalid("contains: (h,x,y)"); return value(contains(*P,N(a,n,1),N(a,n,2))); }
  if(m=="area"){ if(!P) return invalid("area: (h)"); return value(area(*P)); }
  if(m=="to_svg"){ if(!P) return invalid("to_svg: (h)"); std::string d;
    for(auto& s:P->s){ char b[160];
      if(s.t=='M') snprintf(b,sizeof b,"M%g %g ",s.p[0].x,s.p[0].y);
      else if(s.t=='L') snprintf(b,sizeof b,"L%g %g ",s.p[0].x,s.p[0].y);
      else if(s.t=='C') snprintf(b,sizeof b,"C%g %g %g %g %g %g ",s.p[0].x,s.p[0].y,s.p[1].x,s.p[1].y,s.p[2].x,s.p[2].y);
      else if(s.t=='A') snprintf(b,sizeof b,"A%g %g 0 0 1 %g %g ",s.p[1].x,s.p[1].x,s.p[2].y,s.p[2].y);
      else snprintf(b,sizeof b,"Z ");
      d+=b; }
    return value("<path d=\""+d+"\"/>"); }
  if(m=="rasterize"||m=="render_async"){ if(!P||n<3) return invalid(std::string(m)+": (h,w,h)");
    int w=int(N(a,n,1)),h=int(N(a,n,2)); if(w<=0||h<=0||w>8192||h>8192) return invalid("rasterize: bad size");
    auto px=raster(*P,w,h); value data=value::array(); for(auto c:px) data.push(value(double(c)));
    return rec({{"width",value(double(w))},{"height",value(double(h))},{"data",data}}); }
  if(m=="save_png"){ if(!granted("fs.write")) return require_grant("fs.write",m);
    if(!P||n<4) return invalid("save_png: (h,w,h,path)"); int w=int(N(a,n,1)),h=int(N(a,n,2));
    if(w<=0||h<=0||w>8192||h>8192) return invalid("save_png: bad size");
    auto px=raster(*P,w,h); std::string png=make_png(w,h,px);
    if(!write_file(a[3].as_str(),png)) return errno_fail("save_png "+a[3].as_str());
    return ok({{"bytes",value(double(png.size()))}}); }
  return unsupported(m);
}
} // namespace
void cppux_sys_register_gfx(cppux::sys::facade& fx){
  fx.add({"portable",[]{return true;},call,nullptr,[]{return rec({{"fill",value("even-odd scanline")},{"png",value("stored deflate")}});}});
}
