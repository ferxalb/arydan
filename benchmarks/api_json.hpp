// The JSON reader of benchmarks/api_cpp.cpp: what a request may hold.
#pragma once
#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>

/* JSON as compiler/std/json.ery reads it: strict, and at most 32 deep. */
struct Json {
  std::string_view s;
  size_t i = 0;
  void ws() {
    while (i < s.size() &&
           (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
      i++;
  }
  bool is(char c) const { return i < s.size() && s[i] == c; }
  bool digit() const { return i < s.size() && s[i] >= '0' && s[i] <= '9'; }
  int hex4(size_t at) const {
    if (at > s.size() || s.size() - at < 4)
      return -1;
    int v = 0;
    for (size_t k = at; k < at + 4; k++) {
      const char c = s[k];
      const int d = c >= '0' && c <= '9'   ? c - '0'
                    : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                           : -1;
      if (d < 0)
        return -1;
      v = v << 4 | d;
    }
    return v;
  }
  /* What is between the quotes, as it is written. */
  bool string(std::string_view &raw) {
    if (!is('"'))
      return false;
    const size_t from = ++i;
    while (i < s.size()) {
      const unsigned char c = static_cast<unsigned char>(s[i]);
      if (c == '"') {
        raw = s.substr(from, i++ - from);
        return true;
      }
      if (c < 32)
        return false;
      if (c != '\\') {
        i++;
        continue;
      }
      if (++i >= s.size())
        return false;
      if (s[i] != 'u') {
        if (!std::memchr("\"\\/bfnrt", s[i], 8))
          return false;
        i++;
        continue;
      }
      const int u = hex4(i + 1);
      i += 5;
      if (u < 0 || (u >= 0xdc00 && u <= 0xdfff))
        return false;
      if (u >= 0xd800 && u <= 0xdbff) {
        if (i + 6 > s.size() || s[i] != '\\' || s[i + 1] != 'u')
          return false;
        const int low = hex4(i + 2);
        if (low < 0xdc00 || low > 0xdfff)
          return false;
        i += 6;
      }
    }
    return false;
  }
  bool number() {
    if (is('-'))
      i++;
    if (is('0')) {
      i++;
      if (digit())
        return false;
    } else if (digit())
      while (digit())
        i++;
    else
      return false;
    if (is('.')) {
      i++;
      if (!digit())
        return false;
      while (digit())
        i++;
    }
    if (is('e') || is('E')) {
      i++;
      if (is('+') || is('-'))
        i++;
      if (!digit())
        return false;
      while (digit())
        i++;
    }
    return true;
  }
  bool word(std::string_view w) {
    if (s.substr(i, w.size()) != w)
      return false;
    i += w.size();
    return true;
  }
  bool value(unsigned depth) {
    ws();
    std::string_view raw;
    if (i >= s.size())
      return false;
    if (s[i] != '{' && s[i] != '[')
      return s[i] == '"'   ? string(raw)
             : s[i] == 't' ? word("true")
             : s[i] == 'f' ? word("false")
             : s[i] == 'n' ? word("null")
                           : number();
    if (depth >= 32)
      return false;
    const bool object = s[i++] == '{';
    const char end = object ? '}' : ']';
    ws();
    if (is(end)) {
      i++;
      return true;
    }
    for (;;) {
      ws();
      if (object) {
        if (!string(raw))
          return false;
        ws();
        if (!is(':'))
          return false;
        i++;
      }
      if (!value(depth + 1))
        return false;
      ws();
      if (is(end)) {
        i++;
        return true;
      }
      if (!is(','))
        return false;
      i++;
    }
  }
};
/* A string that Json has accepted. False if it is longer than `most`. */
static bool decoded(std::string_view raw, size_t most, std::string &out) {
  const Json j{raw};
  out.clear();
  for (size_t i = 0; i < raw.size();) {
    if (raw[i] != '\\') {
      out.push_back(raw[i++]);
      continue;
    }
    const char e = raw[i + 1];
    i += 2;
    if (e != 'u') {
      out.push_back(e == 'n'   ? '\n'
                    : e == 'r' ? '\r'
                    : e == 't' ? '\t'
                    : e == 'b' ? '\b'
                    : e == 'f' ? '\f'
                               : e);
      continue;
    }
    unsigned c = unsigned(j.hex4(i));
    i += 4;
    if (c >= 0xd800 && c <= 0xdbff) {
      c = 0x10000 + ((c - 0xd800) << 10 | (unsigned(j.hex4(i + 2)) - 0xdc00));
      i += 6;
    }
    if (c < 0x80)
      out.push_back(char(c));
    else {
      const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
      out.push_back(char((more == 1 ? 0xc0 : more == 2 ? 0xe0 : 0xf0) |
                         c >> 6 * more));
      for (int k = more; k-- > 0;)
        out.push_back(char(0x80 | (c >> 6 * k & 0x3f)));
    }
  }
  return out.size() <= most;
}
