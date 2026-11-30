#include "FsJson.h"

namespace fansetup {

static const size_t kMaxLiteral = 64;

void JsonSax::addChar(char c) {
  if (buf_.size() < buf_.capacity()) buf_.add(c);
  else truncated_ = true;
}

void JsonSax::appendUtf8(unsigned cp) {
  char o[4];
  size_t n = 0;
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
  if (buf_.size() + n <= buf_.capacity()) buf_.add(o, n);
  else truncated_ = true;
}

// A value (scalar or container) just ended: decide what comes next.
void JsonSax::closeValue() {
  if (depth_ == 0) {
    rootDone_ = true;
    return;
  }
  path_.truncate(stack_[depth_ - 1].baseLen);
  state_ = AFTER;
}

void JsonSax::endString() {
  if (stringIsKey_) {
    Frame& f = stack_[depth_ - 1];
    path_.truncate(f.baseLen);
    if (f.baseLen) path_.add('.');
    path_.add(buf_);
    if (path_.overflow()) {
      fail();  // a cut path could match the wrong field
      return;
    }
    state_ = COLON;
  } else {
    h_.value(path_.c_str(), buf_, true);
    closeValue();
  }
  buf_.clear();
}

void JsonSax::endLiteral() {
  h_.value(path_.c_str(), buf_, false);
  buf_.clear();
  closeValue();
}

void JsonSax::put(char c) {
  const bool ws = c == ' ' || c == '\t' || c == '\r' || c == '\n';
  switch (state_) {
    case STRING:
      if (c == '"') endString();
      else if (c == '\\') state_ = ESCAPE;
      else addChar(c);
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
      addChar(r);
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
      } else if (buf_.size() < kMaxLiteral) {
        buf_.add(c);
      }
      return;
    default: break;
  }
  if (ws) return;
  switch (state_) {
    case VALUE:
      if (c == '{' || c == '[') {
        if (depth_ >= kMaxDepth) { fail(); return; }
        Frame f;
        f.type = c;
        f.ownLen = path_.size();
        if (c == '[') path_.add("[]");
        if (path_.overflow()) { fail(); return; }
        f.baseLen = path_.size();
        if (c == '{') h_.objectStart(path_.c_str());
        stack_[depth_++] = f;
        state_ = c == '{' ? KEY_OR_END : VALUE;
      } else if (c == ']' && depth_ && stack_[depth_ - 1].type == '[') {
        path_.truncate(stack_[depth_ - 1].ownLen);  // empty array
        depth_--;
        closeValue();
      } else if (c == '"') {
        stringIsKey_ = false;
        buf_.clear();
        uniHigh_ = 0;
        state_ = STRING;
      } else if (c == '-' || (c >= '0' && c <= '9') || c == 't' || c == 'f' || c == 'n') {
        buf_.set(&c, 1);
        state_ = LITERAL;
      } else {
        fail();
      }
      return;
    case KEY_OR_END:
      if (c == '}') {
        Frame f = stack_[--depth_];
        path_.truncate(f.ownLen);
        h_.objectEnd(path_.c_str());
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
      Frame f = stack_[depth_ - 1];
      if (c == ',') {
        state_ = f.type == '{' ? KEY : VALUE;
      } else if ((c == '}' && f.type == '{') || (c == ']' && f.type == '[')) {
        depth_--;
        path_.truncate(f.ownLen);
        if (c == '}') h_.objectEnd(path_.c_str());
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

}  // namespace fansetup
