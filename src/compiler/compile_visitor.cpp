#include "compiler/compile_visitor.h"

#include <algorithm>
#include <cstdint>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>

#include "parser/literals.h"

ir::Program CompileVisitor::Compile(Statement& program, bool top_level) {
  if (auto* scope = dynamic_cast<ScopeStmt*>(&program)) {
    // A single enclosing block disappears in the JSON form of the AST.
    if (top_level && scope->declarations.empty() &&
        scope->statements.size() == 1) {
      return Compile(*scope->statements.front(), true);
    }
    CompileRootScope(*scope, top_level);
    return std::move(program_);
  }
  program.accept(*this);
  return std::move(program_);
}

std::size_t CompileVisitor::Emit(ir::Instruction instruction) {
  program_.push_back(std::move(instruction));
  return program_.size() - 1;
}

template <typename JumpType>
void CompileVisitor::Patch(std::size_t index) {
  std::get<JumpType>(program_[index]).target = program_.size();
}

std::int64_t CompileVisitor::Constant(std::int64_t value) const {
  if (check_int32_ && !std::in_range<std::int32_t>(value)) {
    throw std::runtime_error("const must be a signed 32-bit integer");
  }
  return value;
}

ir::BinaryOp CompileVisitor::ParseOperator(const std::string& symbol,
                                           bool compound) const {
  const auto op = ir::FindBinaryOp(symbol);
  if (op && (!compound || ir::IsArithmetic(*op))) return *op;
  throw std::runtime_error((compound ? "invalid compound assignment operator: "
                                     : "unknown binary operator: ") +
                           symbol);
}

// ============================================================
// Expressions
// ============================================================

ir::Store CompileVisitor::Resolve(const std::string& name) const {
  if (frame_) {
    for (const auto& variable : std::views::reverse(frame_->variables)) {
      if (variable.name == name) return variable;
    }
  }
  return ir::Store{name};
}

void CompileVisitor::Visit(IdentifierExpr& node) {
  const auto [name, location, index] = Resolve(node.name);
  Emit(ir::Load{name, false, location, index});
}

void CompileVisitor::Visit(LiteralExpr& node) {
  switch (node.kind) {
    case LiteralExpr::Kind::Number:
      Emit(ir::Push{Constant(DecodeNumber(node.value))});
      break;
    case LiteralExpr::Kind::String:
      Emit(ir::String{DecodeString(node.value)});
      break;
    case LiteralExpr::Kind::Character:
      Emit(ir::Push{Constant(DecodeCharacter(node.value))});
      break;
  }
}

void CompileVisitor::Visit(BinaryExpr& node) {
  if (node.op == ":") {
    node.left->accept(*this);
    node.right->accept(*this);
    Emit(ir::Sexp{"cons", 2});
    return;
  }
  const auto op = ParseOperator(node.op, false);
  node.left->accept(*this);
  if (op == ir::BinaryOp::kAnd || op == ir::BinaryOp::kOr) {
    const bool short_circuit_value = op == ir::BinaryOp::kOr;
    const auto branch = Emit(ir::Branch{0, short_circuit_value});
    node.right->accept(*this);
    Emit(ir::ToBool{});
    const auto skip_constant = Emit(ir::Jump{0});
    Patch<ir::Branch>(branch);
    Emit(ir::Push{short_circuit_value});
    Patch<ir::Jump>(skip_constant);
  } else {
    node.right->accept(*this);
    Emit(ir::Binary{op});
  }
}

void CompileVisitor::CompileCall(CallExpr& call) {
  const auto* target = dynamic_cast<IdentifierExpr*>(call.callee.get());
  if (!target) throw std::runtime_error("expected function name");
  if (target_ == AstTarget::kStackMachine &&
      Resolve(target->name).location != ir::Location::Global) {
    throw std::runtime_error("not a function: " + target->name);
  }
  for (const auto& argument : call.arguments) argument->accept(*this);
  Emit(ir::Call{target->name, call.arguments.size()});
}

void CompileVisitor::Visit(CallExpr& node) { CompileCall(node); }

void CompileVisitor::Visit(IndexExpr& node) {
  node.object->accept(*this);
  node.index->accept(*this);
  Emit(ir::Elem{});
}

void CompileVisitor::Visit(LengthExpr& node) {
  node.object->accept(*this);
  Emit(ir::Length{});
}

void CompileVisitor::Visit(ListExpr& node) {
  for (const auto& element : node.elements) element->accept(*this);
  Emit(ir::Array{node.elements.size()});
}

void CompileVisitor::Visit(MapExpr& node) {
  for (const auto& element : node.elements) element->accept(*this);
  Emit(ir::Sexp{"nil", 0});
  for (std::size_t i = 0; i < node.elements.size(); ++i) {
    Emit(ir::Sexp{"cons", 2});
  }
}

void CompileVisitor::Visit(ConstructorExpr& node) {
  for (const auto& argument : node.arguments) argument->accept(*this);
  Emit(ir::Sexp{node.name, node.arguments.size()});
}

// ============================================================
// Statements
// ============================================================

void CompileVisitor::Visit(BlockStmt& node) {
  for (const auto& statement : node.statements) statement->accept(*this);
}

void CompileVisitor::Visit(ReadStmt& node) {
  auto variable = Resolve(node.identifier);
  if (variable.location == ir::Location::Global) {
    Emit(ir::Read{node.identifier});
  } else {
    Emit(ir::ReadStack{});
    Emit(std::move(variable));
  }
}

void CompileVisitor::Visit(WriteStmt& node) {
  node.expression->accept(*this);
  Emit(ir::Write{});
}

void CompileVisitor::Visit(ExprStmt& node) {
  auto* call = dynamic_cast<CallExpr*>(node.expression.get());
  if (!call) throw std::runtime_error("expected assignment or call");
  CompileCall(*call);
  Emit(ir::Drop{});
}

void CompileVisitor::Visit(AssignStmt& node) {
  const bool compound = node.op != "=";
  if (auto* target = dynamic_cast<IdentifierExpr*>(node.target.get())) {
    auto variable = Resolve(target->name);
    if (compound) {
      Emit(ir::Load{target->name, target_ == AstTarget::kInterpreter,
                    variable.location, variable.index});
    }
    node.value->accept(*this);
    if (compound) {
      Emit(ir::Binary{
          ParseOperator(node.op, target_ == AstTarget::kInterpreter)});
    }
    Emit(std::move(variable));
    return;
  }
  if (auto* target = dynamic_cast<IndexExpr*>(node.target.get())) {
    target->object->accept(*this);
    target->index->accept(*this);
    if (compound) {
      // Re-evaluate the element so the old value joins the new one.
      target->object->accept(*this);
      target->index->accept(*this);
      Emit(ir::Elem{});
      node.value->accept(*this);
      Emit(ir::Binary{
          ParseOperator(node.op, target_ == AstTarget::kInterpreter)});
    } else {
      node.value->accept(*this);
    }
    Emit(ir::SetElem{});
    return;
  }
  throw std::runtime_error("invalid assignment target");
}

void CompileVisitor::Visit(SetElemStmt& node) {
  node.object->accept(*this);
  node.index->accept(*this);
  node.value->accept(*this);
  Emit(ir::SetElem{});
}

void CompileVisitor::Visit(WhileStmt& node) {
  CompileLoop(node.condition, node.body, false);
}

void CompileVisitor::Visit(DoWhileStmt& node) {
  CompileLoop(node.condition, node.body, true);
}

void CompileVisitor::Visit(ForStmt& node) {
  node.initialization->accept(*this);
  // The loop condition runs after the body, like seq(init, while(...)).
  if (target_ == AstTarget::kStackMachine) {
    const auto condition = Emit(ir::Jump{0});
    const auto loop_body = program_.size();
    node.body->accept(*this);
    node.increment->accept(*this);
    Patch<ir::Jump>(condition);
    node.condition->accept(*this);
    Emit(ir::Branch{loop_body, true});
  } else {
    const auto start = program_.size();
    node.condition->accept(*this);
    const auto exit = Emit(ir::Branch{0, false});
    node.body->accept(*this);
    node.increment->accept(*this);
    Emit(ir::Jump{start});
    Patch<ir::Branch>(exit);
  }
}

void CompileVisitor::CompileLoop(ExprPtr& condition, const StmtPtr& body,
                                 bool post_test) {
  const auto start = program_.size();
  if (post_test) {
    body->accept(*this);
    condition->accept(*this);
    Emit(ir::Branch{start, true});
  } else if (target_ == AstTarget::kStackMachine) {
    const auto entry = Emit(ir::Jump{0});
    const auto loop_body = program_.size();
    body->accept(*this);
    Patch<ir::Jump>(entry);
    condition->accept(*this);
    Emit(ir::Branch{loop_body, true});
  } else {
    condition->accept(*this);
    const auto exit = Emit(ir::Branch{0, false});
    body->accept(*this);
    Emit(ir::Jump{start});
    Patch<ir::Branch>(exit);
  }
}

void CompileVisitor::Visit(IfStmt& node) {
  node.condition->accept(*this);
  const auto branch = Emit(ir::Branch{0, false});
  node.then_branch->accept(*this);
  if (node.else_branch) {
    const auto skip_else = Emit(ir::Jump{0});
    Patch<ir::Branch>(branch);
    node.else_branch->accept(*this);
    Patch<ir::Jump>(skip_else);
  } else {
    Patch<ir::Branch>(branch);
  }
}

void CompileVisitor::Visit(SkipStmt&) {}

void CompileVisitor::Visit(ReturnStmt& node) {
  if (node.value) {
    node.value->accept(*this);
    Emit(ir::SetResult{});
  }
  if (target_ == AstTarget::kStackMachine) Emit(ir::Return{});
}

void CompileVisitor::CompileFunction(FunctionDecl& function) {
  const auto skip = Emit(ir::Jump{0});
  const auto entry = Emit(ir::OpenFrame{0, function.parameters.size()});
  Frame current{};
  for (std::size_t i = 0; i < function.parameters.size(); ++i) {
    current.variables.push_back(
        {function.parameters[i], ir::Location::Parameter, i});
  }
  auto* outer = std::exchange(frame_, &current);
  function.body->accept(*this);
  frame_ = outer;
  std::get<ir::OpenFrame>(program_[entry]).locals = current.locals;
  Emit(ir::Return{});
  Patch<ir::Jump>(skip);
  Emit(ir::Function{function.name, function.parameters, entry});
  if (frame_) frame_->variables.push_back({function.name});
}

void CompileVisitor::Visit(ScopeStmt& node) { CompileRootScope(node, false); }

void CompileVisitor::CompileRootScope(ScopeStmt& scope, bool top_level) {
  const auto start = frame_ ? frame_->variables.size() : 0;
  const bool scoped =
      !top_level &&
      std::ranges::any_of(scope.declarations, [this](const auto& decl) {
        return !frame_ || std::holds_alternative<FunctionDecl>(decl);
      });
  if (scoped) Emit(ir::Scope{});
  for (auto& declaration : scope.declarations) {
    if (const auto* var = std::get_if<VarDecl>(&declaration)) {
      ir::Store variable{var->name};
      if (frame_) {
        variable.location = ir::Location::Local;
        variable.index = frame_->locals++;
        frame_->variables.push_back(variable);
      }
      Emit(ir::Push{0});
      Emit(std::move(variable));
    } else {
      CompileFunction(std::get<FunctionDecl>(declaration));
    }
  }
  if (scoped) Emit(ir::Enter{});
  for (const auto& declaration : scope.declarations) {
    const auto* var = std::get_if<VarDecl>(&declaration);
    if (var && var->initializer) {
      var->initializer->accept(*this);
      Emit(Resolve(var->name));
    }
  }
  for (const auto& statement : scope.statements) statement->accept(*this);
  if (scoped) Emit(ir::Leave{});
  if (frame_) frame_->variables.resize(start);
}

// ============================================================
// Patterns
// ============================================================

void CompileVisitor::LoadPathValue(const Path& path) {
  Emit(ir::Load{"_"});
  for (const auto index : path) {
    Emit(ir::Push{static_cast<std::int64_t>(index)});
    Emit(ir::Elem{});
  }
}

void CompileVisitor::LoadPatternValue() { LoadPathValue(path_); }

void CompileVisitor::Test(ir::PatternTest predicate) {
  LoadPatternValue();
  Emit(std::move(predicate));
  failures_->push_back(Emit(ir::Branch{0, false}));
}

void CompileVisitor::EqualityCheck() {
  Emit(ir::Binary{ir::BinaryOp::kEq});
  failures_->push_back(Emit(ir::Branch{0, false}));
}

void CompileVisitor::Visit(WildcardPattern&) {}

void CompileVisitor::Visit(NamePattern& node) {
  bindings_->emplace_back(node.name, path_);
}

void CompileVisitor::Visit(LiteralPattern& node) {
  switch (node.value.front()) {
    case '"':
      LoadPatternValue();
      Emit(ir::String{DecodeString(node.value)});
      EqualityCheck();
      break;
    case '\'':
      LoadPatternValue();
      Emit(ir::Push{Constant(DecodeCharacter(node.value))});
      EqualityCheck();
      break;
    default:
      LoadPatternValue();
      Emit(ir::Push{Constant(DecodeNumber(node.value))});
      EqualityCheck();
      break;
  }
}

void CompileVisitor::Visit(AsPattern& node) {
  node.pattern->accept(*this);
  if (node.name.empty() || node.name == "_") {
    throw std::runtime_error("invalid pattern binding name");
  }
  bindings_->emplace_back(node.name, path_);
}

void CompileVisitor::Visit(SequencePattern& node) {
  if (node.kind == SequencePattern::Kind::Array) {
    Test({ir::PatternKind::kArray, {}});
    LoadPatternValue();
    Emit(ir::Length{});
    Emit(ir::Push{static_cast<std::int64_t>(node.elements.size())});
    EqualityCheck();
    for (std::size_t i = 0; i < node.elements.size(); ++i) {
      path_.push_back(i);
      node.elements[i]->accept(*this);
      path_.pop_back();
    }
  } else {
    VisitListElement(node.elements, 0);
  }
}

// A list pattern {e0, ..., ek} matches a cons chain exactly like the JSON
// form: nested Tag("cons", 2) tests ending with Tag("nil", 0).
void CompileVisitor::VisitListElement(const std::vector<PatternPtr>& elements,
                                      std::size_t position) {
  Test({ir::PatternKind::kTag, "cons", 2});
  path_.push_back(0);
  elements[position]->accept(*this);
  path_.pop_back();
  path_.push_back(1);
  if (position + 1 == elements.size()) {
    Test({ir::PatternKind::kTag, "nil", 0});
  } else {
    VisitListElement(elements, position + 1);
  }
  path_.pop_back();
}

void CompileVisitor::Visit(ConstructorPattern& node) {
  Test({ir::PatternKind::kTag, node.name, node.arguments.size()});
  for (std::size_t i = 0; i < node.arguments.size(); ++i) {
    path_.push_back(i);
    node.arguments[i]->accept(*this);
    path_.pop_back();
  }
}

void CompileVisitor::Visit(TypePattern& node) {
  if (const auto kind = ir::FindPatternKind(node.type)) {
    Test({*kind, {}});
  } else {
    // An unknown #tag degrades to a plain string pattern.
    LoadPatternValue();
    Emit(ir::String{"#" + node.type});
    EqualityCheck();
  }
}

void CompileVisitor::Visit(NestedPattern& node) {
  Test({ir::PatternKind::kTag, "cons", 2});
  path_.push_back(0);
  node.left->accept(*this);
  path_.pop_back();
  path_.push_back(1);
  node.right->accept(*this);
  path_.pop_back();
}

// ============================================================
// Switch
// ============================================================

void CompileVisitor::Visit(SwitchStmt& node) {
  if (node.branches.empty()) {
    throw std::runtime_error("switch expects at least one branch");
  }
  node.expression->accept(*this);
  Emit(ir::Scope{});
  Emit(ir::Store{"_"});
  Emit(ir::Enter{});
  std::vector<std::size_t> exits;
  for (auto& branch : node.branches) {
    std::vector<std::size_t> failures;
    Bindings bindings;
    failures_ = &failures;
    bindings_ = &bindings;
    path_.clear();
    branch.pattern->accept(*this);
    Emit(ir::Scope{});
    const auto start = frame_ ? frame_->variables.size() : 0;
    for (const auto& [name, binding_path] : bindings) {
      LoadPathValue(binding_path);
      Emit(ir::Store{name});
      if (frame_) frame_->variables.push_back({name});
    }
    Emit(ir::Enter{});
    for (const auto& statement : branch.statements) statement->accept(*this);
    if (frame_) frame_->variables.resize(start);
    Emit(ir::Leave{});
    Emit(ir::Leave{});
    exits.push_back(Emit(ir::Jump{0}));
    for (const auto failure : failures) Patch<ir::Branch>(failure);
  }
  Emit(ir::Load{"_"});
  Emit(ir::MatchFailure{});
  for (const auto exit : exits) Patch<ir::Jump>(exit);
}
