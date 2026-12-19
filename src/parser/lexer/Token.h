#include <string>

#include "TokenType.h"

struct Token {
    TokenType type;
    std::string lexeme;
    size_t position;

    Token(TokenType type, std::string lexeme, size_t position)
        : type(type)
        , lexeme(std::move(lexeme))
        , position(position) {}
};