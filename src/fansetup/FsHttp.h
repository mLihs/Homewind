// One HTTPS request at a time. Device: esp_http_client with the built-in CA bundle.
// Host tests: a plain socket client that talks to the fake cloud.
#pragma once
#include <stddef.h>

#include "FsBuf.h"

namespace fansetup {

struct HttpSink {
  virtual ~HttpSink() {}
  virtual void header(const char* name, const char* value) {
    (void)name;
    (void)value;
  }
  // Called once before the first body bytes.
  virtual void status(int code) { (void)code; }
  virtual void data(const char* bytes, size_t len) {
    (void)bytes;
    (void)len;
  }
};

struct HttpHeader {
  const char* name;
  const char* value;
};

struct HttpRequest {
  static const size_t kMaxHeaders = 8;
  const char* method = "GET";
  const char* url = "";
  HttpHeader headers[kMaxHeaders];
  size_t headerCount = 0;
  const char* body = nullptr;
  size_t bodyLen = 0;
  bool hasBody = false;
  int timeoutMs = 15000;
  void addHeader(const char* name, const char* value) {
    if (headerCount < kMaxHeaders) headers[headerCount++] = {name, value};
  }
};

enum { HTTP_NO_CONNECTION = -1, HTTP_TIMEOUT = -2, HTTP_UNREADABLE = -3 };

// Returns the HTTP status, or one of the negative codes. Never follows redirects.
int httpPerform(const HttpRequest& req, HttpSink& sink);

class CookieJar {
 public:
  static const size_t kMaxCookies = 24;
  static const size_t kNameMax = 64;
  static const size_t kValueMax = 1024;
  static const size_t kDomainMax = 96;

  // host is the host the response came from.
  void setFromHeader(const char* host, const char* setCookieValue);
  struct Extra {
    const char* name;
    const char* value;
  };
  // Cookies that a browser would send to host, then the extra ones (extra wins on equal names).
  void headerFor(const char* host, const Extra* extra, size_t extraCount, Buf& out) const;
  bool get(const char* name, Buf& value) const;
  void clear();
  size_t size() const { return count_; }
  // A cookie did not fit (too long or too many) and was dropped.
  bool overflow() const { return overflow_; }

 private:
  struct Cookie {
    char name[kNameMax];
    char value[kValueMax];
    char domain[kDomainMax];
    bool hostOnly;
  };
  void removeAt(size_t k);
  Cookie items_[kMaxCookies];
  size_t count_ = 0;
  bool overflow_ = false;
};

// Collects a small body (cut at the buffer's capacity) and, optionally, cookies and Location.
struct BodySink : HttpSink {
  BodySink(Buf& bodyBuf, Buf& locationBuf, CookieJar* jar = nullptr, const char* host = "")
      : body(bodyBuf), location(locationBuf), cookies(jar), requestHost(host) {
    body.clear();
    location.clear();
  }
  void header(const char* name, const char* value) override;
  void data(const char* bytes, size_t len) override;
  Buf& body;
  Buf& location;
  CookieJar* cookies;
  const char* requestHost;
  bool truncated = false;  // the answer was longer than the buffer
};

// "https://host[:port]/path?query" -> host (lower case) and the rest starting with '/'.
bool splitUrl(const char* url, Buf& host, Buf& pathAndQuery);
bool urlHost(const char* url, Buf& host);
// Resolves a Location header against the URL it came from.
void resolveUrl(const char* base, const char* location, Buf& out);

}  // namespace fansetup
