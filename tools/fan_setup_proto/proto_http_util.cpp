#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "proto_crypto.h"
#include "proto_http.h"

namespace proto {

bool equalsIgnoreCase(const char* a, const char* b) {
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    a++;
    b++;
  }
  return *a == *b;
}

static std::string lower(std::string s) {
  for (size_t k = 0; k < s.size(); k++) s[k] = (char)tolower((unsigned char)s[k]);
  return s;
}

static std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
  return s.substr(a, b - a);
}

std::string urlEncode(const std::string& s) {
  static const char hex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(s.size() * 3 / 2 + 4);
  for (size_t k = 0; k < s.size(); k++) {
    unsigned char c = (unsigned char)s[k];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

bool splitUrl(const std::string& urlIn, std::string& host, std::string& pathAndQuery) {
  std::string url = urlIn.substr(0, urlIn.find('#'));
  size_t p = url.find("://");
  if (p == std::string::npos || url.find_first_of("/?") < p) return false;
  size_t start = p + 3;
  size_t end = url.find_first_of("/?", start);
  host = lower(url.substr(start, end == std::string::npos ? std::string::npos : end - start));
  if (host.find('@') != std::string::npos) return false;  // no user info in URLs we follow
  size_t colon = host.find(':');
  if (colon != std::string::npos) host.resize(colon);
  if (end == std::string::npos) {
    pathAndQuery = "/";
  } else if (url[end] == '?') {
    pathAndQuery = "/" + url.substr(end);
  } else {
    pathAndQuery = url.substr(end);
  }
  return !host.empty();
}

std::string resolveUrl(const std::string& base, const std::string& locationIn) {
  const std::string location = locationIn.substr(0, locationIn.find('#'));
  // Absolute only if the scheme comes before any '/' or '?': "/a?next=https://x" is a path.
  size_t scheme = location.find("://");
  if (scheme != std::string::npos && location.find_first_of("/?") > scheme) return location;
  size_t p = base.find("://");
  if (p == std::string::npos) return location;
  if (location.compare(0, 2, "//") == 0) return base.substr(0, p + 1) + location;
  size_t hostEnd = base.find_first_of("/?#", p + 3);
  const std::string origin = base.substr(0, hostEnd);
  if (!location.empty() && location[0] == '/') return origin + location;
  std::string path = hostEnd == std::string::npos || base[hostEnd] != '/' ? "/" : base.substr(hostEnd);
  path.resize(path.find_first_of("?#") == std::string::npos ? path.size() : path.find_first_of("?#"));
  if (location.empty()) return origin + path;
  if (location[0] == '?') return origin + path + location;  // same path, new query
  return origin + path.substr(0, path.rfind('/') + 1) + location;
}

void BodySink::header(const char* name, const char* value) {
  if (cookies && equalsIgnoreCase(name, "Set-Cookie")) cookies->setFromHeader(requestHost, value);
  if (equalsIgnoreCase(name, "Location")) location = value;
}

void BodySink::data(const char* bytes, size_t len) {
  size_t room = limit - body.size();
  if (len > room) {
    truncated = true;
    len = room;
  }
  body.append(bytes, len);
}

static bool domainMatches(const std::string& host, const std::string& domain) {
  if (host == domain) return true;
  return host.size() > domain.size() && host.compare(host.size() - domain.size(), domain.size(), domain) == 0 &&
         host[host.size() - domain.size() - 1] == '.';
}

void CookieJar::setFromHeader(const std::string& hostIn, const char* raw) {
  const std::string host = lower(hostIn);
  std::string s(raw);
  size_t semi = s.find(';');
  std::string pair = trim(s.substr(0, semi));
  size_t eq = pair.find('=');
  if (eq == std::string::npos || eq == 0) return;
  Cookie c;
  c.name = trim(pair.substr(0, eq));
  c.value = trim(pair.substr(eq + 1));
  c.domain = host;
  c.hostOnly = true;
  bool expired = false;
  while (semi != std::string::npos) {
    size_t next = s.find(';', semi + 1);
    std::string attr = trim(s.substr(semi + 1, next == std::string::npos ? std::string::npos : next - semi - 1));
    semi = next;
    size_t aeq = attr.find('=');
    std::string key = lower(trim(attr.substr(0, aeq)));
    std::string val = aeq == std::string::npos ? "" : trim(attr.substr(aeq + 1));
    if (key == "domain" && !val.empty()) {
      if (val[0] == '.') val.erase(0, 1);
      val = lower(val);
      // A server may only set cookies for its own domain or a parent, and not for a bare TLD.
      if (!domainMatches(host, val) || val.find('.') == std::string::npos) return;
      c.domain = val;
      c.hostOnly = false;
    } else if (key == "max-age") {
      char* endp = nullptr;
      long age = strtol(val.c_str(), &endp, 10);
      if (endp != val.c_str() && age <= 0) expired = true;
    } else if (key == "expires") {
      // Good enough for "delete this cookie": a four-digit year in the past.
      for (size_t k = 0; k + 4 <= val.size(); k++) {
        if (isdigit((unsigned char)val[k]) && isdigit((unsigned char)val[k + 1]) && isdigit((unsigned char)val[k + 2]) &&
            isdigit((unsigned char)val[k + 3]) && (k + 4 == val.size() || !isdigit((unsigned char)val[k + 4])) &&
            (k == 0 || !isdigit((unsigned char)val[k - 1]))) {
          if (atoi(val.substr(k, 4).c_str()) < 2020) expired = true;
          break;
        }
      }
    }
  }
  for (size_t k = 0; k < items_.size(); k++) {
    if (items_[k].name == c.name && items_[k].domain == c.domain && items_[k].hostOnly == c.hostOnly) {
      wipe(items_[k].value);
      items_.erase(items_.begin() + (long)k);
      break;
    }
  }
  if (!expired) items_.push_back(c);
}

std::string CookieJar::headerFor(const std::string& hostIn, const std::vector<std::pair<std::string, std::string>>& extra) const {
  const std::string host = lower(hostIn);
  std::string out;
  for (size_t k = 0; k < items_.size(); k++) {
    const Cookie& c = items_[k];
    if (c.hostOnly ? host != c.domain : !domainMatches(host, c.domain)) continue;
    bool overridden = false;
    for (size_t e = 0; e < extra.size(); e++) overridden = overridden || extra[e].first == c.name;
    if (overridden) continue;
    if (!out.empty()) out += "; ";
    out += c.name + "=" + c.value;
  }
  for (size_t e = 0; e < extra.size(); e++) {
    if (!out.empty()) out += "; ";
    out += extra[e].first + "=" + extra[e].second;
  }
  return out;
}

bool CookieJar::get(const std::string& name, std::string& value) const {
  for (size_t k = items_.size(); k-- > 0;) {
    if (items_[k].name == name) {
      value = items_[k].value;
      return true;
    }
  }
  return false;
}

void CookieJar::clear() {
  for (size_t k = 0; k < items_.size(); k++) wipe(items_[k].value);
  items_.clear();
}

}  // namespace proto
