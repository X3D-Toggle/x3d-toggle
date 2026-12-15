#ifndef X3D_UX_CORE_JSON_LITE_HPP
#define X3D_UX_CORE_JSON_LITE_HPP

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ui {

class JsonParseError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class JsonValue {
 public:
  using parse_error = JsonParseError;
  using Array = std::vector<JsonValue>;
  using Object = std::map<std::string, JsonValue, std::less<>>;

  class ConstObjectIter {
   public:
    ConstObjectIter() = default;
    explicit ConstObjectIter(Object::const_iterator it) noexcept : it_(it) {}

    const JsonValue& operator*() const noexcept { return it_->second; }
    const JsonValue* operator->() const noexcept { return &it_->second; }
    const std::string& key() const noexcept { return it_->first; }

    ConstObjectIter& operator++() noexcept {
      ++it_;
      return *this;
    }

    bool operator==(const ConstObjectIter& other) const noexcept {
      return it_ == other.it_;
    }
    bool operator!=(const ConstObjectIter& other) const noexcept {
      return it_ != other.it_;
    }

   private:
    Object::const_iterator it_;
  };

  JsonValue() noexcept : data_(std::monostate{}) {}
  JsonValue(std::nullptr_t) noexcept : data_(std::monostate{}) {}
  JsonValue(bool v) noexcept : data_(v) {}
  JsonValue(int v) noexcept : data_(static_cast<int64_t>(v)) {}
  JsonValue(int64_t v) noexcept : data_(v) {}
  JsonValue(uint64_t v) noexcept : data_(v) {}
  JsonValue(double v) noexcept : data_(v) {}
  JsonValue(const char* v) : data_(v ? std::string(v) : std::string()) {}
  JsonValue(std::string_view v) : data_(std::string(v)) {}
  JsonValue(std::string v) noexcept : data_(std::move(v)) {}
  JsonValue(Array v) noexcept : data_(std::move(v)) {}
  JsonValue(Object v) noexcept : data_(std::move(v)) {}

  static JsonValue array(Array items = {}) {
    return JsonValue(std::move(items));
  }

  static JsonValue object(
      std::initializer_list<std::pair<std::string, JsonValue>> items = {});

  static JsonValue parse(std::string_view input);
  static JsonValue parse(const char* begin, const char* end) {
    if (begin == nullptr || end == nullptr || end < begin) {
      throw JsonParseError("invalid input range");
    }
    return parse(std::string_view(begin, static_cast<std::size_t>(end - begin)));
  }

  [[nodiscard]] bool is_null() const noexcept {
    return std::holds_alternative<std::monostate>(data_);
  }
  [[nodiscard]] bool is_boolean() const noexcept {
    return std::holds_alternative<bool>(data_);
  }
  [[nodiscard]] bool is_number_integer() const noexcept {
    return std::holds_alternative<int64_t>(data_) ||
           std::holds_alternative<uint64_t>(data_);
  }
  [[nodiscard]] bool is_number_unsigned() const noexcept {
    return std::holds_alternative<uint64_t>(data_);
  }
  [[nodiscard]] bool is_number_float() const noexcept {
    return std::holds_alternative<double>(data_);
  }
  [[nodiscard]] bool is_number() const noexcept {
    return is_number_integer() || is_number_float();
  }
  [[nodiscard]] bool is_string() const noexcept {
    return std::holds_alternative<std::string>(data_);
  }
  [[nodiscard]] bool is_array() const noexcept {
    return std::holds_alternative<Array>(data_);
  }
  [[nodiscard]] bool is_object() const noexcept {
    return std::holds_alternative<Object>(data_);
  }

  template <typename T>
  [[nodiscard]] T get() const;

  [[nodiscard]] ConstObjectIter find(std::string_view key) const;
  [[nodiscard]] ConstObjectIter end() const;
  [[nodiscard]] bool contains(std::string_view key) const;

  JsonValue& operator[](std::string_view key);
  const JsonValue& operator[](std::string_view key) const;

  JsonValue& operator[](std::size_t idx);
  const JsonValue& operator[](std::size_t idx) const;

  std::size_t erase(std::string_view key);
  void push_back(JsonValue val);

  [[nodiscard]] std::size_t size() const noexcept;
  [[nodiscard]] bool empty() const noexcept;

  [[nodiscard]] std::string dump() const;

 private:
  using Storage = std::variant<std::monostate, bool, int64_t, uint64_t, double,
                               std::string, Array, Object>;
  Storage data_;

  static const Object& empty_object() noexcept;
  void dump_into(std::string& out) const;
};

template <>
[[nodiscard]] bool JsonValue::get<bool>() const;
template <>
[[nodiscard]] int64_t JsonValue::get<int64_t>() const;
template <>
[[nodiscard]] uint64_t JsonValue::get<uint64_t>() const;
template <>
[[nodiscard]] double JsonValue::get<double>() const;
template <>
[[nodiscard]] std::string JsonValue::get<std::string>() const;

}  // namespace ui

#endif  // X3D_UX_CORE_JSON_LITE_HPP
