#include "core/json_lite.hpp"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace ui {

namespace {

constexpr std::size_t kMaxNestingDepth = 128U;

void append_utf8(std::string& out, uint32_t cp) {
  if (cp <= 0x7FU) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FFU) {
    out.push_back(static_cast<char>(0xC0U | ((cp >> 6) & 0x1FU)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  } else if (cp <= 0xFFFFU) {
    out.push_back(static_cast<char>(0xE0U | ((cp >> 12) & 0x0FU)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  } else {
    out.push_back(static_cast<char>(0xF0U | ((cp >> 18) & 0x07U)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 12) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | ((cp >> 6) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
  }
}

void dump_escaped_string(std::string& out, std::string_view sv) {
  static constexpr char kHex[] = "0123456789abcdef";
  out.push_back('"');
  for (const unsigned char ch : sv) {
    switch (ch) {
      case '"':
        out.append("\\\"");
        break;
      case '\\':
        out.append("\\\\");
        break;
      case '\b':
        out.append("\\b");
        break;
      case '\f':
        out.append("\\f");
        break;
      case '\n':
        out.append("\\n");
        break;
      case '\r':
        out.append("\\r");
        break;
      case '\t':
        out.append("\\t");
        break;
      default:
        if (ch < 0x20U) {
          out.append("\\u00");
          out.push_back(kHex[(ch >> 4) & 0x0FU]);
          out.push_back(kHex[ch & 0x0FU]);
        } else {
          out.push_back(static_cast<char>(ch));
        }
        break;
    }
  }
  out.push_back('"');
}

class Parser {
 public:
  explicit Parser(std::string_view input) noexcept : src_(input), pos_(0U) {}

  JsonValue parse_document() {
    skip_ws();
    if (eof()) {
      fail("unexpected end of input");
    }
    JsonValue root = parse_value(0U);
    skip_ws();
    if (!eof()) {
      fail("unexpected trailing characters after JSON value");
    }
    return root;
  }

 private:
  std::string_view src_;
  std::size_t pos_;

  [[nodiscard]] bool eof() const noexcept { return pos_ >= src_.size(); }
  [[nodiscard]] char peek() const noexcept { return src_[pos_]; }

  [[noreturn]] void fail(const char* msg) const {
    throw JsonParseError(std::string(msg) + " at byte offset " +
                         std::to_string(pos_));
  }

  void skip_ws() noexcept {
    while (!eof()) {
      const char ch = src_[pos_];
      if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
        ++pos_;
      } else {
        break;
      }
    }
  }

  uint32_t parse_hex4() {
    if (pos_ + 4U > src_.size()) {
      fail("truncated \\uXXXX escape");
    }
    uint32_t val = 0U;
    for (int i = 0; i < 4; ++i) {
      const char ch = src_[pos_++];
      uint32_t digit = 0U;
      if (ch >= '0' && ch <= '9') {
        digit = static_cast<uint32_t>(ch - '0');
      } else if (ch >= 'a' && ch <= 'f') {
        digit = static_cast<uint32_t>(ch - 'a' + 10);
      } else if (ch >= 'A' && ch <= 'F') {
        digit = static_cast<uint32_t>(ch - 'A' + 10);
      } else {
        fail("invalid hex digit in \\uXXXX escape");
      }
      val = (val << 4) | digit;
    }
    return val;
  }

  std::string parse_string() {
    if (eof() || peek() != '"') {
      fail("expected '\"'");
    }
    ++pos_;
    std::string out;
    while (!eof()) {
      const unsigned char ch = static_cast<unsigned char>(src_[pos_++]);
      if (ch == '"') {
        return out;
      }
      if (ch < 0x20U) {
        fail("unescaped control character in string");
      }
      if (ch != '\\') {
        out.push_back(static_cast<char>(ch));
        continue;
      }
      if (eof()) {
        fail("unterminated escape sequence");
      }
      const char esc = src_[pos_++];
      switch (esc) {
        case '"':
          out.push_back('"');
          break;
        case '\\':
          out.push_back('\\');
          break;
        case '/':
          out.push_back('/');
          break;
        case 'b':
          out.push_back('\b');
          break;
        case 'f':
          out.push_back('\f');
          break;
        case 'n':
          out.push_back('\n');
          break;
        case 'r':
          out.push_back('\r');
          break;
        case 't':
          out.push_back('\t');
          break;
        case 'u': {
          uint32_t cp = parse_hex4();
          if (cp >= 0xD800U && cp <= 0xDBFFU) {
            if (pos_ + 2U > src_.size() || src_[pos_] != '\\' ||
                src_[pos_ + 1U] != 'u') {
              fail("missing low surrogate after high surrogate");
            }
            pos_ += 2U;
            const uint32_t low = parse_hex4();
            if (low < 0xDC00U || low > 0xDFFFU) {
              fail("invalid low surrogate");
            }
            cp = 0x10000U + (((cp - 0xD800U) << 10) | (low - 0xDC00U));
          } else if (cp >= 0xDC00U && cp <= 0xDFFFU) {
            fail("unexpected lone low surrogate");
          }
          append_utf8(out, cp);
          break;
        }
        default:
          fail("invalid escape sequence");
      }
    }
    fail("unterminated string literal");
  }

  JsonValue parse_number() {
    const std::size_t start = pos_;
    bool is_negative = false;
    bool is_float = false;

    if (!eof() && peek() == '-') {
      is_negative = true;
      ++pos_;
    }
    if (eof()) {
      fail("invalid number");
    }

    if (peek() == '0') {
      ++pos_;
      if (!eof() && peek() >= '0' && peek() <= '9') {
        fail("leading zeros are not allowed in JSON numbers");
      }
    } else if (peek() >= '1' && peek() <= '9') {
      while (!eof() && peek() >= '0' && peek() <= '9') {
        ++pos_;
      }
    } else {
      fail("invalid number syntax");
    }

    if (!eof() && peek() == '.') {
      is_float = true;
      ++pos_;
      if (eof() || peek() < '0' || peek() > '9') {
        fail("expected digit after decimal point");
      }
      while (!eof() && peek() >= '0' && peek() <= '9') {
        ++pos_;
      }
    }

    if (!eof() && (peek() == 'e' || peek() == 'E')) {
      is_float = true;
      ++pos_;
      if (!eof() && (peek() == '+' || peek() == '-')) {
        ++pos_;
      }
      if (eof() || peek() < '0' || peek() > '9') {
        fail("expected digit in exponent");
      }
      while (!eof() && peek() >= '0' && peek() <= '9') {
        ++pos_;
      }
    }

    const std::string_view token = src_.substr(start, pos_ - start);
    if (!is_float) {
      if (is_negative) {
        int64_t val = 0;
        const auto res =
            std::from_chars(token.data(), token.data() + token.size(), val);
        if (res.ec == std::errc() && res.ptr == token.data() + token.size()) {
          return JsonValue(val);
        }
      } else {
        uint64_t val = 0U;
        const auto res =
            std::from_chars(token.data(), token.data() + token.size(), val);
        if (res.ec == std::errc() && res.ptr == token.data() + token.size()) {
          return JsonValue(val);
        }
      }
    }

    const std::string copy(token);
    char* endptr = nullptr;
    const double dval = std::strtod(copy.c_str(), &endptr);
    if (endptr != copy.c_str() + copy.size() || !std::isfinite(dval)) {
      fail("number out of finite IEEE-754 range");
    }
    return JsonValue(dval);
  }

  JsonValue parse_literal(std::string_view expected, JsonValue result) {
    if (src_.substr(pos_, expected.size()) != expected) {
      fail("unexpected token");
    }
    pos_ += expected.size();
    return result;
  }

  JsonValue parse_array(std::size_t depth) {
    if (depth >= kMaxNestingDepth) {
      fail("maximum JSON nesting depth exceeded");
    }
    ++pos_;  // consume '['
    skip_ws();
    JsonValue::Array arr;
    if (!eof() && peek() == ']') {
      ++pos_;
      return JsonValue(std::move(arr));
    }
    while (true) {
      skip_ws();
      arr.push_back(parse_value(depth + 1U));
      skip_ws();
      if (eof()) {
        fail("unterminated array");
      }
      if (peek() == ']') {
        ++pos_;
        return JsonValue(std::move(arr));
      }
      if (peek() != ',') {
        fail("expected ',' or ']' in array");
      }
      ++pos_;
    }
  }

  JsonValue parse_object(std::size_t depth) {
    if (depth >= kMaxNestingDepth) {
      fail("maximum JSON nesting depth exceeded");
    }
    ++pos_;  // consume '{'
    skip_ws();
    JsonValue::Object obj;
    if (!eof() && peek() == '}') {
      ++pos_;
      return JsonValue(std::move(obj));
    }
    while (true) {
      skip_ws();
      if (eof() || peek() != '"') {
        fail("expected string key in object");
      }
      std::string key = parse_string();
      skip_ws();
      if (eof() || peek() != ':') {
        fail("expected ':' after object key");
      }
      ++pos_;
      skip_ws();
      JsonValue val = parse_value(depth + 1U);
      obj.insert_or_assign(std::move(key), std::move(val));
      skip_ws();
      if (eof()) {
        fail("unterminated object");
      }
      if (peek() == '}') {
        ++pos_;
        return JsonValue(std::move(obj));
      }
      if (peek() != ',') {
        fail("expected ',' or '}' in object");
      }
      ++pos_;
    }
  }

  JsonValue parse_value(std::size_t depth) {
    skip_ws();
    if (eof()) {
      fail("unexpected end of input");
    }
    const char ch = peek();
    if (ch == '{') {
      return parse_object(depth);
    }
    if (ch == '[') {
      return parse_array(depth);
    }
    if (ch == '"') {
      return JsonValue(parse_string());
    }
    if (ch == 't') {
      return parse_literal("true", JsonValue(true));
    }
    if (ch == 'f') {
      return parse_literal("false", JsonValue(false));
    }
    if (ch == 'n') {
      return parse_literal("null", JsonValue(nullptr));
    }
    if (ch == '-' || (ch >= '0' && ch <= '9')) {
      return parse_number();
    }
    fail("unexpected character");
  }
};

}  // namespace

const JsonValue::Object& JsonValue::empty_object() noexcept {
  static const Object kEmpty{};
  return kEmpty;
}

JsonValue JsonValue::object(
    std::initializer_list<std::pair<std::string, JsonValue>> items) {
  Object obj;
  for (const auto& kv : items) {
    obj.insert_or_assign(kv.first, kv.second);
  }
  return JsonValue(std::move(obj));
}

JsonValue JsonValue::parse(std::string_view input) {
  Parser parser(input);
  return parser.parse_document();
}

template <>
bool JsonValue::get<bool>() const {
  if (!std::holds_alternative<bool>(data_)) {
    throw std::runtime_error("JsonValue is not a boolean");
  }
  return std::get<bool>(data_);
}

template <>
int64_t JsonValue::get<int64_t>() const {
  if (std::holds_alternative<int64_t>(data_)) {
    return std::get<int64_t>(data_);
  }
  if (std::holds_alternative<uint64_t>(data_)) {
    const uint64_t v = std::get<uint64_t>(data_);
    if (v <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
      return static_cast<int64_t>(v);
    }
  }
  throw std::runtime_error("JsonValue is not a signed 64-bit integer");
}

template <>
uint64_t JsonValue::get<uint64_t>() const {
  if (std::holds_alternative<uint64_t>(data_)) {
    return std::get<uint64_t>(data_);
  }
  if (std::holds_alternative<int64_t>(data_)) {
    const int64_t v = std::get<int64_t>(data_);
    if (v >= 0) {
      return static_cast<uint64_t>(v);
    }
  }
  throw std::runtime_error("JsonValue is not an unsigned 64-bit integer");
}

template <>
double JsonValue::get<double>() const {
  if (std::holds_alternative<double>(data_)) {
    return std::get<double>(data_);
  }
  if (std::holds_alternative<int64_t>(data_)) {
    return static_cast<double>(std::get<int64_t>(data_));
  }
  if (std::holds_alternative<uint64_t>(data_)) {
    return static_cast<double>(std::get<uint64_t>(data_));
  }
  throw std::runtime_error("JsonValue is not a number");
}

template <>
std::string JsonValue::get<std::string>() const {
  if (!std::holds_alternative<std::string>(data_)) {
    throw std::runtime_error("JsonValue is not a string");
  }
  return std::get<std::string>(data_);
}

JsonValue::ConstObjectIter JsonValue::find(std::string_view key) const {
  if (!std::holds_alternative<Object>(data_)) {
    return end();
  }
  const auto& obj = std::get<Object>(data_);
  return ConstObjectIter(obj.find(key));
}

JsonValue::ConstObjectIter JsonValue::end() const {
  if (!std::holds_alternative<Object>(data_)) {
    return ConstObjectIter(empty_object().cend());
  }
  return ConstObjectIter(std::get<Object>(data_).cend());
}

bool JsonValue::contains(std::string_view key) const {
  if (!std::holds_alternative<Object>(data_)) {
    return false;
  }
  const auto& obj = std::get<Object>(data_);
  return obj.find(key) != obj.end();
}

JsonValue& JsonValue::operator[](std::string_view key) {
  if (std::holds_alternative<std::monostate>(data_)) {
    data_ = Object{};
  }
  if (!std::holds_alternative<Object>(data_)) {
    throw std::runtime_error("JsonValue::operator[](key) requires an object");
  }
  auto& obj = std::get<Object>(data_);
  auto it = obj.find(key);
  if (it != obj.end()) {
    return it->second;
  }
  auto [inserted, _] = obj.emplace(std::string(key), JsonValue{});
  return inserted->second;
}

const JsonValue& JsonValue::operator[](std::string_view key) const {
  if (!std::holds_alternative<Object>(data_)) {
    throw std::runtime_error("JsonValue::operator[](key) requires an object");
  }
  const auto& obj = std::get<Object>(data_);
  const auto it = obj.find(key);
  if (it == obj.end()) {
    throw std::out_of_range("JsonValue key not found: " + std::string(key));
  }
  return it->second;
}

JsonValue& JsonValue::operator[](std::size_t idx) {
  if (!std::holds_alternative<Array>(data_)) {
    throw std::runtime_error("JsonValue::operator[](idx) requires an array");
  }
  return std::get<Array>(data_).at(idx);
}

const JsonValue& JsonValue::operator[](std::size_t idx) const {
  if (!std::holds_alternative<Array>(data_)) {
    throw std::runtime_error("JsonValue::operator[](idx) requires an array");
  }
  return std::get<Array>(data_).at(idx);
}

std::size_t JsonValue::erase(std::string_view key) {
  if (!std::holds_alternative<Object>(data_)) {
    return 0U;
  }
  auto& obj = std::get<Object>(data_);
  const auto it = obj.find(key);
  if (it == obj.end()) {
    return 0U;
  }
  obj.erase(it);
  return 1U;
}

void JsonValue::push_back(JsonValue val) {
  if (std::holds_alternative<std::monostate>(data_)) {
    data_ = Array{};
  }
  if (!std::holds_alternative<Array>(data_)) {
    throw std::runtime_error("JsonValue::push_back requires an array");
  }
  std::get<Array>(data_).push_back(std::move(val));
}

std::size_t JsonValue::size() const noexcept {
  if (std::holds_alternative<Array>(data_)) {
    return std::get<Array>(data_).size();
  }
  if (std::holds_alternative<Object>(data_)) {
    return std::get<Object>(data_).size();
  }
  if (std::holds_alternative<std::monostate>(data_)) {
    return 0U;
  }
  return 1U;
}

bool JsonValue::empty() const noexcept { return size() == 0U; }

void JsonValue::dump_into(std::string& out) const {
  if (std::holds_alternative<std::monostate>(data_)) {
    out.append("null");
  } else if (std::holds_alternative<bool>(data_)) {
    out.append(std::get<bool>(data_) ? "true" : "false");
  } else if (std::holds_alternative<int64_t>(data_)) {
    out.append(std::to_string(std::get<int64_t>(data_)));
  } else if (std::holds_alternative<uint64_t>(data_)) {
    out.append(std::to_string(std::get<uint64_t>(data_)));
  } else if (std::holds_alternative<double>(data_)) {
    const double d = std::get<double>(data_);
    if (!std::isfinite(d)) {
      out.append("null");
    } else {
      std::ostringstream oss;
      oss.imbue(std::locale::classic());
      oss << std::setprecision(17) << d;
      std::string s = oss.str();
      if (s.find('.') == std::string::npos &&
          s.find('e') == std::string::npos &&
          s.find('E') == std::string::npos) {
        s.append(".0");
      }
      out.append(s);
    }
  } else if (std::holds_alternative<std::string>(data_)) {
    dump_escaped_string(out, std::get<std::string>(data_));
  } else if (std::holds_alternative<Array>(data_)) {
    const auto& arr = std::get<Array>(data_);
    out.push_back('[');
    for (std::size_t i = 0; i < arr.size(); ++i) {
      if (i > 0U) {
        out.push_back(',');
      }
      arr[i].dump_into(out);
    }
    out.push_back(']');
  } else if (std::holds_alternative<Object>(data_)) {
    const auto& obj = std::get<Object>(data_);
    out.push_back('{');
    bool first = true;
    for (const auto& [k, v] : obj) {
      if (!first) {
        out.push_back(',');
      }
      first = false;
      dump_escaped_string(out, k);
      out.push_back(':');
      v.dump_into(out);
    }
    out.push_back('}');
  }
}

std::string JsonValue::dump() const {
  std::string out;
  dump_into(out);
  return out;
}

}  // namespace ui
