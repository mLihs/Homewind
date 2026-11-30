// Bounded text buffers for the fan setup cloud code. Nothing here allocates: a Fixed<N> lives
// inside the setup work area (PSRAM in the setup path). An overflow is sticky and must be treated
// as an error by the caller; a cut URL, cookie or key is never used.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace fansetup {

void secureZero(void* p, size_t len);

class Buf {
 public:
  Buf(char* mem, size_t cap) : p_(mem), cap_(cap) { p_[0] = '\0'; }
  Buf(const Buf&) = delete;
  Buf& operator=(const Buf&) = delete;

  const char* c_str() const { return p_; }
  char* data() { return p_; }
  size_t size() const { return len_; }
  size_t capacity() const { return cap_ - 1; }
  bool empty() const { return len_ == 0; }
  bool overflow() const { return overflow_; }

  void clear() {
    len_ = 0;
    overflow_ = false;
    p_[0] = '\0';
  }
  void wipe() {
    secureZero(p_, cap_);
    len_ = 0;
    overflow_ = false;
  }
  Buf& add(const char* s, size_t n) {
    if (n > cap_ - 1 - len_) {
      n = cap_ - 1 - len_;
      overflow_ = true;
    }
    memcpy(p_ + len_, s, n);
    len_ += n;
    p_[len_] = '\0';
    return *this;
  }
  Buf& add(const char* s) { return add(s, strlen(s)); }
  Buf& add(const Buf& b) { return add(b.c_str(), b.size()); }
  Buf& add(char c) { return add(&c, 1); }
  Buf& addUInt(unsigned long long v);
  Buf& set(const char* s) {
    clear();
    return add(s);
  }
  Buf& set(const char* s, size_t n) {
    clear();
    return add(s, n);
  }
  // Keeps the first n bytes (n <= size()).
  void truncate(size_t n) {
    if (n < len_) {
      len_ = n;
      p_[len_] = '\0';
    }
  }
  bool equals(const char* s) const { return strcmp(p_, s) == 0; }
  bool startsWith(const char* s) const { return strncmp(p_, s, strlen(s)) == 0; }

 private:
  char* p_;
  size_t cap_;
  size_t len_ = 0;
  bool overflow_ = false;
};

template <size_t N>
class Fixed : public Buf {
 public:
  static_assert(N >= 2, "Fixed needs room for one character and the terminator");
  Fixed() : Buf(mem_, N) {}
  explicit Fixed(const char* s) : Buf(mem_, N) { add(s); }

 private:
  char mem_[N];
};

// Copies src into a char array; false (and empty) if it does not fit.
bool copyText(char* out, size_t outSize, const char* src, size_t len);
inline bool copyText(char* out, size_t outSize, const char* src) { return copyText(out, outSize, src, strlen(src)); }

void urlEncode(Buf& out, const char* s, size_t len);
inline void urlEncode(Buf& out, const char* s) { urlEncode(out, s, strlen(s)); }
void jsonEscape(Buf& out, const char* s, size_t len);
inline void jsonEscape(Buf& out, const char* s) { jsonEscape(out, s, strlen(s)); }
bool equalsIgnoreCase(const char* a, const char* b);

}  // namespace fansetup
