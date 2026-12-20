#include "parser/ast/ast_loader.h"

#include <cstdint>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "ir/ir.h"

namespace {

using nlohmann::json;

void RequireFields(const json& node, std::size_t count, const char* context) {
  if (!node.is_object() || node.size() != count) {
    throw std::runtime_error(std::string("invalid fields in ") + context);
  }
}

std::string RequireString(const json& value, const char* field) {
  if (!value.is_string()) {
    throw std::runtime_error(std::string(field) + " must be a string");
  }
  return value.get<std::string>();
}

std::string RequireName(const json& value, const char* field) {
  auto name = RequireString(value, field);
  if (name.empty()) throw std::runtime_error(std::string("empty ") + field);
  return name;
}

ExprPtr LoadExpression(const json& expression);
PatternPtr LoadPattern(const json& pattern);
StmtPtr LoadStatement(const json& statement);
std::unique_ptr<ScopeStmt> LoadScopeBody(const json& scope);

std::vector<ExprPtr> LoadArguments(const json& arguments) {
  if (!arguments.is_array()) throw std::runtime_error("expected call arguments");
  std::vector<ExprPtr> result;
  for (const auto& argument : arguments) {
    result.push_back(LoadExpression(argument));
  }
  return result;
}

std::vector<std::string> LoadParameters(const json& parameters) {
  if (!parameters.is_array()) throw std::runtime_error("expected parameters");
  std::vector<std::string> result;
  for (const auto& parameter : parameters) {
    result.push_back(RequireName(parameter, "parameter"));
  }
  return result;
}

ExprPtr LoadExpression(const json& expression) {
  if (expression.contains("const")) {
    RequireFields(expression, 1, "constant");
    const auto& value = expression.at("const");
    if (!value.is_number_integer() ||
        (value.is_number_unsigned() &&
         !std::in_range<std::int64_t>(value.get<std::uint64_t>()))) {
      throw std::runtime_error("const must be a signed 64-bit integer");
    }
    return std::make_unique<LiteralExpr>(
        LiteralExpr::Kind::Number, std::to_string(value.get<std::int64_t>()));
  }
  if (expression.contains("var")) {
    RequireFields(expression, 1, "variable");
    return std::make_unique<IdentifierExpr>(
        RequireName(expression.at("var"), "var"));
  }
  if (expression.contains("call")) {
    RequireFields(expression, 1, "call expression");
    const auto& call = expression.at("call");
    RequireFields(call, 2, "call");
    return std::make_unique<CallExpr>(
        std::make_unique<IdentifierExpr>(RequireName(call.at("fun"), "fun")),
        LoadArguments(call.at("args")));
  }
  if (expression.contains("array")) {
    RequireFields(expression, 1, "array");
    const auto& elements = expression.at("array");
    if (!elements.is_array())
      throw std::runtime_error("expected array elements");
    std::vector<ExprPtr> items;
    for (const auto& element : elements) items.push_back(LoadExpression(element));
    return std::make_unique<ListExpr>(std::move(items));
  }
  if (expression.contains("sexp")) {
    RequireFields(expression, 2, "sexp");
    const auto tag = RequireString(expression.at("sexp"), "sexp");
    if (tag.empty()) throw std::runtime_error("empty S-expression tag");
    const auto& arguments = expression.at("args");
    if (!arguments.is_array()) throw std::runtime_error("expected SEXP args");
    std::vector<ExprPtr> items;
    for (const auto& argument : arguments) items.push_back(LoadExpression(argument));
    return std::make_unique<ConstructorExpr>(tag, std::move(items));
  }
  if (expression.contains("string")) {
    RequireFields(expression, 1, "string");
    return std::make_unique<LiteralExpr>(
        LiteralExpr::Kind::String,
        "\"" + RequireString(expression.at("string"), "string") + "\"");
  }
  if (expression.contains("length")) {
    RequireFields(expression, 1, "length");
    return std::make_unique<LengthExpr>(LoadExpression(expression.at("length")));
  }
  if (expression.contains("elem")) {
    RequireFields(expression, 2, "elem");
    return std::make_unique<IndexExpr>(LoadExpression(expression.at("elem")),
                                       LoadExpression(expression.at("index")));
  }
  if (expression.contains("binop")) {
    RequireFields(expression, 3, "binary expression");
    return std::make_unique<BinaryExpr>(
        LoadExpression(expression.at("left")),
        RequireString(expression.at("binop"), "binop"),
        LoadExpression(expression.at("right")));
  }
  throw std::runtime_error("unknown expression type");
}

PatternPtr LoadPattern(const json& pattern) {
  if (pattern.is_string()) {
    const auto& name = pattern.get_ref<const std::string&>();
    if (name == "_") return std::make_unique<WildcardPattern>();
    if (name.starts_with('#') && ir::FindPatternKind(name.substr(1))) {
      return std::make_unique<TypePattern>(name.substr(1));
    }
    return std::make_unique<LiteralPattern>("\"" + name + "\"");
  }
  if (pattern.is_number_integer()) {
    return std::make_unique<LiteralPattern>(
        pattern.is_number_unsigned()
            ? std::to_string(pattern.get<std::uint64_t>())
            : std::to_string(pattern.get<std::int64_t>()));
  }
  if (pattern.contains("wildcard")) {
    RequireFields(pattern, 1, "wildcard");
    return std::make_unique<WildcardPattern>();
  }
  if (pattern.contains("bind")) {
    RequireFields(pattern, 1, "bind pattern");
    const auto& bind = pattern.at("bind");
    RequireFields(bind, 2, "binding");
    auto inner = LoadPattern(bind.at("pattern"));
    const auto name = RequireString(bind.at("name"), "name");
    if (name.empty() || name == "_") {
      throw std::runtime_error("invalid pattern binding name");
    }
    if (dynamic_cast<WildcardPattern*>(inner.get())) {
      return std::make_unique<NamePattern>(name);
    }
    return std::make_unique<AsPattern>(name, std::move(inner));
  }
  if (pattern.contains("array") || pattern.contains("sexp")) {
    const bool sexp = pattern.contains("sexp");
    RequireFields(pattern, sexp ? 2 : 1, "composite pattern");
    const auto& children = pattern.at(sexp ? "args" : "array");
    if (!children.is_array()) throw std::runtime_error("invalid pattern args");
    std::vector<PatternPtr> elements;
    for (const auto& child : children) elements.push_back(LoadPattern(child));
    if (sexp) {
      return std::make_unique<ConstructorPattern>(
          RequireString(pattern.at("sexp"), "sexp"), std::move(elements));
    }
    return std::make_unique<SequencePattern>(SequencePattern::Kind::Array,
                                             std::move(elements));
  }
  throw std::runtime_error("unknown pattern type");
}

// Flattens a "skip" / seq tree into a list of statements.
std::vector<StmtPtr> LoadSequence(const json& statement) {
  if (statement.is_string() && statement == "skip") return {};
  RequireFields(statement, 1, "statement");
  if (statement.contains("seq")) {
    RequireFields(statement.at("seq"), 2, "seq");
    auto result = LoadSequence(statement.at("seq").at("left"));
    auto right = LoadSequence(statement.at("seq").at("right"));
    result.insert(result.end(), std::make_move_iterator(right.begin()),
                  std::make_move_iterator(right.end()));
    return result;
  }
  std::vector<StmtPtr> result;
  result.push_back(LoadStatement(statement));
  return result;
}

// A function body is a scope; the playground JSON only wraps it into a
// "scope" node when the body declares something.
std::unique_ptr<ScopeStmt> LoadFunctionBody(const json& body) {
  if (body.is_object() && body.contains("scope")) {
    return LoadScopeBody(body.at("scope"));
  }
  auto result = std::make_unique<ScopeStmt>();
  result->statements = LoadSequence(body);
  return result;
}

std::unique_ptr<ScopeStmt> LoadScopeBody(const json& scope) {
  RequireFields(scope, 2, "scope");
  const auto& decls = scope.at("decls");
  if (!decls.is_array()) throw std::runtime_error("expected declarations");
  auto result = std::make_unique<ScopeStmt>();
  for (const auto& decl : decls) {
    RequireFields(decl, 2, "declaration");
    const auto name = RequireName(decl.at("name"), "name");
    const auto& spec = decl.at("spec");
    if (spec.is_string() && spec == "var") {
      result->declarations.emplace_back(VarDecl(name));
      continue;
    }
    RequireFields(spec, 1, "function declaration");
    const auto& function = spec.at("fun");
    RequireFields(function, 2, "function");
    result->declarations.emplace_back(FunctionDecl(
        name, LoadParameters(function.at("args")),
        LoadFunctionBody(function.at("body"))));
  }
  result->ValidateDeclarations();
  result->statements = LoadSequence(scope.at("body"));
  return result;
}

StmtPtr LoadStatement(const json& statement) {
  if (statement.is_string() && statement == "skip") {
    return std::make_unique<SkipStmt>();
  }
  RequireFields(statement, 1, "statement");
  if (statement.contains("seq")) {
    RequireFields(statement.at("seq"), 2, "seq");
    return std::make_unique<BlockStmt>(LoadSequence(statement));
  }
  if (statement.contains("scope")) {
    return LoadScopeBody(statement.at("scope"));
  }
  if (statement.contains("call")) {
    RequireFields(statement.at("call"), 2, "call");
    const auto& call = statement.at("call");
    return std::make_unique<ExprStmt>(std::make_unique<CallExpr>(
        std::make_unique<IdentifierExpr>(RequireName(call.at("fun"), "fun")),
        LoadArguments(call.at("args"))));
  }
  if (statement.contains("return")) {
    const auto& body = statement.at("return");
    if (body == "") return std::make_unique<ReturnStmt>();
    RequireFields(body, 1, "return");
    return std::make_unique<ReturnStmt>(LoadExpression(body.at("expr")));
  }
  if (statement.contains("read")) {
    return std::make_unique<ReadStmt>(RequireName(statement.at("read"), "read"));
  }
  if (statement.contains("write")) {
    return std::make_unique<WriteStmt>(LoadExpression(statement.at("write")));
  }
  if (statement.contains("assn")) {
    const auto& body = statement.at("assn");
    const bool compound = body.contains("op");
    RequireFields(body, compound ? 3 : 2, "assn");
    const auto& dst = body.at("dst");
    if (dst.is_object()) RequireFields(dst, 1, "assignment destination");
    const auto name = RequireName(dst.is_object() ? dst.at("var") : dst, "dst");
    return std::make_unique<AssignStmt>(
        std::make_unique<IdentifierExpr>(name),
        compound ? RequireString(body.at("op"), "op") : "=",
        LoadExpression(body.at("src")));
  }
  if (statement.contains("set")) {
    RequireFields(statement.at("set"), 3, "set");
    const auto& body = statement.at("set");
    return std::make_unique<SetElemStmt>(LoadExpression(body.at("dst")),
                                         LoadExpression(body.at("idx")),
                                         LoadExpression(body.at("value")));
  }
  if (statement.contains("if")) {
    const auto& body = statement.at("if");
    const bool has_else = body.contains("else");
    RequireFields(body, has_else ? 3 : 2, "if");
    return std::make_unique<IfStmt>(
        LoadExpression(body.at("cond")), LoadStatement(body.at("then")),
        has_else ? LoadStatement(body.at("else")) : nullptr);
  }
  if (statement.contains("while")) {
    RequireFields(statement.at("while"), 2, "while");
    const auto& body = statement.at("while");
    return std::make_unique<WhileStmt>(LoadExpression(body.at("cond")),
                                       LoadStatement(body.at("body")));
  }
  if (statement.contains("do")) {
    RequireFields(statement.at("do"), 2, "do");
    const auto& body = statement.at("do");
    return std::make_unique<DoWhileStmt>(LoadStatement(body.at("body")),
                                         LoadExpression(body.at("cond")));
  }
  if (statement.contains("switch")) {
    RequireFields(statement.at("switch"), 2, "switch");
    const auto& body = statement.at("switch");
    const auto& branches = body.at("branches");
    if (!branches.is_array() || branches.empty()) {
      throw std::runtime_error("switch expects at least one branch");
    }
    std::vector<SwitchBranch> loaded;
    for (const auto& branch : branches) {
      RequireFields(branch, 2, "pattern branch");
      loaded.emplace_back(LoadPattern(branch.at("pattern")),
                          LoadSequence(branch.at("branch")));
    }
    return std::make_unique<SwitchStmt>(LoadExpression(body.at("scrutinee")),
                                        std::move(loaded));
  }
  throw std::runtime_error("unknown statement type");
}

}  // namespace

StmtPtr LoadProgram(const nlohmann::json& program) {
  if (program.is_string() && program == "skip") {
    return std::make_unique<SkipStmt>();
  }
  RequireFields(program, 1, "statement");
  if (program.contains("scope")) {
    return LoadScopeBody(program.at("scope"));
  }
  if (program.contains("seq")) {
    return std::make_unique<BlockStmt>(LoadSequence(program));
  }
  return LoadStatement(program);
}
