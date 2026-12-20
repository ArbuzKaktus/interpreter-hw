#ifndef HW1_SRC_PARSER_LITERALS_H_
#define HW1_SRC_PARSER_LITERALS_H_

#include <cstdint>
#include <stdexcept>
#include <string>

// Shared decoding of raw literal lexemes produced by the lexer, the parser
// and the JSON AST loader.
inline std::string DecodeString(const std::string& token) {
  return token.substr(1, token.size() - 2);
}

inline std::int64_t DecodeNumber(const std::string& token) {
  try {
    return std::stoll(token);
  } catch (const std::exception&) {
    throw std::runtime_error("const must be a signed 64-bit integer");
  }
}

inline std::int64_t DecodeCharacter(const std::string& token) {
  if (token[1] != '\\') return static_cast<unsigned char>(token[1]);
  switch (token[2]) {
    case 'n':
      return '\n';
    case 't':
      return '\t';
    case 'r':
      return '\r';
    case '0':
      return '\0';
    case '\\':
      return '\\';
    case '\'':
      return '\'';
    default:
      throw std::runtime_error("invalid character escape: " + token);
  }
}

#endif  // HW1_SRC_PARSER_LITERALS_H_
