#pragma once
// Element-by-element parsing of large JSON arrays from a stream, so that only one element is in RAM at a time.
// A Reader needs `int read()` (-1 at the end) and `size_t readBytes(char *, size_t)`, as ArduinoJson expects.

#include <ArduinoJson.h>

#include <cstring>

namespace esphome {
namespace sky_radar {

/// Reader over a string in memory (tests, small bodies).
class StringReader {
 public:
  explicit StringReader(const char *s) : s_(s), n_(strlen(s)) {}
  int read() { return pos_ < n_ ? static_cast<unsigned char>(s_[pos_++]) : -1; }
  size_t readBytes(char *buf, size_t len) {
    size_t k = 0;
    while (k < len && pos_ < n_) buf[k++] = s_[pos_++];
    return k;
  }

 private:
  const char *s_;
  size_t n_;
  size_t pos_{0};
};

template<typename Reader> int stream_next_nonspace(Reader &r) {
  int ch;
  do {
    ch = r.read();
  } while (ch == ' ' || ch == '\n' || ch == '\r' || ch == '\t');
  return ch;
}

/// Wraps a reader with a single character of push-back.
template<typename Reader> class PushbackReader {
 public:
  explicit PushbackReader(Reader &r) : r_(r) {}
  int read() {
    if (has_pb_) {
      has_pb_ = false;
      return pb_;
    }
    return r_.read();
  }
  size_t readBytes(char *buf, size_t len) {
    size_t k = 0;
    if (len > 0 && has_pb_) {
      has_pb_ = false;
      if (pb_ < 0) return 0;
      buf[k++] = static_cast<char>(pb_);
    }
    return k + r_.readBytes(buf + k, len - k);
  }
  void unread(int c) {
    pb_ = c;
    has_pb_ = true;
  }

 private:
  Reader &r_;
  int pb_{0};
  bool has_pb_{false};
};

/// Skip to the first '[' (the array we want must be the first array in the document) and call
/// fn(JsonObject) for each element. Returns the number of elements parsed, -1 if no array was found.
template<typename Reader, typename Fn>
int for_each_array_element(Reader &reader, JsonDocument &doc, JsonDocument &filter, Fn fn, size_t max_elements) {
  PushbackReader<Reader> r(reader);
  int ch;
  while ((ch = r.read()) >= 0 && ch != '[') {
  }
  if (ch < 0) return -1;
  ch = stream_next_nonspace(r);
  if (ch == ']' || ch < 0) return 0;
  r.unread(ch);
  int n = 0;
  while (static_cast<size_t>(n) < max_elements) {
    DeserializationError err = deserializeJson(doc, r, DeserializationOption::Filter(filter));
    if (err) return n;
    fn(doc.as<JsonObject>());
    n++;
    if (stream_next_nonspace(r) != ',') return n;
  }
  return n;
}

}  // namespace sky_radar
}  // namespace esphome
