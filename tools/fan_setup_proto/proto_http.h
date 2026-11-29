// One HTTPS request at a time. Device: esp_http_client with the built-in CA bundle.
// Host tests: a plain socket client that talks to the fake cloud.
#pragma once
#include <stddef.h>
#include <string>
#include <utility>
#include <vector>

namespace proto {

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

struct HttpRequest {
  const char* method = "GET";
  std::string url;
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
  bool hasBody = false;
  int timeoutMs = 15000;
};

enum { PROTO_HTTP_NO_CONNECTION = -1, PROTO_HTTP_TIMEOUT = -2 };

// Returns the HTTP status, or one of the negative codes. Never follows redirects.
int httpPerform(const HttpRequest& req, HttpSink& sink);

// Collects a small body (cut at maxBytes) and, optionally, cookies.
class CookieJar;
struct BodySink : HttpSink {
  explicit BodySink(size_t maxBytes = 4096, CookieJar* jar = nullptr, const std::string& host = "")
      : limit(maxBytes), cookies(jar), requestHost(host) {}
  void header(const char* name, const char* value) override;
  void data(const char* bytes, size_t len) override;
  size_t limit;
  CookieJar* cookies;
  std::string requestHost, body, location;
  bool truncated = false;  // the answer was longer than maxBytes
};

class CookieJar {
 public:
  // host is the host the response came from.
  void setFromHeader(const std::string& host, const char* setCookieValue);
  // Cookies that a browser would send to host, then the extra ones (extra wins on equal names).
  std::string headerFor(const std::string& host, const std::vector<std::pair<std::string, std::string>>& extra) const;
  bool get(const std::string& name, std::string& value) const;
  void clear();
  size_t size() const { return items_.size(); }

 private:
  struct Cookie {
    std::string name, value, domain;
    bool hostOnly;
  };
  std::vector<Cookie> items_;
};

std::string urlEncode(const std::string& s);
// "https://host[:port]/path?query" -> host (lower case) and the rest starting with '/'.
bool splitUrl(const std::string& url, std::string& host, std::string& pathAndQuery);
// Resolves a Location header against the URL it came from.
std::string resolveUrl(const std::string& base, const std::string& location);
bool equalsIgnoreCase(const char* a, const char* b);

}  // namespace proto
