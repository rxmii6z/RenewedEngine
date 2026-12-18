// Minimal JSON reader (data exported by tools/export-native.ts). No writing, no escaped unicode outside the BMP.
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace grw::json {

struct Value {
  enum class Type { Null, Bool, Number, String, Array, Object };
  Type type = Type::Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<Value> arr;
  std::vector<std::pair<std::string, Value>> obj;

  bool isNull() const { return type == Type::Null; }
  bool isNumber() const { return type == Type::Number; }
  bool isArray() const { return type == Type::Array; }
  bool isObject() const { return type == Type::Object; }
  /** member of an object (nullptr if missing) */
  const Value* find(std::string_view key) const;
  /** element / member, or a shared null value if missing */
  const Value& operator[](std::string_view key) const;
  const Value& operator[](size_t i) const;
  size_t size() const { return type == Type::Array ? arr.size() : type == Type::Object ? obj.size() : 0; }
  double number(double def = 0) const { return type == Type::Number ? num : def; }
  bool boolean(bool def = false) const { return type == Type::Bool ? b : def; }
  const std::string& string() const { return str; }
};

/** Parses a JSON text. On error, returns a null value and fills `err`. */
Value parse(std::string_view text, std::string* err = nullptr);
/** Reads and parses a file. */
Value parseFile(const std::string& path, std::string* err = nullptr);

}  // namespace grw::json
