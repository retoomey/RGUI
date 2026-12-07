#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace w2sdl
{

/**
 * Lightweight, dependency-free C++17 JSON value, parser, and serializer
 * shared between rgui_server and the Emscripten web client.
 */
class RgJsonValue
{
public:
  enum class Type
  {
    Null,
    Bool,
    Number,
    String,
    Array,
    Object
  };

  using ArrayType = std::vector<RgJsonValue>;
  using ObjectType = std::map<std::string, RgJsonValue>;

  RgJsonValue() = default;

  static RgJsonValue null() { return RgJsonValue{}; }
  static RgJsonValue boolean(bool v)
  {
    RgJsonValue j;
    j.myType = Type::Bool;
    j.myBool = v;
    return j;
  }
  static RgJsonValue number(double v)
  {
    RgJsonValue j;
    j.myType = Type::Number;
    j.myNumber = v;
    return j;
  }
  static RgJsonValue integer(int64_t v)
  {
    return number(static_cast<double>(v));
  }
  static RgJsonValue string(std::string v)
  {
    RgJsonValue j;
    j.myType = Type::String;
    j.myString = std::move(v);
    return j;
  }
  static RgJsonValue array(ArrayType v = {})
  {
    RgJsonValue j;
    j.myType = Type::Array;
    j.myArray = std::move(v);
    return j;
  }
  static RgJsonValue object(ObjectType v = {})
  {
    RgJsonValue j;
    j.myType = Type::Object;
    j.myObject = std::move(v);
    return j;
  }

  Type type() const { return myType; }
  bool isNull() const { return myType == Type::Null; }
  bool isBool() const { return myType == Type::Bool; }
  bool isNumber() const { return myType == Type::Number; }
  bool isString() const { return myType == Type::String; }
  bool isArray() const { return myType == Type::Array; }
  bool isObject() const { return myType == Type::Object; }

  bool asBool(bool fallback = false) const
  {
    return (myType == Type::Bool) ? myBool : fallback;
  }
  double asDouble(double fallback = 0.0) const
  {
    return (myType == Type::Number) ? myNumber : fallback;
  }
  int64_t asInt64(int64_t fallback = 0) const
  {
    return (myType == Type::Number) ? static_cast<int64_t>(myNumber) : fallback;
  }
  int asInt(int fallback = 0) const
  {
    return (myType == Type::Number) ? static_cast<int>(myNumber) : fallback;
  }
  const std::string& asString() const { return myString; }
  std::string asString(const std::string& fallback) const
  {
    return (myType == Type::String) ? myString : fallback;
  }

  const ArrayType& asArray() const { return myArray; }
  ArrayType& asArrayMut()
  {
    if (myType != Type::Array) {
      myType = Type::Array;
      myArray.clear();
    }
    return myArray;
  }

  const ObjectType& asObject() const { return myObject; }
  ObjectType& asObjectMut()
  {
    if (myType != Type::Object) {
      myType = Type::Object;
      myObject.clear();
    }
    return myObject;
  }

  bool has(const std::string& key) const
  {
    if (myType != Type::Object) return false;
    return myObject.find(key) != myObject.end();
  }

  const RgJsonValue& get(const std::string& key) const;

  void set(const std::string& key, RgJsonValue val)
  {
    asObjectMut()[key] = std::move(val);
  }

  void pushBack(RgJsonValue val)
  {
    asArrayMut().push_back(std::move(val));
  }

  std::string dump() const;
  static bool parse(std::string_view text, RgJsonValue& out);

private:
  void dumpTo(std::string& out) const;

  Type myType = Type::Null;
  bool myBool = false;
  double myNumber = 0.0;
  std::string myString;
  ArrayType myArray;
  ObjectType myObject;
};

} // namespace w2sdl
