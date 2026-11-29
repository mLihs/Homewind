#include "proto_json.h"

#include <stdio.h>

namespace proto {

static const size_t kMaxDepth = 32;

void JsonSax::appendUtf8(unsigned cp) {
  char o[4];
  int n = 0;
  if (cp < 0x80) {
    o[n++] = (char)cp;
  } else if (cp < 0x800) {
    o[n++] = (char)(0xC0 | (cp >> 6));
    o[n++] = (char)(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    o[n++] = (char)(0xE0 | (cp >> 12));
    o[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
    o[n++] = (char)(0x80 | (cp & 0x3F));
  } else {
    o[n++] = (char)(0xF0 | (cp >> 18));
    o[n++] = (char)(0x80 | ((cp >> 12) & 0x3F));
    o[n++] = (char)(0x80 | ((cp >> 6) & 0x3F));
    o[n++] = (char)(0x80 | (cp & 0x3F));
  }
  if (buf_.size() + (size_t)n <= maxString_) buf_.append(o, (size_t)n);
  else truncated_ = true;
}

// A value (scalar or container) just ended: decide what comes next.
void JsonSax::closeValue() {
  if (stack_.empty()) {
    rootDone_ = true;
    return;
  }
  path_.resize(stack_.back().baseLen);
  state_ = AFTER;
}

void JsonSax::endString() {
  if (stringIsKey_) {
    Frame& f = stack_.back();
    path_.resize(f.baseLen);
    if (f.baseLen) path_ += '.';
    path_ += buf_;
    state_ = COLON;
  } else {
    h_.value(path_, buf_, true);
    closeValue();
  }
  buf_.clear();
}

void JsonSax::endLiteral() {
  h_.value(path_, buf_, false);
  buf_.clear();
  closeValue();
}

void JsonSax::put(char c) {
  const bool ws = c == ' ' || c == '\t' || c == '\r' || c == '\n';
  switch (state_) {
    case STRING:
      if (c == '"') {
        endString();
      } else if (c == '\\') {
        state_ = ESCAPE;
      } else if (buf_.size() < maxString_) {
        buf_ += c;
      } else {
        truncated_ = true;
      }
      return;
    case ESCAPE: {
      state_ = STRING;
      char r = c;
      switch (c) {
        case 'n': r = '\n'; break;
        case 't': r = '\t'; break;
        case 'r': r = '\r'; break;
        case 'b': r = '\b'; break;
        case 'f': r = '\f'; break;
        case 'u':
          state_ = UNICODE;
          uni_ = 0;
          uniCount_ = 0;
          return;
        default: break;  // \" \\ \/ keep the character
      }
      if (buf_.size() < maxString_) buf_ += r;
      else truncated_ = true;
      return;
    }
    case UNICODE: {
      unsigned v;
      if (c >= '0' && c <= '9') v = (unsigned)(c - '0');
      else if (c >= 'a' && c <= 'f') v = (unsigned)(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v = (unsigned)(c - 'A' + 10);
      else { fail(); return; }
      uni_ = uni_ << 4 | v;
      if (++uniCount_ < 4) return;
      state_ = STRING;
      if (uni_ >= 0xD800 && uni_ <= 0xDBFF) {
        uniHigh_ = uni_;  // wait for the low half
      } else if (uni_ >= 0xDC00 && uni_ <= 0xDFFF && uniHigh_) {
        appendUtf8(0x10000 + ((uniHigh_ - 0xD800) << 10) + (uni_ - 0xDC00));
        uniHigh_ = 0;
      } else {
        uniHigh_ = 0;
        appendUtf8(uni_);
      }
      return;
    }
    case LITERAL:
      if (ws || c == ',' || c == '}' || c == ']') {
        endLiteral();
        if (rootDone_ || error_) return;
        put(c);  // state is AFTER now
      } else if (buf_.size() < 64) {
        buf_ += c;
      }
      return;
    default: break;
  }
  if (ws) return;
  switch (state_) {
    case VALUE:
      if (c == '{' || c == '[') {
        if (stack_.size() >= kMaxDepth) { fail(); return; }
        Frame f;
        f.type = c;
        f.ownLen = path_.size();
        if (c == '[') path_ += "[]";
        f.baseLen = path_.size();
        if (c == '{') h_.objectStart(path_);
        stack_.push_back(f);
        state_ = c == '{' ? KEY_OR_END : VALUE;
      } else if (c == ']' && !stack_.empty() && stack_.back().type == '[') {
        path_.resize(stack_.back().ownLen);  // empty array
        stack_.pop_back();
        closeValue();
      } else if (c == '"') {
        stringIsKey_ = false;
        buf_.clear();
        uniHigh_ = 0;
        state_ = STRING;
      } else if (c == '-' || (c >= '0' && c <= '9') || c == 't' || c == 'f' || c == 'n') {
        buf_.assign(1, c);
        state_ = LITERAL;
      } else {
        fail();
      }
      return;
    case KEY_OR_END:
      if (c == '}') {
        Frame f = stack_.back();
        stack_.pop_back();
        path_.resize(f.ownLen);
        h_.objectEnd(path_);
        closeValue();
        return;
      }
      // fall through
    case KEY:
      if (c != '"') { fail(); return; }
      stringIsKey_ = true;
      buf_.clear();
      state_ = STRING;
      return;
    case COLON:
      if (c != ':') { fail(); return; }
      state_ = VALUE;
      return;
    case AFTER: {
      Frame f = stack_.back();
      if (c == ',') {
        state_ = f.type == '{' ? KEY : VALUE;
      } else if ((c == '}' && f.type == '{') || (c == ']' && f.type == '[')) {
        stack_.pop_back();
        path_.resize(f.ownLen);
        if (c == '}') h_.objectEnd(path_);
        closeValue();
      } else {
        fail();
      }
      return;
    }
    default: return;
  }
}

void JsonSax::feed(const char* data, size_t len) {
  for (size_t k = 0; k < len && !error_ && !rootDone_; k++) put(data[k]);
}

std::string jsonEscape(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (size_t k = 0; k < s.size(); k++) {
    unsigned char c = (unsigned char)s[k];
    if (c == '"' || c == '\\') {
      out += '\\';
      out += (char)c;
    } else if (c < 0x20) {
      char b[8];
      snprintf(b, sizeof b, "\\u%04x", c);
      out += b;
    } else {
      out += (char)c;
    }
  }
  return out;
}

}  // namespace proto
