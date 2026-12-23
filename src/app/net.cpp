#include "app/net.h"

#include <3ds.h>
#include <curl/curl.h>
#include <malloc.h>

#include <cstdio>
#include <cstring>

#include "core/version.h"

extern "C" const char pif_cacert[];      // build/.../cacert.o (Makefile)
extern "C" const char pif_cacert_end[];  // one past the bundle

namespace pif::app::net {

namespace {

constexpr u32 kSocBufferSize = 0x100000;
u32* g_soc_buffer = nullptr;
int g_soc_users = 0;
LightLock g_lock;
bool g_lock_ready = false;
bool g_curl_ready = false;

void lock() {
  if (!g_lock_ready) {
    LightLock_Init(&g_lock);
    g_lock_ready = true;
  }
  LightLock_Lock(&g_lock);
}

void setup(CURL* c, const char* url, char* errbuf) {
  static char agent[64];
  std::snprintf(agent, sizeof agent, "pif3ds/%s", kAppVersion);
  curl_blob ca;
  ca.data = const_cast<char*>(pif_cacert);
  ca.len = static_cast<size_t>(pif_cacert_end - pif_cacert);
  ca.flags = CURL_BLOB_NOCOPY;
  curl_easy_setopt(c, CURLOPT_URL, url);
  curl_easy_setopt(c, CURLOPT_USERAGENT, agent);
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(c, CURLOPT_MAXREDIRS, 8L);
  curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
  curl_easy_setopt(c, CURLOPT_CAINFO_BLOB, &ca);  // curl copies the struct; NOCOPY: the bundle stays in .rodata
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
  // Slower than 1 KB/s for 30 s counts as a dead connection.
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1024L);
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_BUFFERSIZE, 64L * 1024);
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
  errbuf[0] = '\0';
}

std::string describe(CURL* c, CURLcode rc, const char* errbuf) {
  long status = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  if (rc == CURLE_OK && status >= 400) return "the server answered " + std::to_string(status);
  return errbuf[0] ? std::string(errbuf) : std::string(curl_easy_strerror(rc));
}

struct Sink {
  std::string* body = nullptr;
  size_t max = 0;
  std::FILE* file = nullptr;
  bool too_big = false;
  Progress cb = nullptr;
  void* ctx = nullptr;
};

size_t on_data(char* p, size_t size, size_t n, void* user) {
  Sink* s = static_cast<Sink*>(user);
  const size_t bytes = size * n;
  if (s->body) {
    if (s->body->size() + bytes > s->max) {
      s->too_big = true;
      return 0;
    }
    s->body->append(p, bytes);
    return bytes;
  }
  return std::fwrite(p, 1, bytes, s->file);
}

int on_progress(void* user, curl_off_t total, curl_off_t got, curl_off_t, curl_off_t) {
  Sink* s = static_cast<Sink*>(user);
  if (!s->cb) return 0;
  return s->cb(static_cast<uint64_t>(got), static_cast<uint64_t>(total), s->ctx) ? 0 : 1;
}

}  // namespace

bool begin() {
  lock();
  bool ok = true;
  if (g_soc_users == 0) {
    g_soc_buffer = static_cast<u32*>(memalign(0x1000, kSocBufferSize));
    ok = g_soc_buffer && R_SUCCEEDED(socInit(g_soc_buffer, kSocBufferSize));
    if (!ok) {
      free(g_soc_buffer);
      g_soc_buffer = nullptr;
    }
  }
  if (ok && !g_curl_ready) g_curl_ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
  if (ok) ++g_soc_users;
  LightLock_Unlock(&g_lock);
  return ok;
}

void end() {
  lock();
  if (g_soc_users > 0 && --g_soc_users == 0) {
    socExit();
    free(g_soc_buffer);
    g_soc_buffer = nullptr;
  }
  LightLock_Unlock(&g_lock);
}

bool get(const char* url, std::string* body, size_t max_bytes, std::string* err) {
  CURL* c = curl_easy_init();
  if (!c) {
    *err = "out of memory";
    return false;
  }
  char errbuf[CURL_ERROR_SIZE];
  setup(c, url, errbuf);
  Sink s;
  body->clear();
  s.body = body;
  s.max = max_bytes;
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &s);
  curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L);
  const CURLcode rc = curl_easy_perform(c);
  long status = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  const bool ok = rc == CURLE_OK && status == 200;
  if (!ok) *err = s.too_big ? std::string("the answer was too large") : describe(c, rc, errbuf);
  curl_easy_cleanup(c);
  return ok;
}

bool download(const char* url, const char* path, Progress cb, void* ctx, std::string* err) {
  std::FILE* f = std::fopen(path, "wb");
  if (!f) {
    *err = std::string("cannot write ") + path;
    return false;
  }
  static char filebuf[64 * 1024];
  std::setvbuf(f, filebuf, _IOFBF, sizeof filebuf);
  CURL* c = curl_easy_init();
  if (!c) {
    std::fclose(f);
    *err = "out of memory";
    return false;
  }
  char errbuf[CURL_ERROR_SIZE];
  setup(c, url, errbuf);
  Sink s;
  s.file = f;
  s.cb = cb;
  s.ctx = ctx;
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &s);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
  curl_easy_setopt(c, CURLOPT_XFERINFODATA, &s);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  const CURLcode rc = curl_easy_perform(c);
  long status = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  bool ok = rc == CURLE_OK && status == 200;
  if (!ok) *err = rc == CURLE_ABORTED_BY_CALLBACK ? std::string("cancelled") : describe(c, rc, errbuf);
  curl_easy_cleanup(c);
  if (std::fclose(f) != 0 && ok) {
    ok = false;
    *err = std::string("cannot write ") + path + " (is the SD card full?)";
  }
  return ok;
}

}  // namespace pif::app::net
