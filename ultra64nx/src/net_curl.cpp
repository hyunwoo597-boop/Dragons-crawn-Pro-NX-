#include <algorithm>
#include <curl/curl.h>
#include "net.hpp"
std::string net_ca();      // 믿을 인증 기관 목록 파일
namespace {
struct Sink { Bytes out; size_t cap; const std::atomic<bool>& stop; const Progress& p; };
size_t put(char* d, size_t a, size_t n, void* u) { Sink& s = *static_cast<Sink*>(u); n *= a; if (s.out.size() + n > s.cap) return 0; s.out.insert(s.out.end(), d, d + n); return n; }
int tick(void* u, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) { Sink& s = *static_cast<Sink*>(u); if (s.p && total > 0) s.p(std::min(1.f, float(now) / total)); return s.stop; }
CURLcode once(const std::string& url, Sink& s, const std::string& ca, long& http) {
    CURL* c = curl_easy_init(); if (!c) return CURLE_FAILED_INIT; s.out.clear(); auto set = [&](CURLoption o, auto v) { curl_easy_setopt(c, o, v); };
    set(CURLOPT_URL, url.c_str()); set(CURLOPT_PROTOCOLS, long(CURLPROTO_HTTPS)); set(CURLOPT_REDIR_PROTOCOLS, long(CURLPROTO_HTTPS)); set(CURLOPT_FOLLOWLOCATION, 1L); set(CURLOPT_MAXREDIRS, 3L); set(CURLOPT_FAILONERROR, 1L); set(CURLOPT_NOSIGNAL, 1L); set(CURLOPT_USERAGENT, "Ultra64NX"); set(CURLOPT_HTTP_VERSION, long(CURL_HTTP_VERSION_1_1));
    set(CURLOPT_SSL_VERIFYPEER, 1L); set(CURLOPT_SSL_VERIFYHOST, 2L); if (!ca.empty()) set(CURLOPT_CAINFO, ca.c_str()); set(CURLOPT_CONNECTTIMEOUT, 15L); set(CURLOPT_LOW_SPEED_LIMIT, 500L); set(CURLOPT_LOW_SPEED_TIME, 25L); set(CURLOPT_BUFFERSIZE, 0x20000L);
    set(CURLOPT_WRITEFUNCTION, put); set(CURLOPT_WRITEDATA, &s); set(CURLOPT_XFERINFOFUNCTION, tick); set(CURLOPT_XFERINFODATA, &s); set(CURLOPT_NOPROGRESS, 0L); const CURLcode r = curl_easy_perform(c); curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http); curl_easy_cleanup(c); return r;
}
}
void net_open() { if (curl_global_init(CURL_GLOBAL_DEFAULT)) throw Fail("인터넷 기능을 켜지 못했습니다."); }
void net_close() { curl_global_cleanup(); }
Bytes http_get(const std::string& url, size_t cap, const std::atomic<bool>& stop, const Progress& p) {
    Sink s{{}, cap, stop, p}; long http = 0; auto cert = [](CURLcode r) { return r == CURLE_PEER_FAILED_VERIFICATION || r == CURLE_SSL_CONNECT_ERROR || r == CURLE_SSL_CACERT_BADFILE || r == CURLE_SSL_CERTPROBLEM; };
    CURLcode r = once(url, s, net_ca(), http); if (cert(r) && !stop) r = once(url, s, "", http); if (r == CURLE_OK) return std::move(s.out);       // 두 번째는 기기에 들어 있는 인증 기관으로. 어느 쪽이든 확인 없이 받지는 않는다
    if (stop) throw Fail("멈췄습니다"); const std::string n = " (" + std::to_string(int(r)) + (http ? ", " + std::to_string(http) : "") + ")"; if (cert(r)) throw Fail("보안 연결을 확인하지 못했습니다" + n + ".\n스위치의 날짜와 시간이 맞는지 확인해 주세요."); if (http == 404) throw Fail("업데이트 서버에 파일이 없습니다" + n + "."); throw Fail("업데이트 서버에 연결하지 못했습니다" + n + ".\n인터넷 연결을 확인해 주세요.");
}
