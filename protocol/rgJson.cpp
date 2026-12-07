#include "rgJson.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace w2sdl
{

namespace
{

void appendEscapedString(std::string& out, const std::string& s)
{
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
}

void appendUtf8(std::string& out, uint32_t cp)
{
  if (cp <= 0x7Fu) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FFu) {
    out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  } else if (cp <= 0xFFFFu) {
    out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  } else if (cp <= 0x10FFFFu) {
    out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  }
}

class JsonParser
{
public:
  explicit JsonParser(std::string_view src) : mySrc(src) {}

  bool parseRoot(RgJsonValue& out)
  {
    skipWs();
    if (!parseValue(out, 0)) return false;
    skipWs();
    return myPos == mySrc.size();
  }

private:
  static constexpr int kMaxDepth = 128;

  void skipWs()
  {
    while (myPos < mySrc.size()) {
      const char c = mySrc[myPos];
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        ++myPos;
      } else {
        break;
      }
    }
  }

  bool consume(char ch)
  {
    if (myPos < mySrc.size() && mySrc[myPos] == ch) {
      ++myPos;
      return true;
    }
    return false;
  }

  bool parseHex4(uint32_t& out)
  {
    if (myPos + 4 > mySrc.size()) return false;
    uint32_t val = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = mySrc[myPos + static_cast<size_t>(i)];
      val <<= 4;
      if (c >= '0' && c <= '9') {
        val |= static_cast<uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        val |= static_cast<uint32_t>(10 + (c - 'a'));
      } else if (c >= 'A' && c <= 'F') {
        val |= static_cast<uint32_t>(10 + (c - 'A'));
      } else {
        return false;
      }
    }
    myPos += 4;
    out = val;
    return true;
  }

  bool parseStringRaw(std::string& out)
  {
    if (!consume('"')) return false;
    out.clear();
    while (myPos < mySrc.size()) {
      const char c = mySrc[myPos++];
      if (c == '"') {
        return true;
      }
      if (static_cast<unsigned char>(c) < 0x20) {
        return false;
      }
      if (c == '\\') {
        if (myPos >= mySrc.size()) return false;
        const char esc = mySrc[myPos++];
        switch (esc) {
          case '"':  out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/':  out.push_back('/'); break;
          case 'b':  out.push_back('\b'); break;
          case 'f':  out.push_back('\f'); break;
          case 'n':  out.push_back('\n'); break;
          case 'r':  out.push_back('\r'); break;
          case 't':  out.push_back('\t'); break;
          case 'u': {
            uint32_t cp = 0;
            if (!parseHex4(cp)) return false;
            if (cp >= 0xD800u && cp <= 0xDBFFu &&
                myPos + 2 <= mySrc.size() && mySrc[myPos] == '\\' && mySrc[myPos + 1] == 'u') {
              myPos += 2;
              uint32_t low = 0;
              if (!parseHex4(low)) return false;
              if (low >= 0xDC00u && low <= 0xDFFFu) {
                cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
              }
            }
            appendUtf8(out, cp);
            break;
          }
          default:
            return false;
        }
      } else {
        out.push_back(c);
      }
    }
    return false;
  }

  bool parseNumber(RgJsonValue& out)
  {
    const size_t start = myPos;
    if (myPos < mySrc.size() && mySrc[myPos] == '-') ++myPos;
    if (myPos >= mySrc.size()) return false;
    if (mySrc[myPos] == '0') {
      ++myPos;
    } else if (mySrc[myPos] >= '1' && mySrc[myPos] <= '9') {
      while (myPos < mySrc.size() && mySrc[myPos] >= '0' && mySrc[myPos] <= '9') ++myPos;
    } else {
      return false;
    }
    if (myPos < mySrc.size() && mySrc[myPos] == '.') {
      ++myPos;
      if (myPos >= mySrc.size() || mySrc[myPos] < '0' || mySrc[myPos] > '9') return false;
      while (myPos < mySrc.size() && mySrc[myPos] >= '0' && mySrc[myPos] <= '9') ++myPos;
    }
    if (myPos < mySrc.size() && (mySrc[myPos] == 'e' || mySrc[myPos] == 'E')) {
      ++myPos;
      if (myPos < mySrc.size() && (mySrc[myPos] == '+' || mySrc[myPos] == '-')) ++myPos;
      if (myPos >= mySrc.size() || mySrc[myPos] < '0' || mySrc[myPos] > '9') return false;
      while (myPos < mySrc.size() && mySrc[myPos] >= '0' && mySrc[myPos] <= '9') ++myPos;
    }
    const std::string token(mySrc.substr(start, myPos - start));
    char* endPtr = nullptr;
    const double v = std::strtod(token.c_str(), &endPtr);
    if (endPtr == token.c_str() || *endPtr != '\0' || !std::isfinite(v)) {
      return false;
    }
    out = RgJsonValue::number(v);
    return true;
  }

  bool parseValue(RgJsonValue& out, int depth)
  {
    if (depth > kMaxDepth) return false;
    skipWs();
    if (myPos >= mySrc.size()) return false;

    const char c = mySrc[myPos];
    if (c == 'n') {
      if (mySrc.substr(myPos, 4) == "null") {
        myPos += 4;
        out = RgJsonValue::null();
        return true;
      }
      return false;
    }
    if (c == 't') {
      if (mySrc.substr(myPos, 4) == "true") {
        myPos += 4;
        out = RgJsonValue::boolean(true);
        return true;
      }
      return false;
    }
    if (c == 'f') {
      if (mySrc.substr(myPos, 5) == "false") {
        myPos += 5;
        out = RgJsonValue::boolean(false);
        return true;
      }
      return false;
    }
    if (c == '"') {
      std::string s;
      if (!parseStringRaw(s)) return false;
      out = RgJsonValue::string(std::move(s));
      return true;
    }
    if (c == '[') {
      ++myPos;
      RgJsonValue::ArrayType arr;
      skipWs();
      if (consume(']')) {
        out = RgJsonValue::array(std::move(arr));
        return true;
      }
      while (true) {
        RgJsonValue elem;
        if (!parseValue(elem, depth + 1)) return false;
        arr.push_back(std::move(elem));
        skipWs();
        if (consume(']')) {
          out = RgJsonValue::array(std::move(arr));
          return true;
        }
        if (!consume(',')) return false;
      }
    }
    if (c == '{') {
      ++myPos;
      RgJsonValue::ObjectType obj;
      skipWs();
      if (consume('}')) {
        out = RgJsonValue::object(std::move(obj));
        return true;
      }
      while (true) {
        skipWs();
        std::string key;
        if (!parseStringRaw(key)) return false;
        skipWs();
        if (!consume(':')) return false;
        RgJsonValue val;
        if (!parseValue(val, depth + 1)) return false;
        obj[std::move(key)] = std::move(val);
        skipWs();
        if (consume('}')) {
          out = RgJsonValue::object(std::move(obj));
          return true;
        }
        if (!consume(',')) return false;
      }
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      return parseNumber(out);
    }
    return false;
  }

  std::string_view mySrc;
  size_t myPos = 0;
};

} // namespace

const RgJsonValue& RgJsonValue::get(const std::string& key) const
{
  static const RgJsonValue kNull;
  if (myType != Type::Object) return kNull;
  auto it = myObject.find(key);
  return (it != myObject.end()) ? it->second : kNull;
}

std::string RgJsonValue::dump() const
{
  std::string out;
  dumpTo(out);
  return out;
}

void RgJsonValue::dumpTo(std::string& out) const
{
  switch (myType) {
    case Type::Null:
      out += "null";
      break;
    case Type::Bool:
      out += myBool ? "true" : "false";
      break;
    case Type::Number: {
      if (!std::isfinite(myNumber)) {
        out += "null";
        break;
      }
      const double rounded = std::round(myNumber);
      if (std::fabs(myNumber - rounded) == 0.0 &&
          rounded >= -9007199254740991.0 &&
          rounded <= 9007199254740991.0) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(rounded));
        out += buf;
      } else {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.15g", myNumber);
        out += buf;
      }
      break;
    }
    case Type::String:
      appendEscapedString(out, myString);
      break;
    case Type::Array: {
      out.push_back('[');
      for (size_t i = 0; i < myArray.size(); ++i) {
        if (i > 0) out.push_back(',');
        myArray[i].dumpTo(out);
      }
      out.push_back(']');
      break;
    }
    case Type::Object: {
      out.push_back('{');
      bool first = true;
      for (const auto& kv : myObject) {
        if (!first) out.push_back(',');
        first = false;
        appendEscapedString(out, kv.first);
        out.push_back(':');
        kv.second.dumpTo(out);
      }
      out.push_back('}');
      break;
    }
  }
}

bool RgJsonValue::parse(std::string_view text, RgJsonValue& out)
{
  JsonParser parser(text);
  return parser.parseRoot(out);
}

} // namespace w2sdl
