// Small streaming JSON reader: feed bytes, get values with their path.
// Nothing is kept except the current string (in a buffer the caller owns), so large responses
// need no large buffer.
#pragma once
#include <stddef.h>

#include "FsBuf.h"

namespace fansetup {

// Paths look like "result.device_info[].model"; a root array starts with "[]".
struct JsonHandler {
  virtual ~JsonHandler() {}
  virtual void objectStart(const char* path) { (void)path; }
  virtual void objectEnd(const char* path) { (void)path; }
  // Strings arrive unescaped; numbers, true, false and null arrive as their text with isString=false.
  virtual void value(const char* path, const Buf& text, bool isString) {
    (void)path;
    (void)text;
    (void)isString;
  }
};

class JsonSax {
 public:
  // Strings longer than str's capacity are cut (the rest is skipped) and truncated() turns true.
  JsonSax(JsonHandler& handler, Buf& str) : h_(handler), buf_(str) { buf_.clear(); }
  void feed(const char* data, size_t len);
  bool error() const { return error_; }
  bool rootDone() const { return rootDone_; }  // input after the first complete value is ignored
  bool truncated() const { return truncated_; }

 private:
  enum State { VALUE, KEY_OR_END, KEY, COLON, AFTER, STRING, ESCAPE, UNICODE, LITERAL };
  static const size_t kMaxDepth = 32;
  struct Frame {
    char type;       // '{' or '['
    size_t ownLen;   // path length of the container itself
    size_t baseLen;  // path length that values inside start from
  };
  void put(char c);
  void addChar(char c);
  void closeValue();
  void endString();
  void endLiteral();
  void appendUtf8(unsigned cp);
  void fail() { error_ = true; }

  JsonHandler& h_;
  Buf& buf_;
  Frame stack_[kMaxDepth];
  size_t depth_ = 0;
  Fixed<192> path_;
  State state_ = VALUE;
  bool stringIsKey_ = false, error_ = false, rootDone_ = false, truncated_ = false;
  unsigned uni_ = 0, uniHigh_ = 0;
  int uniCount_ = 0;
};

}  // namespace fansetup
