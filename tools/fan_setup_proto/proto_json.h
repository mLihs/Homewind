// Small streaming JSON reader: feed bytes, get values with their path.
// Nothing is kept except the current string, so large responses need no large buffer.
#pragma once
#include <stddef.h>
#include <string>
#include <vector>

namespace proto {

// Paths look like "result.device_info[].model"; a root array starts with "[]".
struct JsonHandler {
  virtual ~JsonHandler() {}
  virtual void objectStart(const std::string& path) { (void)path; }
  virtual void objectEnd(const std::string& path) { (void)path; }
  // Strings arrive unescaped; numbers, true, false and null arrive as their text with isString=false.
  virtual void value(const std::string& path, const std::string& text, bool isString) {
    (void)path;
    (void)text;
    (void)isString;
  }
};

class JsonSax {
 public:
  // Strings longer than maxString are cut (the rest is skipped).
  explicit JsonSax(JsonHandler& handler, size_t maxString = 1024) : h_(handler), maxString_(maxString) {}
  void feed(const char* data, size_t len);
  bool error() const { return error_; }
  bool rootDone() const { return rootDone_; }  // input after the first complete value is ignored
  bool truncated() const { return truncated_; }  // at least one string was longer than maxString

 private:
  enum State { VALUE, KEY_OR_END, KEY, COLON, AFTER, STRING, ESCAPE, UNICODE, LITERAL };
  struct Frame {
    char type;       // '{' or '['
    size_t ownLen;   // path length of the container itself
    size_t baseLen;  // path length that values inside start from
  };
  void put(char c);
  void closeValue();
  void endString();
  void endLiteral();
  void appendUtf8(unsigned cp);
  void fail() { error_ = true; }

  JsonHandler& h_;
  size_t maxString_;
  std::vector<Frame> stack_;
  std::string path_, buf_;
  State state_ = VALUE;
  bool stringIsKey_ = false, error_ = false, rootDone_ = false, truncated_ = false;
  unsigned uni_ = 0, uniHigh_ = 0;
  int uniCount_ = 0;
};

std::string jsonEscape(const std::string& s);

}  // namespace proto
