#include "FsHttp.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace fansetup {

static const size_t npos = (size_t)-1;

static size_t findStr(const char* s, size_t n, const char* needle) {
  const size_t m = strlen(needle);
  for (size_t k = 0; k + m <= n; k++) {
    if (memcmp(s + k, needle, m) == 0) return k;
  }
  return npos;
}

static size_t findFirstOf(const char* s, size_t from, size_t n, const char* set) {
  for (size_t k = from; k < n; k++) {
    if (strchr(set, s[k])) return k;
  }
  return npos;
}

static size_t cutAt(const char* s, char c) {
  const char* hit = strchr(s, c);
  return hit ? (size_t)(hit - s) : strlen(s);
}

bool splitUrl(const char* urlIn, Buf& host, Buf& pathAndQuery) {
  host.clear();
  pathAndQuery.clear();
  const size_t n = cutAt(urlIn, '#');
  const size_t p = findStr(urlIn, n, "://");
  if (p == npos) return false;
  const size_t early = findFirstOf(urlIn, 0, n, "/?");
  if (early != npos && early < p) return false;
  const size_t start = p + 3;
  size_t end = findFirstOf(urlIn, start, n, "/?");
  const size_t hostEnd = end == npos ? n : end;
  for (size_t k = start; k < hostEnd; k++) {
    if (urlIn[k] == '@') return false;  // no user info in URLs we follow
    if (urlIn[k] == ':') break;
    host.add((char)tolower((unsigned char)urlIn[k]));
  }
  if (end == npos) {
    pathAndQuery.add('/');
  } else {
    if (urlIn[end] == '?') pathAndQuery.add('/');
    pathAndQuery.add(urlIn + end, n - end);
  }
  return !host.empty() && !host.overflow() && !pathAndQuery.overflow();
}

bool urlHost(const char* url, Buf& host) {
  Fixed<2> ignored;
  splitUrl(url, host, ignored);  // the rest may not fit; only the host counts here
  return !host.empty() && !host.overflow();
}

void resolveUrl(const char* base, const char* locIn, Buf& out) {
  out.clear();
  const size_t ln = cutAt(locIn, '#');
  // Absolute only if the scheme comes before any '/' or '?': "/a?next=https://x" is a path.
  const size_t scheme = findStr(locIn, ln, "://");
  if (scheme != npos) {
    const size_t first = findFirstOf(locIn, 0, ln, "/?");
    if (first == npos || first > scheme) {
      out.add(locIn, ln);
      return;
    }
  }
  const size_t bn = strlen(base);
  const size_t p = findStr(base, bn, "://");
  if (p == npos) {
    out.add(locIn, ln);
    return;
  }
  if (ln >= 2 && locIn[0] == '/' && locIn[1] == '/') {
    out.add(base, p + 1).add(locIn, ln);
    return;
  }
  size_t hostEnd = findFirstOf(base, p + 3, bn, "/?#");
  out.add(base, hostEnd == npos ? bn : hostEnd);  // origin
  if (ln && locIn[0] == '/') {
    out.add(locIn, ln);
    return;
  }
  const char* path = "/";
  size_t pathLen = 1;
  if (hostEnd != npos && base[hostEnd] == '/') {
    path = base + hostEnd;
    const size_t q = findFirstOf(path, 0, bn - hostEnd, "?#");
    pathLen = q == npos ? bn - hostEnd : q;
  }
  if (ln == 0) {
    out.add(path, pathLen);
  } else if (locIn[0] == '?') {
    out.add(path, pathLen).add(locIn, ln);  // same path, new query
  } else {
    size_t slash = pathLen;
    while (slash > 0 && path[slash - 1] != '/') slash--;
    out.add(path, slash).add(locIn, ln);
  }
}

void BodySink::header(const char* name, const char* value) {
  if (cookies && equalsIgnoreCase(name, "Set-Cookie")) cookies->setFromHeader(requestHost, value);
  if (equalsIgnoreCase(name, "Location")) {
    location.set(value);
    if (location.overflow()) location.clear();  // never follow a cut address
  }
}

void BodySink::data(const char* bytes, size_t len) {
  body.add(bytes, len);
  if (body.overflow()) truncated = true;
}

static bool domainMatches(const char* host, const char* domain) {
  const size_t h = strlen(host), d = strlen(domain);
  if (h == d) return strcmp(host, domain) == 0;
  return h > d && strcmp(host + h - d, domain) == 0 && host[h - d - 1] == '.';
}

// [a, b) without surrounding blanks.
static void trimRange(const char* s, size_t& a, size_t& b) {
  while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
}

static void lowerCopy(char* out, size_t outSize, const char* s, size_t n) {
  if (!copyText(out, outSize, s, n)) return;
  for (char* c = out; *c; c++) *c = (char)tolower((unsigned char)*c);
}

void CookieJar::removeAt(size_t k) {
  secureZero(&items_[k], sizeof(Cookie));
  for (size_t m = k + 1; m < count_; m++) memcpy(&items_[m - 1], &items_[m], sizeof(Cookie));
  count_--;
  secureZero(&items_[count_], sizeof(Cookie));
}

void CookieJar::setFromHeader(const char* hostIn, const char* raw) {
  char host[kDomainMax];
  lowerCopy(host, sizeof host, hostIn, strlen(hostIn));
  if (!host[0]) return;
  const size_t n = strlen(raw);
  size_t semi = findFirstOf(raw, 0, n, ";");
  size_t pa = 0, pb = semi == npos ? n : semi;
  trimRange(raw, pa, pb);
  const char* eq = (const char*)memchr(raw + pa, '=', pb - pa);
  if (!eq || eq == raw + pa) return;
  size_t na = pa, nb = (size_t)(eq - raw), va = nb + 1, vb = pb;
  trimRange(raw, na, nb);
  trimRange(raw, va, vb);

  Cookie c;
  if (!copyText(c.name, sizeof c.name, raw + na, nb - na) || !copyText(c.value, sizeof c.value, raw + va, vb - va)) {
    overflow_ = true;
    secureZero(&c, sizeof c);
    return;
  }
  strcpy(c.domain, host);
  c.hostOnly = true;
  bool expired = false;
  while (semi != npos) {
    size_t next = findFirstOf(raw, semi + 1, n, ";");
    size_t a = semi + 1, b = next == npos ? n : next;
    semi = next;
    trimRange(raw, a, b);
    const char* aeq = (const char*)memchr(raw + a, '=', b - a);
    size_t ka = a, kb = aeq ? (size_t)(aeq - raw) : b;
    trimRange(raw, ka, kb);
    char key[16];
    lowerCopy(key, sizeof key, raw + ka, kb - ka);
    char val[kDomainMax];
    val[0] = '\0';
    if (aeq) {
      size_t xa = (size_t)(aeq - raw) + 1, xb = b;
      trimRange(raw, xa, xb);
      if (!copyText(val, sizeof val, raw + xa, xb - xa) && !strcmp(key, "domain")) {
        overflow_ = true;
        secureZero(&c, sizeof c);
        return;
      }
    }
    if (!strcmp(key, "domain") && val[0]) {
      const char* d = val[0] == '.' ? val + 1 : val;
      char dom[kDomainMax];
      lowerCopy(dom, sizeof dom, d, strlen(d));
      // A server may only set cookies for its own domain or a parent, and not for a bare TLD.
      if (!domainMatches(host, dom) || !strchr(dom, '.')) {
        secureZero(&c, sizeof c);
        return;
      }
      strcpy(c.domain, dom);
      c.hostOnly = false;
    } else if (!strcmp(key, "max-age")) {
      char* endp = nullptr;
      long age = strtol(val, &endp, 10);
      if (endp != val && age <= 0) expired = true;
    } else if (!strcmp(key, "expires")) {
      // Good enough for "delete this cookie": a four-digit year in the past.
      const size_t vl = strlen(val);
      for (size_t k = 0; k + 4 <= vl; k++) {
        if (isdigit((unsigned char)val[k]) && isdigit((unsigned char)val[k + 1]) && isdigit((unsigned char)val[k + 2]) &&
            isdigit((unsigned char)val[k + 3]) && (k + 4 == vl || !isdigit((unsigned char)val[k + 4])) &&
            (k == 0 || !isdigit((unsigned char)val[k - 1]))) {
          char year[5] = {val[k], val[k + 1], val[k + 2], val[k + 3], '\0'};
          if (atoi(year) < 2020) expired = true;
          break;
        }
      }
    }
  }
  for (size_t k = 0; k < count_; k++) {
    if (!strcmp(items_[k].name, c.name) && !strcmp(items_[k].domain, c.domain) && items_[k].hostOnly == c.hostOnly) {
      removeAt(k);
      break;
    }
  }
  if (!expired) {
    if (count_ < kMaxCookies) memcpy(&items_[count_++], &c, sizeof c);
    else overflow_ = true;
  }
  secureZero(&c, sizeof c);
}

void CookieJar::headerFor(const char* hostIn, const Extra* extra, size_t extraCount, Buf& out) const {
  out.clear();
  char host[kDomainMax];
  lowerCopy(host, sizeof host, hostIn, strlen(hostIn));
  for (size_t k = 0; k < count_; k++) {
    const Cookie& c = items_[k];
    if (c.hostOnly ? strcmp(host, c.domain) != 0 : !domainMatches(host, c.domain)) continue;
    bool overridden = false;
    for (size_t e = 0; e < extraCount; e++) overridden = overridden || !strcmp(extra[e].name, c.name);
    if (overridden) continue;
    if (!out.empty()) out.add("; ");
    out.add(c.name).add('=').add(c.value);
  }
  for (size_t e = 0; e < extraCount; e++) {
    if (!out.empty()) out.add("; ");
    out.add(extra[e].name).add('=').add(extra[e].value);
  }
}

bool CookieJar::get(const char* name, Buf& value) const {
  for (size_t k = count_; k-- > 0;) {
    if (!strcmp(items_[k].name, name)) {
      value.set(items_[k].value);
      return !value.overflow();
    }
  }
  return false;
}

void CookieJar::clear() {
  secureZero(items_, sizeof items_);
  count_ = 0;
  overflow_ = false;
}

}  // namespace fansetup
