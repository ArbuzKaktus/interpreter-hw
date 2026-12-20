#pragma once

#include "Token.h"

#include <algorithm>
#include <array>
#include <stddef.h>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <stdexcept>
#include <cctype>
#include <utility>

class LexerError : public std::runtime_error {
public:
    LexerError(const std::string& message, size_t position)
        : std::runtime_error(message)
        , position_(position) {}

    [[nodiscard]] size_t GetPosition() const {
        return position_;
    }

private:
    size_t position_;
};

class Lexer {
public:
    explicit Lexer(std::string_view code)
        : source_(code) {}

    std::vector<Token> Tokenize() {
        while (!IsAtEnd()) {
            SkipWhitespace();

            if (IsAtEnd())
                break;

            if (Peek() == '-' && Peek(1) == '-') {
                SkipLineComment();
                continue;
            }

            if (Peek() == '(' && Peek(1) == '*') {
                SkipBlockComment();
                continue;
            }

            char c = Peek();

            if (std::isdigit(static_cast<unsigned char>(c))) {
                TokenizeNumber();
            }
            else if (std::islower(static_cast<unsigned char>(c))) {
                TokenizeIdentifier(false);
            }
            else if (std::isupper(static_cast<unsigned char>(c))) {
                TokenizeIdentifier(true);
            }
            else if (c == '"') {
                TokenizeString();
            }
            else if (c == '\'') {
                TokenizeChar();
            }
            else {
                TokenizePunctuationOrOperator();
            }
        }

        tokens_.emplace_back(
            TokenType::kEof, "", position_
        );

        return std::move(tokens_);
    }

private:
    bool IsAtEnd() const {
        return position_ >= source_.size();
    }

    char Peek(size_t offset = 0) const {
        size_t index = position_ + offset;

        return index < source_.size()
            ? source_[index]
            : '\0';
    }

    char Eat() {
        if (IsAtEnd())
            return '\0';

        return source_[position_++];
    }

    void SkipWhitespace() {
        while (!IsAtEnd() &&
               std::isspace(
                   static_cast<unsigned char>(Peek())
               )) {
            Eat();
        }
    }

    void SkipLineComment() {
        while (!IsAtEnd() && Peek() != '\n')
            Eat();
    }

    void SkipBlockComment() {
        size_t start = position_;

        Eat();
        Eat();

        while (!IsAtEnd()) {
            if (Peek() == '*' && Peek(1) == ')') {
                Eat();
                Eat();
                return;
            }

            Eat();
        }

        throw LexerError("Unterminated block comment", start);
    }

    void TokenizeNumber() {
        size_t start = position_;

        while (std::isdigit(
            static_cast<unsigned char>(Peek())
        )) {
            Eat();
        }

        AddToken(
            TokenType::kNumber,
            start
        );
    }

    void TokenizeIdentifier(bool upper) {
        size_t start = position_;

        while (IsIdentifierCharacter(Peek()))
            Eat();

        const auto word = source_.substr(start, position_ - start);

        if (IsKeyword(word)) {
            AddToken(TokenType::kKeyword, start);
        }
        else {
            AddToken(
                upper
                    ? TokenType::kUpperIdentifier
                    : TokenType::kIdentifier,
                start
            );
        }
    }

    void TokenizeString() {
        size_t start = position_;
        Eat();

        while (!IsAtEnd() && Peek() != '"') {
            if (Peek() == '\\') {
                Eat();

                if (IsAtEnd())
                    break;

                Eat();
            }
            else {
                Eat();
            }
        }

        if (IsAtEnd())
            throw LexerError("Unterminated string", start);

        Eat();

        AddToken(TokenType::kString, start);
    }

    void TokenizeChar() {
        size_t start = position_;
        Eat();

        if (IsAtEnd())
            throw LexerError("Unterminated character", start);

        if (Peek() == '\\') {
            Eat();

            if (IsAtEnd())
                throw LexerError("Invalid character literal", start);

            Eat();
        }
        else {
            Eat();
        }

        if (Peek() != '\'')
            throw LexerError("Invalid character literal", start);

        Eat();

        AddToken(TokenType::kChar, start);
    }

    void TokenizePunctuationOrOperator() {
        size_t start = position_;

        const auto remaining = source_.substr(position_);
        if (remaining.starts_with("->")) {
            position_ += 2;
            AddToken(TokenType::kArrow, start);
            return;
        }

        // Longest match first.
        static constexpr std::string_view operators[] = {
            "!!", "&&",
            "==", "!=", "<=", ">=",
            "+=", "-=", "*=", "/=", "%=",
            "<", ">", "+", "-", "*", "/", "%",
            ":", "=", "_"
        };

        for (auto op : operators) {
            if (remaining.starts_with(op)) {
                position_ += op.size();
                AddToken(TokenType::kOperator, start);
                return;
            }
        }

        static const std::unordered_map<char, TokenType> punctuation = {
            {'(', TokenType::kLeftParen},
            {')', TokenType::kRightParen},
            {'{', TokenType::kLeftBrace},
            {'}', TokenType::kRightBrace},
            {'[', TokenType::kLeftBracket},
            {']', TokenType::kRightBracket},
            {',', TokenType::kComma},
            {';', TokenType::kSemicolon},
            {'.', TokenType::kDot},
            {'|', TokenType::kPipe},
            {'@', TokenType::kAt},
            {'#', TokenType::kHash}
        };

        auto it = punctuation.find(Peek());

        if (it == punctuation.end()) {
            throw LexerError(
                "Unexpected character",
                position_
            );
        }

        Eat();
        AddToken(it->second, start);
    }

    bool IsIdentifierCharacter(char c) const {
        return std::isalnum(
            static_cast<unsigned char>(c)
        ) || c == '_' || c == '\'';
    }

    void AddToken(TokenType type, size_t start) {
        tokens_.emplace_back(
            type,
            std::string(
                source_.substr(start, position_ - start)
            ),
            start
        );
    }

    static bool IsKeyword(std::string_view word) {
        static constexpr auto keywords = std::to_array<std::string_view>({
            "read",
            "write",
            "while",
            "do",
            "for",
            "if",
            "else",
            "elif",
            "skip",
            "switch",
            "case",
            "return",
            "var",
            "fun"
        });

        return std::ranges::contains(keywords, word);
    }

private:
    std::string_view source_;
    size_t position_ = 0;
    std::vector<Token> tokens_;
};
