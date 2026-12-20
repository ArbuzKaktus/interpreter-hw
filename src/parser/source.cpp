#include "parser/source.h"

#include <istream>
#include <iterator>
#include <memory>
#include <nlohmann/json.hpp>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "parser/lexer/Lexer.h"
#include "parser/parser/Parser.h"

namespace {
using nlohmann::json;

json Literal(const std::string& token) {
  if (token.front() == '"') return token.substr(1, token.size() - 2);
  if (token.front() != '\'') return std::stoll(token);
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

json Seq(json left, json right) {
  return {{"seq", {{"left", std::move(left)}, {"right", std::move(right)}}}};
}

json Cons(json head, json tail) {
  return {{"sexp", "cons"},
          {"args", json::array({std::move(head), std::move(tail)})}};
}

json Wildcard() { return {{"wildcard", json::array()}}; }

json Bind(const std::string& name, json pattern) {
  return {{"bind", {{"name", name}, {"pattern", std::move(pattern)}}}};
}

class JsonVisitor final : public NodeVisitor {
 public:
  template <typename T>
  json Convert(const std::unique_ptr<T>& node) {
    node->accept(*this);
    return std::move(result_);
  }

 private:
  template <typename T>
  json Arguments(const std::vector<std::unique_ptr<T>>& nodes) {
    auto args = json::array();
    for (const auto& node : nodes) args.push_back(Convert(node));
    return args;
  }

  template <typename T>
  json List(const std::vector<std::unique_ptr<T>>& nodes) {
    json list = {{"sexp", "nil"}, {"args", json::array()}};
    for (const auto& node : std::views::reverse(nodes))
      list = Cons(Convert(node), std::move(list));
    return list;
  }

  json Statements(const std::vector<StmtPtr>& statements) {
    if (statements.empty()) return "skip";
    const auto reversed = std::views::reverse(statements);
    auto body = Convert(reversed.front());
    for (const auto& stmt : reversed | std::views::drop(1))
      body = Seq(Convert(stmt), std::move(body));
    return body;
  }

  void Visit(IdentifierExpr& node) override { result_ = {{"var", node.name}}; }
  void Visit(LiteralExpr& node) override {
    result_ = {{node.kind == LiteralExpr::Kind::String ? "string" : "const",
                Literal(node.value)}};
  }
  void Visit(BinaryExpr& node) override {
    if (node.op == ":") {
      result_ = Cons(Convert(node.left), Convert(node.right));
    } else {
      result_ = {{"binop", node.op},
                 {"left", Convert(node.left)},
                 {"right", Convert(node.right)}};
    }
  }
  void Visit(CallExpr& node) override {
    result_ = {{"call",
                {{"fun", Convert(node.callee).at("var")},
                 {"args", Arguments(node.arguments)}}}};
  }
  void Visit(IndexExpr& node) override {
    result_ = {{"elem", Convert(node.object)}, {"index", Convert(node.index)}};
  }
  void Visit(LengthExpr& node) override {
    result_ = {{"length", Convert(node.object)}};
  }
  void Visit(ListExpr& node) override {
    result_ = {{"array", Arguments(node.elements)}};
  }
  void Visit(MapExpr& node) override { result_ = List(node.elements); }
  void Visit(ConstructorExpr& node) override {
    result_ = {{"sexp", node.name}, {"args", Arguments(node.arguments)}};
  }

  void Visit(BlockStmt& node) override {
    result_ = Statements(node.statements);
  }
  void Visit(ReadStmt& node) override { result_ = {{"read", node.identifier}}; }
  void Visit(WriteStmt& node) override {
    result_ = {{"write", Convert(node.expression)}};
  }
  void Visit(ExprStmt& node) override {
    node.expression->accept(*this);
    if (!result_.contains("call"))
      throw std::runtime_error("expected assignment or call");
  }
  void Visit(AssignStmt& node) override {
    auto target = Convert(node.target);
    auto value = Convert(node.value);
    if (target.contains("var")) {
      json assignment = {{"dst", target.at("var")}, {"src", std::move(value)}};
      if (node.op != "=") assignment["op"] = node.op;
      result_ = {{"assn", std::move(assignment)}};
    } else if (target.contains("elem")) {
      if (node.op != "=")
        value = {{"binop", node.op},
                 {"left", target},
                 {"right", std::move(value)}};
      result_ = {{"set",
                  {{"dst", target.at("elem")},
                   {"idx", target.at("index")},
                   {"value", std::move(value)}}}};
    } else {
      throw std::runtime_error("invalid assignment target");
    }
  }
  void Visit(SetElemStmt& node) override {
    result_ = {{"set",
                {{"dst", Convert(node.object)},
                 {"idx", Convert(node.index)},
                 {"value", Convert(node.value)}}}};
  }
  void Visit(WhileStmt& node) override {
    result_ = {
        {"while",
         {{"cond", Convert(node.condition)}, {"body", Convert(node.body)}}}};
  }
  void Visit(DoWhileStmt& node) override {
    result_ = {
        {"do",
         {{"cond", Convert(node.condition)}, {"body", Convert(node.body)}}}};
  }
  void Visit(ForStmt& node) override {
    auto body = Seq(Convert(node.body), Convert(node.increment));
    result_ =
        Seq(Convert(node.initialization),
            {{"while",
              {{"cond", Convert(node.condition)}, {"body", std::move(body)}}}});
  }
  void Visit(IfStmt& node) override {
    result_ = {{"if",
                {{"cond", Convert(node.condition)},
                 {"then", Convert(node.then_branch)},
                 {"else", node.else_branch ? Convert(node.else_branch)
                                           : json("skip")}}}};
  }
  void Visit(SkipStmt&) override { result_ = "skip"; }
  void Visit(ReturnStmt& node) override {
    result_ = {{"return",
                node.value ? json{{"expr", Convert(node.value)}} : json("")}};
  }
  void Visit(ScopeStmt& node) override {
    auto body = Statements(node.statements);
    if (node.declarations.empty()) {
      result_ = std::move(body);
      return;
    }
    // Prepend initializers from the end so they execute in source order.
    std::vector<json> decls(node.declarations.size());
    for (std::size_t i = decls.size(); i > 0; --i) {
      const auto& declaration = node.declarations[i - 1];
      if (const auto* var = std::get_if<VarDecl>(&declaration)) {
        decls[i - 1] = {{"name", var->name}, {"spec", "var"}};
        if (var->initializer)
          body =
              Seq({{"assn",
                    {{"dst", var->name}, {"src", Convert(var->initializer)}}}},
                  std::move(body));
      } else {
        const auto& fun = std::get<FunctionDecl>(declaration);
        json spec = {
            {"fun", {{"args", fun.parameters}, {"body", Convert(fun.body)}}}};
        decls[i - 1] = {{"name", fun.name}, {"spec", std::move(spec)}};
      }
    }
    result_ = {
        {"scope", {{"decls", std::move(decls)}, {"body", std::move(body)}}}};
  }
  void Visit(SwitchStmt& node) override {
    auto branches = json::array();
    for (const auto& branch : node.branches)
      branches.push_back({{"pattern", Convert(branch.pattern)},
                          {"branch", Statements(branch.statements)}});
    result_ = {{"switch",
                {{"scrutinee", Convert(node.expression)},
                 {"branches", std::move(branches)}}}};
  }

  void Visit(WildcardPattern&) override { result_ = Wildcard(); }
  void Visit(NamePattern& node) override {
    result_ = Bind(node.name, Wildcard());
  }
  void Visit(LiteralPattern& node) override { result_ = Literal(node.value); }
  void Visit(AsPattern& node) override {
    result_ = Bind(node.name, Convert(node.pattern));
  }
  void Visit(SequencePattern& node) override {
    if (node.kind == SequencePattern::Kind::Array)
      result_ = {{"array", Arguments(node.elements)}};
    else
      result_ = List(node.elements);
  }
  void Visit(ConstructorPattern& node) override {
    result_ = {{"sexp", node.name}, {"args", Arguments(node.arguments)}};
  }
  void Visit(TypePattern& node) override { result_ = "#" + node.type; }
  void Visit(NestedPattern& node) override {
    result_ = Cons(Convert(node.left), Convert(node.right));
  }

  json result_;
};
}  // namespace

nlohmann::json EmitJson(const StmtPtr& program) {
  return JsonVisitor().Convert(program);
}

nlohmann::json ParseSource(std::istream& source) {
  const std::string code(std::istreambuf_iterator<char>{source}, {});
  return EmitJson(Parser(Lexer(code).Tokenize()).Parse());
}
