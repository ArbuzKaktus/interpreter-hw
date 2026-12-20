#pragma once

#include "Visitor.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>
#include <utility>
#include <variant>

struct Expression {
    virtual void accept(NodeVisitor& visitor) = 0;
    virtual ~Expression() = default;
};

struct Statement {
    virtual void accept(NodeVisitor& visitor) = 0;
    virtual ~Statement() = default;
};

struct Pattern {
    virtual void accept(NodeVisitor& visitor) = 0;
    virtual ~Pattern() = default;
};


using ExprPtr = std::unique_ptr<Expression>;
using StmtPtr = std::unique_ptr<Statement>;
using PatternPtr = std::unique_ptr<Pattern>;


struct IdentifierExpr final : Expression {
    std::string name;

    explicit IdentifierExpr(std::string name)
        : name(std::move(name)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct LiteralExpr final : Expression {
    enum class Kind {
        Number,
        String,
        Character
    };

    Kind kind;
    std::string value;

    LiteralExpr(Kind kind, std::string value)
        : kind(kind)
        , value(std::move(value)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct BinaryExpr final : Expression {
    ExprPtr left;
    std::string op;
    ExprPtr right;

    BinaryExpr(
        ExprPtr left,
        std::string op,
        ExprPtr right
    )
        : left(std::move(left))
        , op(std::move(op))
        , right(std::move(right)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct CallExpr final : Expression {
    ExprPtr callee;
    std::vector<ExprPtr> arguments;

    CallExpr(
        ExprPtr callee,
        std::vector<ExprPtr> arguments
    )
        : callee(std::move(callee))
        , arguments(std::move(arguments)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct IndexExpr final : Expression {
    ExprPtr object;
    ExprPtr index;

    IndexExpr(ExprPtr object, ExprPtr index)
        : object(std::move(object))
        , index(std::move(index)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct LengthExpr final : Expression {
    ExprPtr object;

    explicit LengthExpr(ExprPtr object)
        : object(std::move(object)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct ListExpr final : Expression {
    std::vector<ExprPtr> elements;

    explicit ListExpr(std::vector<ExprPtr> elements)
        : elements(std::move(elements)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct MapExpr final : Expression {
    std::vector<ExprPtr> elements;

    explicit MapExpr(std::vector<ExprPtr> elements)
        : elements(std::move(elements)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct ConstructorExpr final : Expression {
    std::string name;
    std::vector<ExprPtr> arguments;

    ConstructorExpr(
        std::string name,
        std::vector<ExprPtr> arguments
    )
        : name(std::move(name))
        , arguments(std::move(arguments)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct BlockStmt final : Statement {
    std::vector<StmtPtr> statements;

    explicit BlockStmt(std::vector<StmtPtr> statements)
        : statements(std::move(statements)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct ReadStmt final : Statement {
    std::string identifier;

    explicit ReadStmt(std::string identifier)
        : identifier(std::move(identifier)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct WriteStmt final : Statement {
    ExprPtr expression;

    explicit WriteStmt(ExprPtr expression)
        : expression(std::move(expression)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct ExprStmt final : Statement {
    ExprPtr expression;

    explicit ExprStmt(ExprPtr expression)
        : expression(std::move(expression)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct AssignStmt final : Statement {
    ExprPtr target;
    std::string op;
    ExprPtr value;

    AssignStmt(
        ExprPtr target,
        std::string op,
        ExprPtr value
    )
        : target(std::move(target))
        , op(std::move(op))
        , value(std::move(value)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct SetElemStmt final : Statement {
    ExprPtr object;
    ExprPtr index;
    ExprPtr value;

    SetElemStmt(
        ExprPtr object,
        ExprPtr index,
        ExprPtr value
    )
        : object(std::move(object))
        , index(std::move(index))
        , value(std::move(value)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct WhileStmt final : Statement {
    ExprPtr condition;
    StmtPtr body;

    WhileStmt(ExprPtr condition, StmtPtr body)
        : condition(std::move(condition))
        , body(std::move(body)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct DoWhileStmt final : Statement {
    StmtPtr body;
    ExprPtr condition;

    DoWhileStmt(StmtPtr body, ExprPtr condition)
        : body(std::move(body))
        , condition(std::move(condition)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct ForStmt final : Statement {
    StmtPtr initialization;
    ExprPtr condition;
    StmtPtr increment;
    StmtPtr body;

    ForStmt(
        StmtPtr initialization,
        ExprPtr condition,
        StmtPtr increment,
        StmtPtr body
    )
        : initialization(std::move(initialization))
        , condition(std::move(condition))
        , increment(std::move(increment))
        , body(std::move(body)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct IfStmt final : Statement {
    ExprPtr condition;
    StmtPtr then_branch;
    StmtPtr else_branch;

    IfStmt(
        ExprPtr condition,
        StmtPtr then_branch,
        StmtPtr else_branch = nullptr
    )
        : condition(std::move(condition))
        , then_branch(std::move(then_branch))
        , else_branch(std::move(else_branch)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct SkipStmt final : Statement {
    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct ReturnStmt final : Statement {
    ExprPtr value;

    explicit ReturnStmt(ExprPtr value = nullptr)
        : value(std::move(value)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct VarDecl {
    std::string name;
    ExprPtr initializer;

    VarDecl(
        std::string name,
        ExprPtr initializer = nullptr
    )
        : name(std::move(name))
        , initializer(std::move(initializer)) {}
};


struct FunctionDecl {
    std::string name;
    std::vector<std::string> parameters;
    std::unique_ptr<ScopeStmt> body;

    FunctionDecl(
        std::string name,
        std::vector<std::string> parameters,
        std::unique_ptr<ScopeStmt> body
    );
};


struct ScopeStmt final : Statement {
    std::vector<std::variant<VarDecl, FunctionDecl>> declarations;
    std::vector<StmtPtr> statements;

    void ValidateDeclarations() const {
        std::unordered_set<std::string_view> names;
        for (const auto& declaration : declarations) {
            const auto* function = std::get_if<FunctionDecl>(&declaration);
            const auto& name = function ? function->name
                                        : std::get<VarDecl>(declaration).name;
            if (!names.insert(name).second)
                throw std::runtime_error("duplicate declaration: " + name);

            if (!function) continue;
            std::unordered_set<std::string_view> parameters;
            for (const auto& parameter : function->parameters) {
                if (!parameters.insert(parameter).second)
                    throw std::runtime_error("duplicate parameter: " + parameter);
            }
        }
    }

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


inline FunctionDecl::FunctionDecl(
    std::string name,
    std::vector<std::string> parameters,
    std::unique_ptr<ScopeStmt> body
)
    : name(std::move(name))
    , parameters(std::move(parameters))
    , body(std::move(body)) {}


struct WildcardPattern final : Pattern {
    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct NamePattern final : Pattern {
    std::string name;

    explicit NamePattern(std::string name)
        : name(std::move(name)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct LiteralPattern final : Pattern {
    std::string value;

    explicit LiteralPattern(std::string value)
        : value(std::move(value)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct AsPattern final : Pattern {
    std::string name;
    PatternPtr pattern;

    AsPattern(std::string name, PatternPtr pattern)
        : name(std::move(name))
        , pattern(std::move(pattern)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct SequencePattern final : Pattern {
    enum class Kind {
        Array,
        Tuple,
        Record
    };

    Kind kind;
    std::vector<PatternPtr> elements;

    SequencePattern(
        Kind kind,
        std::vector<PatternPtr> elements
    )
        : kind(kind)
        , elements(std::move(elements)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct ConstructorPattern final : Pattern {
    std::string name;
    std::vector<PatternPtr> arguments;

    ConstructorPattern(
        std::string name,
        std::vector<PatternPtr> arguments
    )
        : name(std::move(name))
        , arguments(std::move(arguments)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct TypePattern final : Pattern {
    std::string type;

    explicit TypePattern(std::string type)
        : type(std::move(type)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct NestedPattern final : Pattern {
    PatternPtr left;
    PatternPtr right;

    NestedPattern(PatternPtr left, PatternPtr right)
        : left(std::move(left))
        , right(std::move(right)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};


struct SwitchBranch {
    PatternPtr pattern;
    std::vector<StmtPtr> statements;

    SwitchBranch(
        PatternPtr pattern,
        std::vector<StmtPtr> statements
    )
        : pattern(std::move(pattern))
        , statements(std::move(statements)) {}
};


struct SwitchStmt final : Statement {
    ExprPtr expression;
    std::vector<SwitchBranch> branches;

    SwitchStmt(
        ExprPtr expression,
        std::vector<SwitchBranch> branches
    )
        : expression(std::move(expression))
        , branches(std::move(branches)) {}

    void accept(NodeVisitor& v) override {
        v.Visit(*this);
    }
};
