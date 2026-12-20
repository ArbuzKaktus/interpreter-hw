#pragma once

enum class TokenType {
    kIdentifier,
    kUpperIdentifier,
    kNumber,
    kString,
    kChar,

    kKeyword,

    kOperator,

    kLeftParen,
    kRightParen,
    kLeftBrace,
    kRightBrace,
    kLeftBracket,
    kRightBracket,

    kComma,
    kSemicolon,
    kDot,
    kPipe,
    kArrow,
    kAt,
    kHash,

    kEof
};
