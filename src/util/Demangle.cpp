// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "Demangle.h"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace util {

namespace {

// Recursive descent parser for the subset of the Itanium C++ ABI mangling grammar that is needed
// for data symbols (https://itanium-cxx-abi.github.io/cxx-abi/abi.html#mangling)
class Parser
{
public:
  explicit Parser(std::string_view s) : s_(s) { }

  std::optional<std::string> run()
  {
    if (!consume("_Z")) {
      return std::nullopt;
    }
    std::string r = (peek() == 'T' || (peek() == 'G' && (peek(1) == 'V' || peek(1) == 'R'))) ? specialName()
                                                                                              : encoding();
    if (ok_ && peek() == '.') {   // vendor suffix: ".constprop.0", ".lto_priv.0" ...
      r += " [clone " + std::string(s_.substr(p_)) + "]";
      p_ = s_.size();
    }
    if (!ok_ || !eof() || r.empty()) {
      return std::nullopt;
    }
    return r;
  }

private:
  struct NameInfo
  {
    bool        tmpl     = false;   // the name ends with template arguments
    bool        ctorDtor = false;
    std::string cv;                 // cv-qualifiers of a member function (" const")
  };

  // recursion guard for malformed input
  struct Depth
  {
    Parser& p;
    explicit Depth(Parser& parser) : p(parser)
    {
      if (++p.depth_ > maxDepth) {
        p.ok_ = false;
      }
    }
    ~Depth() { --p.depth_; }
    Depth(const Depth&) = delete;
    Depth& operator=(const Depth&) = delete;
  };

  static constexpr int maxDepth = 64;

  bool eof() const { return p_ >= s_.size(); }
  char peek(std::size_t k = 0) const { return p_ + k < s_.size() ? s_[p_ + k] : '\0'; }
  bool consume(char c)
  {
    if (peek() == c) {
      ++p_;
      return true;
    }
    return false;
  }
  bool consume(std::string_view t)
  {
    if (s_.substr(p_, t.size()) == t) {
      p_ += t.size();
      return true;
    }
    return false;
  }
  std::string fail()
  {
    ok_ = false;
    return {};
  }
  void addSub(const std::string& s)
  {
    if (ok_) {
      subs_.push_back(s);
    }
  }

  bool number(std::uint64_t& n)
  {
    if (peek() < '0' || peek() > '9') {
      return false;
    }
    n = 0;
    while (peek() >= '0' && peek() <= '9') {
      if (n > 100000000U) {
        return false;
      }
      n = n * 10U + static_cast<std::uint64_t>(peek() - '0');
      ++p_;
    }
    return true;
  }

  // <encoding> ::= <name> [<bare-function-type>]
  std::string encoding()
  {
    const Depth d(*this);
    NameInfo info;
    const std::string n = name(info);
    if (!ok_ || eof() || peek() == 'E' || peek() == '.') {
      return n;
    }
    // function: template functions mangle their return type first
    if (info.tmpl && !info.ctorDtor) {
      type();
    }
    std::vector<std::string> params;
    while (ok_ && !eof() && peek() != 'E' && peek() != '.') {
      params.push_back(type());
    }
    if (!ok_) {
      return {};
    }
    std::string ps;
    if (!(params.size() == 1U && params[0] == "void")) {
      for (std::size_t i = 0; i < params.size(); ++i) {
        ps += (i ? ", " : "") + params[i];
      }
    }
    return n + "(" + ps + ")" + info.cv;
  }

  std::string specialName()
  {
    if (consume("TV")) return "vtable for " + type();
    if (consume("TT")) return "VTT for " + type();
    if (consume("TI")) return "typeinfo for " + type();
    if (consume("TS")) return "typeinfo name for " + type();
    NameInfo info;
    if (consume("TH")) return "TLS init function for " + name(info);
    if (consume("TW")) return "TLS wrapper function for " + name(info);
    if (consume("GV")) return "guard variable for " + name(info);
    if (consume("GR")) {
      const std::string n = name(info);
      // "GR <name> _" is #0, "GR <name> 0_" is #1 ...
      std::uint64_t seq = 0;
      bool          hasSeq = false;
      while ((peek() >= '0' && peek() <= '9') || (peek() >= 'A' && peek() <= 'Z')) {
        const char c = s_[p_++];
        seq    = seq * 36U + static_cast<std::uint64_t>(c <= '9' ? c - '0' : c - 'A' + 10);
        hasSeq = true;
        if (seq > 100000U) {
          return fail();
        }
      }
      if (!consume('_')) {
        return fail();
      }
      return "reference temporary #" + std::to_string(hasSeq ? seq + 1U : 0U) + " for " + n;
    }
    return fail();   // thunks, transaction clones ...
  }

  // <name> ::= <nested-name> | <local-name> | <unscoped-name> [<template-args>] | <substitution> <template-args>
  std::string name(NameInfo& info)
  {
    const Depth d(*this);
    if (!ok_) {
      return {};
    }
    if (peek() == 'N') {
      return nestedName(info);
    }
    if (peek() == 'Z') {
      return localName(info);
    }
    std::string n;
    if (peek() == 'S' && peek(1) != 't') {
      n = substitution();
      if (peek() != 'I') {
        return fail();   // a plain substitution is not a name
      }
    }
    else {
      const bool isStd = consume("St");
      std::string last;
      n = (isStd ? "std::" : "") + unqualifiedName(last, info);
      if (peek() == 'I') {
        addSub(n);   // <unscoped-template-name>
      }
    }
    if (peek() == 'I') {
      n += templateArgs();
      info.tmpl = true;
    }
    return n;
  }

  // <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <unqualified-name> E
  std::string nestedName(NameInfo& info)
  {
    consume('N');
    std::string cv;
    if (consume('r')) cv = " restrict" + cv;
    if (consume('V')) cv = " volatile" + cv;
    if (consume('K')) cv = " const" + cv;
    if (consume('R')) cv += " &";
    else if (consume('O')) cv += " &&";
    info.cv = cv;

    std::string result;
    std::string last;
    while (ok_ && !consume('E')) {
      if (eof()) {
        return fail();
      }
      info.tmpl     = false;
      info.ctorDtor = false;
      if (peek() == 'S' && peek(1) == 't') {
        p_ += 2;
        result = "std";
        continue;   // "std" itself is not a substitution candidate
      }
      if (peek() == 'S') {
        if (!result.empty()) {
          return fail();
        }
        result = substitution();
        continue;
      }
      if (peek() == 'I') {
        if (result.empty()) {
          return fail();
        }
        result += templateArgs();
        info.tmpl = true;
      }
      else {
        const std::string comp = unqualifiedName(last, info);
        result = result.empty() ? comp : result + "::" + comp;
      }
      if (peek() != 'E') {
        addSub(result);   // every <prefix> and <template-prefix> is substitutable
      }
    }
    return ok_ ? result : std::string();
  }

  // <local-name> ::= Z <encoding> E <entity name> [<discriminator>] | Z <encoding> E s [<discriminator>]
  std::string localName(NameInfo& info)
  {
    consume('Z');
    const std::string fn = encoding();
    if (!ok_ || !consume('E')) {
      return fail();
    }
    std::string entity;
    if (consume('s')) {
      entity = "string literal";
    }
    else {
      entity = name(info);
    }
    // <discriminator> ::= _ <digit> | __ <number> _
    if (consume("__")) {
      std::uint64_t n = 0;
      if (!number(n) || !consume('_')) {
        return fail();
      }
    }
    else if (peek() == '_' && peek(1) >= '0' && peek(1) <= '9') {
      p_ += 2;
    }
    return fn + "::" + entity;
  }

  // source name, ctor / dtor, operator, abi tags; last: the last source name (for ctors)
  std::string unqualifiedName(std::string& last, NameInfo& info)
  {
    consume('L');   // internal linkage (GCC)
    std::string n;
    const char c = peek();
    if (c >= '0' && c <= '9') {
      n    = sourceName();
      last = n;
    }
    else if (c == 'C' && peek(1) >= '1' && peek(1) <= '5') {
      p_ += 2;
      n = last;
      info.ctorDtor = true;
    }
    else if (c == 'D' && peek(1) >= '0' && peek(1) <= '5') {
      p_ += 2;
      n = "~" + last;
      info.ctorDtor = true;
    }
    else if (c >= 'a' && c <= 'z') {
      n = operatorName();
    }
    else {
      return fail();
    }
    while (ok_ && n.size() && consume('B')) {
      n += "[abi:" + sourceName() + "]";
    }
    if (n.empty()) {
      return fail();
    }
    return n;
  }

  std::string sourceName()
  {
    std::uint64_t len = 0;
    if (!number(len) || len == 0 || len > s_.size() - p_) {
      return fail();
    }
    std::string id(s_.substr(p_, static_cast<std::size_t>(len)));
    p_ += static_cast<std::size_t>(len);
    if (id.rfind("_GLOBAL__N", 0) == 0) {
      return "(anonymous namespace)";
    }
    return id;
  }

  std::string operatorName()
  {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 44> ops { {
      { "nw", "new" }, { "na", "new[]" }, { "dl", "delete" }, { "da", "delete[]" }, { "ps", "+" },
      { "ng", "-" }, { "ad", "&" }, { "de", "*" }, { "co", "~" }, { "pl", "+" }, { "mi", "-" },
      { "ml", "*" }, { "dv", "/" }, { "rm", "%" }, { "an", "&" }, { "or", "|" }, { "eo", "^" },
      { "aS", "=" }, { "pL", "+=" }, { "mI", "-=" }, { "mL", "*=" }, { "dV", "/=" }, { "rM", "%=" },
      { "aN", "&=" }, { "oR", "|=" }, { "eO", "^=" }, { "ls", "<<" }, { "rs", ">>" }, { "lS", "<<=" },
      { "rS", ">>=" }, { "eq", "==" }, { "ne", "!=" }, { "lt", "<" }, { "gt", ">" }, { "le", "<=" },
      { "ge", ">=" }, { "ss", "<=>" }, { "nt", "!" }, { "aa", "&&" }, { "oo", "||" }, { "pp", "++" },
      { "mm", "--" }, { "cl", "()" }, { "ix", "[]" },
    } };
    const std::string_view code = s_.substr(p_, 2);
    for (const auto& [m, text] : ops) {
      if (m == code) {
        p_ += 2;
        return "operator" + std::string(text);
      }
    }
    return fail();   // conversion operators, literals ...
  }

  // <template-args> ::= I <template-arg>+ E
  std::string templateArgs()
  {
    const Depth d(*this);
    consume('I');
    std::vector<std::string> args;
    std::string r = "<";
    while (ok_ && !consume('E')) {
      if (eof()) {
        return fail();
      }
      args.push_back(peek() == 'L' ? literal() : type());
      r += (args.size() > 1U ? ", " : "") + args.back();
    }
    tmplArgs_ = std::move(args);   // referenced by T_ in the function parameters
    if (!ok_) {
      return {};
    }
    return r + (r.back() == '>' ? " >" : ">");   // c++filt style
  }

  // <expr-primary> ::= L <type> <value number> E
  std::string literal()
  {
    consume('L');
    if (peek() == '_') {
      return fail();   // external names
    }
    const char tc = peek();
    const std::string t = type();
    const bool neg = consume('n');
    std::uint64_t v = 0;
    if (!ok_ || !number(v) || !consume('E')) {
      return fail();
    }
    const std::string n = (neg ? "-" : "") + std::to_string(v);
    switch (tc) {
      case 'b' : return v ? "true" : "false";
      case 'i' : return n;
      case 'j' : return n + "u";
      case 'l' : return n + "l";
      case 'm' : return n + "ul";
      case 'x' : return n + "ll";
      case 'y' : return n + "ull";
      default  : return "(" + t + ")" + n;
    }
  }

  std::string substitution()
  {
    consume('S');
    switch (peek()) {
      case 'a' : ++p_; return "std::allocator";
      case 'b' : ++p_; return "std::basic_string";
      case 's' : ++p_; return "std::string";
      case 'i' : ++p_; return "std::istream";
      case 'o' : ++p_; return "std::ostream";
      case 'd' : ++p_; return "std::iostream";
      default  : break;
    }
    std::size_t index = 0;
    if (!consume('_')) {
      std::uint64_t seq = 0;
      while ((peek() >= '0' && peek() <= '9') || (peek() >= 'A' && peek() <= 'Z')) {
        const char c = s_[p_++];
        seq = seq * 36U + static_cast<std::uint64_t>(c <= '9' ? c - '0' : c - 'A' + 10);
        if (seq > 100000U) {
          return fail();
        }
      }
      if (!consume('_')) {
        return fail();
      }
      index = static_cast<std::size_t>(seq) + 1U;
    }
    if (index >= subs_.size()) {
      return fail();
    }
    return subs_[index];
  }

  std::string type()
  {
    const Depth d(*this);
    if (!ok_ || eof()) {
      return fail();
    }
    static constexpr std::array<std::pair<char, std::string_view>, 21> builtins { {
      { 'v', "void" }, { 'w', "wchar_t" }, { 'b', "bool" }, { 'c', "char" }, { 'a', "signed char" },
      { 'h', "unsigned char" }, { 's', "short" }, { 't', "unsigned short" }, { 'i', "int" },
      { 'j', "unsigned int" }, { 'l', "long" }, { 'm', "unsigned long" }, { 'x', "long long" },
      { 'y', "unsigned long long" }, { 'n', "__int128" }, { 'o', "unsigned __int128" }, { 'f', "float" },
      { 'd', "double" }, { 'e', "long double" }, { 'g', "__float128" }, { 'z', "..." },
    } };
    const char c = peek();
    for (const auto& [code, text] : builtins) {
      if (code == c) {
        ++p_;
        return std::string(text);
      }
    }
    std::string r;
    switch (c) {
      case 'D' :
        ++p_;
        switch (peek()) {
          case 'n' : ++p_; return "decltype(nullptr)";
          case 's' : ++p_; return "char16_t";
          case 'i' : ++p_; return "char32_t";
          case 'u' : ++p_; return "char8_t";
          case 'a' : ++p_; return "auto";
          default  : return fail();
        }
      case 'r' :
      case 'V' :
      case 'K' : {
        std::string q;
        if (consume('r')) q = " restrict" + q;
        if (consume('V')) q = " volatile" + q;
        if (consume('K')) q = " const" + q;
        r = type() + q;
        break;
      }
      case 'P' : ++p_; r = type() + "*"; break;
      case 'R' : ++p_; r = type() + "&"; break;
      case 'O' : ++p_; r = type() + "&&"; break;
      case 'A' : {
        ++p_;
        std::uint64_t n = 0;
        if (!number(n) || !consume('_')) {
          return fail();
        }
        r = type() + " [" + std::to_string(n) + "]";
        break;
      }
      case 'S' :
        if (peek(1) != 't') {
          r = substitution();
          if (peek() != 'I') {
            return r;   // already a candidate
          }
          r += templateArgs();
          break;
        }
        [[fallthrough]];
      case 'N' :
      case 'Z' :
      case '0' : case '1' : case '2' : case '3' : case '4' :
      case '5' : case '6' : case '7' : case '8' : case '9' : {
        NameInfo info;
        r = name(info);
        break;
      }
      case 'T' : {
        // <template-param> ::= T_ | T <number> _
        ++p_;
        std::uint64_t n = 0;
        const bool hasNumber = number(n);
        const std::size_t index = hasNumber ? static_cast<std::size_t>(n) + 1U : 0U;
        if (!consume('_') || index >= tmplArgs_.size()) {
          return fail();
        }
        r = tmplArgs_[index];
        break;
      }
      default :
        return fail();   // function types, pointers to members ...
    }
    addSub(r);
    return ok_ ? r : std::string();
  }

  std::string_view         s_;
  std::size_t              p_     = 0;
  bool                     ok_    = true;
  int                      depth_ = 0;
  std::vector<std::string> subs_;
  std::vector<std::string> tmplArgs_;
};

} // namespace


std::optional<std::string> demangle(std::string_view symbol)
{
  if (symbol.rfind("__Z", 0) == 0) {
    symbol.remove_prefix(1);
  }
  return Parser(symbol).run();
}


QString demangled(const QString& symbol)
{
  const QByteArray raw = symbol.toUtf8();
  const auto d = demangle(std::string_view(raw.constData(), static_cast<std::size_t>(raw.size())));
  return d ? QString::fromStdString(*d) : symbol;
}

} // namespace util
