#include "grw/json.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace grw::json {

namespace {
const Value kNull{};

struct Parser {
  std::string_view s;
  size_t i = 0;
  std::string err;

  void ws() {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++;
  }
  bool fail(const char* m) {
    if (err.empty()) err = std::string(m) + " (position " + std::to_string(i) + ")";
    return false;
  }
  static void utf8(std::string& out, unsigned cp) {
    if (cp < 0x80) out += char(cp);
    else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
    else { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
  }
  bool str(std::string& out) {
    if (s[i] != '"') return fail("chaîne attendue");
    i++;
    while (i < s.size() && s[i] != '"') {
      char c = s[i++];
      if (c != '\\') { out += c; continue; }
      if (i >= s.size()) return fail("échappement incomplet");
      char e = s[i++];
      switch (e) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {
          if (i + 4 > s.size()) return fail("\\u incomplet");
          unsigned cp = std::strtoul(std::string(s.substr(i, 4)).c_str(), nullptr, 16);
          i += 4;
          utf8(out, cp);
          break;
        }
        default: out += e;
      }
    }
    if (i >= s.size()) return fail("chaîne non terminée");
    i++;
    return true;
  }
  bool value(Value& v) {
    ws();
    if (i >= s.size()) return fail("fin inattendue");
    char c = s[i];
    if (c == '{') {
      v.type = Value::Type::Object;
      i++;
      ws();
      if (i < s.size() && s[i] == '}') { i++; return true; }
      for (;;) {
        ws();
        std::string k;
        if (!str(k)) return false;
        ws();
        if (i >= s.size() || s[i] != ':') return fail("':' attendu");
        i++;
        v.obj.emplace_back(std::move(k), Value{});
        if (!value(v.obj.back().second)) return false;
        ws();
        if (i < s.size() && s[i] == ',') { i++; continue; }
        if (i < s.size() && s[i] == '}') { i++; return true; }
        return fail("',' ou '}' attendu");
      }
    }
    if (c == '[') {
      v.type = Value::Type::Array;
      i++;
      ws();
      if (i < s.size() && s[i] == ']') { i++; return true; }
      for (;;) {
        v.arr.emplace_back();
        if (!value(v.arr.back())) return false;
        ws();
        if (i < s.size() && s[i] == ',') { i++; continue; }
        if (i < s.size() && s[i] == ']') { i++; return true; }
        return fail("',' ou ']' attendu");
      }
    }
    if (c == '"') { v.type = Value::Type::String; return str(v.str); }
    if (s.substr(i, 4) == "true") { v.type = Value::Type::Bool; v.b = true; i += 4; return true; }
    if (s.substr(i, 5) == "false") { v.type = Value::Type::Bool; v.b = false; i += 5; return true; }
    if (s.substr(i, 4) == "null") { v.type = Value::Type::Null; i += 4; return true; }
    // number: strtod reads back exactly the shortest representation written by JSON.stringify
    size_t j = i;
    while (j < s.size() && (std::isdigit((unsigned char)s[j]) || s[j] == '-' || s[j] == '+' || s[j] == '.' || s[j] == 'e' || s[j] == 'E')) j++;
    if (j == i) return fail("valeur inattendue");
    v.type = Value::Type::Number;
    v.num = std::strtod(std::string(s.substr(i, j - i)).c_str(), nullptr);
    i = j;
    return true;
  }
};
}  // namespace

const Value* Value::find(std::string_view key) const {
  if (type != Type::Object) return nullptr;
  for (auto& [k, v] : obj)
    if (k == key) return &v;
  return nullptr;
}
const Value& Value::operator[](std::string_view key) const {
  const Value* v = find(key);
  return v ? *v : kNull;
}
const Value& Value::operator[](size_t idx) const {
  return type == Type::Array && idx < arr.size() ? arr[idx] : kNull;
}

Value parse(std::string_view text, std::string* err) {
  Parser p{text};
  Value v;
  if (!p.value(v)) {
    if (err) *err = p.err;
    return {};
  }
  return v;
}

Value parseFile(const std::string& path, std::string* err) {
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    if (err) *err = "fichier introuvable : " + path;
    return {};
  }
  std::stringstream ss;
  ss << f.rdbuf();
  return parse(ss.str(), err);
}

}  // namespace grw::json
