#pragma once
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>

namespace cppux::text {

struct utf8_char { char32_t cp; uint32_t offset; uint8_t len; };

inline std::vector<utf8_char> utf8_index(std::string_view s) {
  std::vector<utf8_char> out; out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    unsigned char c = (unsigned char)s[i];
    char32_t cp; uint8_t n;
    if      (c < 0x80) { cp = c;        n = 1; }
    else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
    else if ((c >> 4) == 14){ cp = c & 0x0F; n = 3; }
    else if ((c >> 3) == 30){ cp = c & 0x07; n = 4; }
    else { cp = 0xFFFD; n = 1; }
    if (i + n > s.size()) { cp = 0xFFFD; n = uint8_t(s.size() - i); }
    for (uint8_t k = 1; k < n; ++k) {
      unsigned char cc = (unsigned char)s[i+k];
      if ((cc >> 6) != 2) { cp = 0xFFFD; n = 1; break; }
      cp = (cp << 6) | (cc & 0x3F);
    }
    out.push_back({cp, (uint32_t)i, n});
    i += n;
  }
  return out;
}

inline std::string utf8_encode(char32_t cp) {
  std::string o;
  if      (cp < 0x80)   o += char(cp);
  else if (cp < 0x800) { o += char(0xC0|(cp>>6));  o += char(0x80|(cp&0x3F)); }
  else if (cp < 0x10000){o += char(0xE0|(cp>>12)); o += char(0x80|((cp>>6)&0x3F)); o += char(0x80|(cp&0x3F)); }
  else { o += char(0xF0|(cp>>18)); o += char(0x80|((cp>>12)&0x3F));
         o += char(0x80|((cp>>6)&0x3F)); o += char(0x80|(cp&0x3F)); }
  return o;
}

inline bool is_space(char32_t c){ return c==' '||c=='\t'||c==0x00A0||c==0x2000||c==0x3000; }
inline bool is_break_after(char32_t c){ return is_space(c)||c=='-'||c==0x2010||c==0x2014||c=='/'; }
inline bool is_cjk(char32_t c){
  return (c>=0x3040&&c<=0x30FF)||(c>=0x3400&&c<=0x4DBF)||(c>=0x4E00&&c<=0x9FFF)||
         (c>=0xF900&&c<=0xFAFF)||(c>=0xAC00&&c<=0xD7AF);
}
inline bool is_rtl(char32_t c){
  return (c>=0x0590&&c<=0x08FF)||(c>=0xFB1D&&c<=0xFDFF)||(c>=0xFE70&&c<=0xFEFF);
}
inline bool is_punctuation(char32_t c){
  return c=='.'||c==','||c==';'||c==':'||c=='!'||c=='?'||c=='\''||c=='"'||
         c==0x2018||c==0x2019||c==0x201C||c==0x201D||c=='-'||c==0x2013;
}

} // namespace cppux::text
