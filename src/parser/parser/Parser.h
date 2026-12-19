
#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <utility>

#include "Token.h"
#include "../ast/ast.h"

class Parser {
public:
    explicit Parser(std::vector<Token> tokens)
        : tokens_(std::move(tokens)), pos_(0) {}

    std::unique_ptr<ScopeStmt> Parse() {
        Expect(TokenType::kLeftBrace);
        auto result = ParseScopeBody();
        Expect(TokenType::kRightBrace);
        Expect(TokenType::kEof);
        return result;
    }

private:
    std::vector<Token> tokens_;
    size_t pos_;

    const Token& Current() const {
        return tokens_.at(pos_);
    }

    const Token& Peek(size_t offset = 1) const {
        size_t index = pos_ + offset;
        return tokens_.at(index < tokens_.size() ? index : tokens_.size() - 1);
    }

    bool Is(TokenType type) const {
        return Current().type == type;
    }

    bool IsKeyword(const std::string& keyword) const {
        return Is(TokenType::kKeyword) && Current().lexeme == keyword;
    }

    bool IsOperator(const std::string& op) const {
        return Is(TokenType::kOperator) && Current().lexeme == op;
    }

    bool Match(TokenType type) {
        if (!Is(type))
            return false;
        ++pos_;
        return true;
    }

    bool MatchKeyword(const std::string& keyword) {
        if (!IsKeyword(keyword))
            return false;
        ++pos_;
        return true;
    }

    bool MatchOperator(const std::string& op) {
        if (!IsOperator(op))
            return false;
        ++pos_;
        return true;
    }

    Token Expect(TokenType type) {
        if (!Is(type))
            Error("Unexpected token");
        return tokens_[pos_++];
    }

    Token ExpectKeyword(const std::string& keyword) {
        if (!IsKeyword(keyword))
            Error("Expected keyword: " + keyword);
        return tokens_[pos_++];
    }

    Token ExpectOperator(const std::string& op) {
        if (!IsOperator(op))
            Error("Expected operator: " + op);
        return tokens_[pos_++];
    }

    Token ExpectIdentifier() {
        if (!Is(TokenType::kIdentifier))
            Error("Expected identifier");
        return tokens_[pos_++];
    }

    [[noreturn]] void Error(const std::string& message) const {
        throw std::runtime_error(
            message + " at position " + std::to_string(Current().position)
        );
    }

    void OptionalSemicolon() {
        Match(TokenType::kSemicolon);
    }

    std::unique_ptr<ScopeStmt> ParseScopeBody() {
        auto scope = std::make_unique<ScopeStmt>();

        while (IsKeyword("var") || IsKeyword("fun")) {
            if (IsKeyword("var")) {
                auto declarations = ParseVarDecls();
                for (auto& declaration : declarations)
                    scope->variables.push_back(std::move(declaration));
            } else {
                scope->functions.push_back(ParseFunctionDecl());
            }
            Expect(TokenType::kSemicolon);
        }

        while (!Is(TokenType::kRightBrace) && !Is(TokenType::kEof))
            scope->statements.push_back(ParseStatement());

        return scope;
    }

    std::vector<VarDecl> ParseVarDecls() {
        ExpectKeyword("var");

        std::vector<VarDecl> declarations;

        do {
            VarDecl declaration;
            declaration.name = ExpectIdentifier().lexeme;

            if (MatchOperator("="))
                declaration.initializer = ParseExpression();

            declarations.push_back(std::move(declaration));
        } while (Match(TokenType::kComma));

        return declarations;
    }

    FunctionDecl ParseFunctionDecl() {
        ExpectKeyword("fun");

        FunctionDecl function;
        function.name = ExpectIdentifier().lexeme;

        Expect(TokenType::kLeftParen);

        if (!Is(TokenType::kRightParen)) {
            do {
                function.parameters.push_back(ExpectIdentifier().lexeme);
            } while (Match(TokenType::kComma));
        }

        Expect(TokenType::kRightParen);
        function.body = ParseScope();

        return function;
    }

    std::unique_ptr<ScopeStmt> ParseScope() {
        Expect(TokenType::kLeftBrace);
        auto scope = ParseScopeBody();
        Expect(TokenType::kRightBrace);
        return scope;
    }

    StmtPtr ParseStatement() {
        if (Is(TokenType::kLeftBrace))
            return ParseScope();

        if (IsKeyword("read"))
            return ParseRead();

        if (IsKeyword("write"))
            return ParseWrite();

        if (IsKeyword("while"))
            return ParseWhile();

        if (IsKeyword("do"))
            return ParseDoWhile();

        if (IsKeyword("for"))
            return ParseFor();

        if (IsKeyword("if"))
            return ParseIf();

        if (IsKeyword("skip")) {
            ++pos_;
            OptionalSemicolon();
            return std::make_unique<SkipStmt>();
        }

        if (IsKeyword("return"))
            return ParseReturn();

        if (IsKeyword("switch"))
            return ParseSwitch();

        return ParseExpressionStatement();
    }

    StmtPtr ParseRead() {
        ExpectKeyword("read");
        Expect(TokenType::kLeftParen);

        auto identifier = ExpectIdentifier().lexeme;

        Expect(TokenType::kRightParen);
        OptionalSemicolon();

        return std::make_unique<ReadStmt>(ReadStmt{identifier});
    }

    StmtPtr ParseWrite() {
        ExpectKeyword("write");
        Expect(TokenType::kLeftParen);

        auto expression = ParseExpression();

        Expect(TokenType::kRightParen);
        OptionalSemicolon();

        return std::make_unique<WriteStmt>(
            WriteStmt{std::move(expression)}
        );
    }

    StmtPtr ParseWhile() {
        ExpectKeyword("while");
        Expect(TokenType::kLeftParen);

        auto condition = ParseExpression();

        Expect(TokenType::kRightParen);

        auto body = ParseStatement();

        return std::make_unique<WhileStmt>(
            WhileStmt{std::move(condition), std::move(body)}
        );
    }

    StmtPtr ParseDoWhile() {
        ExpectKeyword("do");

        auto body = ParseStatement();

        ExpectKeyword("while");
        Expect(TokenType::kLeftParen);

        auto condition = ParseExpression();

        Expect(TokenType::kRightParen);
        OptionalSemicolon();

        return std::make_unique<DoWhileStmt>(
            DoWhileStmt{std::move(body), std::move(condition)}
        );
    }

    StmtPtr ParseFor() {
        ExpectKeyword("for");
        Expect(TokenType::kLeftParen);

        auto initialization = ParseStatement();
        auto condition = ParseExpression();

        Expect(TokenType::kSemicolon);

        auto increment = ParseStatement();

        Expect(TokenType::kRightParen);

        auto body = ParseStatement();

        return std::make_unique<ForStmt>(
            ForStmt{
                std::move(initialization),
                std::move(condition),
                std::move(increment),
                std::move(body)
            }
        );
    }

    StmtPtr ParseIf() {
        ExpectKeyword("if");
        Expect(TokenType::kLeftParen);

        auto condition = ParseExpression();

        Expect(TokenType::kRightParen);

        auto thenBranch = ParseStatement();
        StmtPtr elseBranch = nullptr;

        if (MatchKeyword("else")) {
            elseBranch = ParseStatement();
        } else if (MatchKeyword("elif")) {
            Expect(TokenType::kLeftParen);
            auto elifCondition = ParseExpression();
            Expect(TokenType::kRightParen);

            auto elifThen = ParseStatement();
            StmtPtr elifElse = nullptr;

            if (MatchKeyword("else") || MatchKeyword("elif")) {
                if (tokens_[pos_ - 1].lexeme == "elif") {
                    --pos_;
                    elifElse = ParseIf();
                } else {
                    elifElse = ParseStatement();
                }
            }

            elseBranch = std::make_unique<IfStmt>(
                IfStmt{
                    std::move(elifCondition),
                    std::move(elifThen),
                    std::move(elifElse)
                }
            );
        }

        return std::make_unique<IfStmt>(
            IfStmt{
                std::move(condition),
                std::move(thenBranch),
                std::move(elseBranch)
            }
        );
    }

    StmtPtr ParseReturn() {
        ExpectKeyword("return");

        ExprPtr value = nullptr;

        if (!Is(TokenType::kSemicolon) &&
            !Is(TokenType::kRightBrace) &&
            !Is(TokenType::kEof)) {
            value = ParseExpression();
        }

        OptionalSemicolon();

        return std::make_unique<ReturnStmt>(
            ReturnStmt{std::move(value)}
        );
    }

    StmtPtr ParseSwitch() {
        ExpectKeyword("switch");
        Expect(TokenType::kLeftParen);

        auto expression = ParseExpression();

        Expect(TokenType::kRightParen);
        Expect(TokenType::kLeftBrace);

        std::vector<SwitchBranch> branches;

        while (MatchKeyword("case")) {
            SwitchBranch branch;
            branch.pattern = ParsePattern();

            Expect(TokenType::kArrow);

            while (!Is(TokenType::kPipe) &&
                   !Is(TokenType::kRightBrace) &&
                   !Is(TokenType::kEof)) {
                branch.statements.push_back(ParseStatement());
            }

            branches.push_back(std::move(branch));
            Match(TokenType::kPipe);
        }

        Expect(TokenType::kRightBrace);
        OptionalSemicolon();

        return std::make_unique<SwitchStmt>(
            SwitchStmt{
                std::move(expression),
                std::move(branches)
            }
        );
    }

    StmtPtr ParseExpressionStatement() {
        auto expression = ParseExpression();

        if (IsOperator("=") || IsCompoundAssignment()) {
            std::string op = Current().lexeme;
            ++pos_;

            auto value = ParseExpression();
            OptionalSemicolon();

            return std::make_unique<AssignStmt>(
                AssignStmt{
                    std::move(expression),
                    std::move(op),
                    std::move(value)
                }
            );
        }

        OptionalSemicolon();

        return std::make_unique<ExprStmt>(
            ExprStmt{std::move(expression)}
        );
    }

    bool IsCompoundAssignment() const {
        if (!Is(TokenType::kOperator))
            return false;

        const auto& op = Current().lexeme;

        return op == "+=" || op == "-=" || op == "*=" ||
               op == "/=" || op == "%=";
    }

    int Precedence(const std::string& op) const {
        if (op == "||") return 1;
        if (op == "&&") return 2;
        if (op == "==" || op == "!=") return 3;
        if (op == "<" || op == ">" || op == "<=" || op == ">=")
            return 4;
        if (op == ":") return 5;
        if (op == "+" || op == "-") return 6;
        if (op == "*" || op == "/" || op == "%") return 7;
        if (op == "!!") return 8;

        return -1;
    }

    ExprPtr ParseExpression(int minPrecedence = 1) {
        auto left = ParsePrimary();

        while (true) {
            if (Is(TokenType::kLeftBracket)) {
                ++pos_;
                auto index = ParseExpression();
                Expect(TokenType::kRightBracket);

                left = std::make_unique<IndexExpr>(
                    IndexExpr{std::move(left), std::move(index)}
                );
                continue;
            }

            if (Is(TokenType::kDot) && Peek().lexeme == "length") {
                ++pos_;
                ++pos_;

                left = std::make_unique<LengthExpr>(
                    LengthExpr{std::move(left)}
                );
                continue;
            }

            if (!Is(TokenType::kOperator))
                break;

            std::string op = Current().lexeme;
            int precedence = Precedence(op);

            if (precedence < minPrecedence)
                break;

            ++pos_;

            auto right = ParseExpression(precedence + 1);

            left = std::make_unique<BinaryExpr>(
                BinaryExpr{
                    std::move(left),
                    op,
                    std::move(right)
                }
            );
        }

        return left;
    }

    ExprPtr ParsePrimary() {
        if (Is(TokenType::kIdentifier)) {
            std::string name = Current().lexeme;
            ++pos_;

            auto identifier = std::make_unique<IdentifierExpr>(
                IdentifierExpr{name}
            );

            if (Match(TokenType::kLeftParen)) {
                std::vector<ExprPtr> arguments;

                if (!Is(TokenType::kRightParen)) {
                    do {
                        arguments.push_back(ParseExpression());
                    } while (Match(TokenType::kComma));
                }

                Expect(TokenType::kRightParen);

                return std::make_unique<CallExpr>(
                    CallExpr{
                        std::move(identifier),
                        std::move(arguments)
                    }
                );
            }

            return identifier;
        }

        if (Is(TokenType::kUpperIdentifier)) {
            std::string name = Current().lexeme;
            ++pos_;

            std::vector<ExprPtr> arguments;

            if (Match(TokenType::kLeftParen)) {
                if (!Is(TokenType::kRightParen)) {
                    do {
                        arguments.push_back(ParseExpression());
                    } while (Match(TokenType::kComma));
                }

                Expect(TokenType::kRightParen);
            }

            return std::make_unique<ConstructorExpr>(
                ConstructorExpr{name, std::move(arguments)}
            );
        }

        if (Is(TokenType::kNumber)) {
            auto value = Current().lexeme;
            ++pos_;

            return std::make_unique<LiteralExpr>(
                LiteralExpr{LiteralExpr::Kind::Number, value}
            );
        }

        if (Is(TokenType::kString)) {
            auto value = Current().lexeme;
            ++pos_;

            return std::make_unique<LiteralExpr>(
                LiteralExpr{LiteralExpr::Kind::String, value}
            );
        }

        if (Is(TokenType::kChar)) {
            auto value = Current().lexeme;
            ++pos_;

            return std::make_unique<LiteralExpr>(
                LiteralExpr{LiteralExpr::Kind::Character, value}
            );
        }

        if (Match(TokenType::kLeftParen)) {
            auto expression = ParseExpression();
            Expect(TokenType::kRightParen);
            return expression;
        }

        if (Match(TokenType::kLeftBracket)) {
            std::vector<ExprPtr> elements;

            if (!Is(TokenType::kRightBracket)) {
                do {
                    elements.push_back(ParseExpression());
                } while (Match(TokenType::kComma));
            }

            Expect(TokenType::kRightBracket);

            return std::make_unique<ListExpr>(
                ListExpr{std::move(elements)}
            );
        }

        if (Match(TokenType::kLeftBrace)) {
            std::vector<ExprPtr> elements;

            if (!Is(TokenType::kRightBrace)) {
                do {
                    elements.push_back(ParseExpression());
                } while (Match(TokenType::kComma));
            }

            Expect(TokenType::kRightBrace);

            return std::make_unique<MapExpr>(
                MapExpr{std::move(elements)}
            );
        }

        Error("Expected expression");
    }

    PatternPtr ParsePattern() {
        auto left = ParsePatternPrimary();

        if (MatchOperator(":")) {
            auto right = ParsePattern();

            return std::make_unique<NestedPattern>(
                NestedPattern{
                    std::move(left),
                    std::move(right)
                }
            );
        }

        return left;
    }

    PatternPtr ParsePatternPrimary() {
        if (IsOperator("_")) {
            ++pos_;
            return std::make_unique<WildcardPattern>();
        }

        if (Match(TokenType::kHash)) {
            std::string type = ExpectIdentifier().lexeme;

            return std::make_unique<TypePattern>(
                TypePattern{type}
            );
        }

        if (Is(TokenType::kNumber) ||
            Is(TokenType::kString) ||
            Is(TokenType::kChar)) {
            auto value = Current().lexeme;
            ++pos_;

            return std::make_unique<LiteralPattern>(
                LiteralPattern{value}
            );
        }

        if (Match(TokenType::kLeftParen)) {
            auto pattern = ParsePattern();
            Expect(TokenType::kRightParen);
            return pattern;
        }

        if (Match(TokenType::kLeftBracket)) {
            std::vector<PatternPtr> elements;

            if (!Is(TokenType::kRightBracket)) {
                do {
                    elements.push_back(ParsePattern());
                } while (Match(TokenType::kComma));
            }

            Expect(TokenType::kRightBracket);

            return std::make_unique<SequencePattern>(
                SequencePattern{
                    SequencePattern::Kind::Array,
                    std::move(elements)
                }
            );
        }

        if (Match(TokenType::kLeftBrace)) {
            std::vector<PatternPtr> elements;

            if (!Is(TokenType::kRightBrace)) {
                do {
                    elements.push_back(ParsePattern());
                } while (Match(TokenType::kComma));
            }

            Expect(TokenType::kRightBrace);

            return std::make_unique<SequencePattern>(
                SequencePattern{
                    SequencePattern::Kind::Record,
                    std::move(elements)
                }
            );
        }

        if (Is(TokenType::kUpperIdentifier)) {
            std::string name = Current().lexeme;
            ++pos_;

            std::vector<PatternPtr> arguments;

            if (Match(TokenType::kLeftParen)) {
                if (!Is(TokenType::kRightParen)) {
                    do {
                        arguments.push_back(ParsePattern());
                    } while (Match(TokenType::kComma));
                }

                Expect(TokenType::kRightParen);
            }

            return std::make_unique<ConstructorPattern>(
                ConstructorPattern{name, std::move(arguments)}
            );
        }

        if (Is(TokenType::kIdentifier)) {
            std::string name = Current().lexeme;
            ++pos_;

            if (Match(TokenType::kAt)) {
                auto pattern = ParsePattern();

                return std::make_unique<AsPattern>(
                    AsPattern{name, std::move(pattern)}
                );
            }

            return std::make_unique<NamePattern>(
                NamePattern{name}
            );
        }

        Error("Expected pattern");
    }
};
