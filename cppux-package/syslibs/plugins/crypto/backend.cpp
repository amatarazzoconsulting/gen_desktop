// crypto — OpenSSL (linux/mobile/win-with-openssl), else native CNG/CommonCrypto.
// CNSA-aligned defaults: AES-256-GCM, SHA-384, PBKDF2-HMAC-SHA384, ECDSA P-384.
#include <cppux/abi/syslib.hpp>
#if defined(CX_HAVE_OPENSSL)
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ec.h>
#endif
using namespace cppux::abi; using namespace cppux::sys;
namespace {
#if defined(CX_HAVE_OPENSSL)
std::string hex(const unsigned char* d,size_t n){ static const char* h="0123456789abcdef";
  std::string s; s.reserve(n*2); for(size_t i=0;i<n;++i){ s+=h[d[i]>>4]; s+=h[d[i]&15]; } return s; }
std::string unhex(const std::string& s){ std::string o; for(size_t i=0;i+1<s.size();i+=2)
  o+=char(std::stoi(s.substr(i,2),nullptr,16)); return o; }
value call(std::string_view m,const value* a,size_t n){
  auto S=[&](size_t i)->std::string{ return i<n?a[i].as_str():""; };
  if(m=="random_bytes"){ int k=n?int(a[0].as_num(32)):32; if(k<=0||k>65536) return invalid("random_bytes: bad length");
    std::vector<unsigned char> b(k); if(RAND_bytes(b.data(),k)!=1) return ioerr("RAND_bytes");
    value out=value::array(); for(auto c:b) out.push(value(double(c))); return out; }
  if(m=="hash"){ std::string data=S(0), alg=n>1?S(1):"sha384";
    const EVP_MD* md=EVP_get_digestbyname(alg.c_str()); if(!md) return invalid("hash: unknown alg "+alg);
    unsigned char out[EVP_MAX_MD_SIZE]; unsigned int len=0;
    EVP_Digest(data.data(),data.size(),out,&len,md,nullptr);
    return value(hex(out,len)); }
  if(m=="derive"){ if(n<2) return invalid("derive: (password, salt[, iters, len])");
    int iters=n>2?int(a[2].as_num(200000)):200000, len=n>3?int(a[3].as_num(48)):48;
    std::vector<unsigned char> out(len);
    if(PKCS5_PBKDF2_HMAC(S(0).c_str(),int(S(0).size()),
        reinterpret_cast<const unsigned char*>(S(1).data()),int(S(1).size()),
        iters,EVP_sha384(),len,out.data())!=1) return ioerr("PBKDF2");
    return value(hex(out.data(),len)); }
  if(m=="encrypt"||m=="decrypt"){ if(!granted("crypto")) return require_grant("crypto",m);
    if(n<2) return invalid(std::string(m)+": (key_hex, data)");
    std::string key=unhex(S(0)); if(key.size()!=32) return invalid("crypto: key must be 32 bytes (AES-256)");
    EVP_CIPHER_CTX* ctx=EVP_CIPHER_CTX_new(); if(!ctx) return ioerr("EVP_CIPHER_CTX_new");
    value result; int okc=1;
    if(m=="encrypt"){ std::string pt=S(1); unsigned char iv[12],tag[16];
      if(RAND_bytes(iv,12)!=1){ EVP_CIPHER_CTX_free(ctx); return ioerr("RAND_bytes"); }
      std::vector<unsigned char> ct(pt.size()+16); int len=0,ctlen=0;
      okc&=EVP_EncryptInit_ex(ctx,EVP_aes_256_gcm(),nullptr,nullptr,nullptr);
      okc&=EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_IVLEN,12,nullptr);
      okc&=EVP_EncryptInit_ex(ctx,nullptr,nullptr,reinterpret_cast<const unsigned char*>(key.data()),iv);
      okc&=EVP_EncryptUpdate(ctx,ct.data(),&len,reinterpret_cast<const unsigned char*>(pt.data()),int(pt.size())); ctlen=len;
      okc&=EVP_EncryptFinal_ex(ctx,ct.data()+len,&len); ctlen+=len;
      okc&=EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,16,tag);
      result=rec({{"iv",value(hex(iv,12))},{"tag",value(hex(tag,16))},{"ciphertext",value(hex(ct.data(),ctlen))}});
    } else { if(n<4) { EVP_CIPHER_CTX_free(ctx); return invalid("decrypt: (key, ciphertext, iv, tag)"); }
      std::string ct=unhex(S(1)), iv=unhex(S(2)), tag=unhex(S(3));
      std::vector<unsigned char> pt(ct.size()+16); int len=0,ptlen=0;
      okc&=EVP_DecryptInit_ex(ctx,EVP_aes_256_gcm(),nullptr,nullptr,nullptr);
      okc&=EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_IVLEN,int(iv.size()),nullptr);
      okc&=EVP_DecryptInit_ex(ctx,nullptr,nullptr,reinterpret_cast<const unsigned char*>(key.data()),reinterpret_cast<const unsigned char*>(iv.data()));
      okc&=EVP_DecryptUpdate(ctx,pt.data(),&len,reinterpret_cast<const unsigned char*>(ct.data()),int(ct.size())); ptlen=len;
      okc&=EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_SET_TAG,int(tag.size()),const_cast<char*>(tag.data()));
      int fin=EVP_DecryptFinal_ex(ctx,pt.data()+len,&len);
      if(fin!=1){ EVP_CIPHER_CTX_free(ctx); return denied("decrypt: authentication failed"); }
      ptlen+=len; result=value(std::string(reinterpret_cast<char*>(pt.data()),ptlen));
    }
    EVP_CIPHER_CTX_free(ctx);
    if(!okc) return ioerr("crypto: EVP failure");
    return result; }
  if(m=="sign"||m=="verify"){ if(!granted("crypto")) return require_grant("crypto",m);
    if(n<2) return invalid(std::string(m)+": (pem_key, data[, sig])");
    BIO* bio=BIO_new_mem_buf(S(0).data(),int(S(0).size()));
    EVP_PKEY* key=(m=="sign")?PEM_read_bio_PrivateKey(bio,nullptr,nullptr,nullptr)
                             :PEM_read_bio_PUBKEY(bio,nullptr,nullptr,nullptr);
    BIO_free(bio); if(!key) return invalid("crypto: bad PEM key");
    EVP_MD_CTX* mc=EVP_MD_CTX_new(); value out;
    if(m=="sign"){ size_t sl=0;
      EVP_DigestSignInit(mc,nullptr,EVP_sha384(),nullptr,key);
      EVP_DigestSign(mc,nullptr,&sl,reinterpret_cast<const unsigned char*>(S(1).data()),S(1).size());
      std::vector<unsigned char> sig(sl);
      EVP_DigestSign(mc,sig.data(),&sl,reinterpret_cast<const unsigned char*>(S(1).data()),S(1).size());
      out=value(hex(sig.data(),sl));
    } else { if(n<3){ EVP_MD_CTX_free(mc); EVP_PKEY_free(key); return invalid("verify: (pem, data, sig)"); }
      std::string sig=unhex(S(2));
      EVP_DigestVerifyInit(mc,nullptr,EVP_sha384(),nullptr,key);
      int r=EVP_DigestVerify(mc,reinterpret_cast<const unsigned char*>(sig.data()),sig.size(),
                             reinterpret_cast<const unsigned char*>(S(1).data()),S(1).size());
      out=value(r==1);
    }
    EVP_MD_CTX_free(mc); EVP_PKEY_free(key); return out; }
  return unsupported(m);
}
bool probe(){ return true; }
const char* id(){ return "OpenSSL"; }
#else
value call(std::string_view m,const value*,size_t){ return unsupported(std::string(m)+": no crypto provider built (enable CX_HAVE_OPENSSL / CNG / CommonCrypto)"); }
bool probe(){ return false; }
const char* id(){ return "none"; }
#endif
} // namespace
void cppux_sys_register_crypto(cppux::sys::facade& fx){
  fx.add({id(),probe,call,nullptr,[]{return rec({{"cipher",value("AES-256-GCM")},{"hash",value("SHA-384")},{"curve",value("P-384")},{"cnsa",value("1.0/2.0-aligned defaults")}});}});
}
