#include "interpreter/interpreter_visitor.h"

#include <cstdint>
#include <deque>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "parser/literals.h"
#include "vm/arithmetic.h"

namespace {

using runtime::Reference;
using runtime::Value;

class InterpreterVisitor final : public NodeVisitor {
 public:
  InterpreterVisitor(runtime::Input& input, std::ostream& output,
                     IntegerMode mode, bool dynamic_scope)
      : input_(input.values), output_(output), mode_(mode), heap_(input.heap),
        dynamic_scope_(dynamic_scope) {}

  void Run(const StmtPtr& program) {
    root_ = program.get();
    program->accept(*this);
  }

  // ============================================================
  // Expressions
  // ============================================================

  void Visit(IdentifierExpr& node) override {
    if (const auto* value = Lookup(node.name)) {
      Push(*value);
    } else {
      throw std::runtime_error("uninitialized variable: " + node.name);
    }
  }

  void Visit(LiteralExpr& node) override {
    switch (node.kind) {
      case LiteralExpr::Kind::Number:
        Push(WrapIfNeeded(DecodeNumber(node.value)));
        break;
      case LiteralExpr::Kind::String:
        Push(heap_.Allocate(DecodeString(node.value)));
        break;
      case LiteralExpr::Kind::Character:
        Push(WrapIfNeeded(DecodeCharacter(node.value)));
        break;
    }
  }

  void Visit(BinaryExpr& node) override {
    if (node.op == ":") {
      const auto head = Eval(*node.left);
      const auto tail = Eval(*node.right);
      Push(heap_.Allocate(runtime::Sexp{"cons", {head, tail}}));
      return;
    }
    const auto op = ir::FindBinaryOp(node.op);
    if (!op) throw std::runtime_error("unknown binary operator: " + node.op);
    if (*op == ir::BinaryOp::kAnd || *op == ir::BinaryOp::kOr) {
      // Lazy like the compiled form: the right operand is skipped when the
      // result is already known, and the outcome is strictly 0 or 1.
      bool result;
      if (*op == ir::BinaryOp::kAnd) {
        result = runtime::Integer(Eval(*node.left)) != 0 &&
                 runtime::Integer(Eval(*node.right)) != 0;
      } else {
        result = runtime::Integer(Eval(*node.left)) != 0 ||
                 runtime::Integer(Eval(*node.right)) != 0;
      }
      Push(std::int64_t{result ? 1 : 0});
      return;
    }
    const auto left = Eval(*node.left);
    const auto right = Eval(*node.right);
    Push(runtime::BinaryResult(*op, left, right, heap_, mode_));
  }

  void Visit(CallExpr& node) override { Call(node, true); }

  void Visit(IndexExpr& node) override {
    const auto object = Eval(*node.object);
    const auto index = runtime::Integer(Eval(*node.index));
    Push(heap_.Elem(object, index));
  }

  void Visit(LengthExpr& node) override {
    Push(heap_.Length(Eval(*node.object)));
  }

  void Visit(ListExpr& node) override {
    for (const auto& element : node.elements) element->accept(*this);
    Push(heap_.Allocate(PopElements(node.elements.size())));
  }

  void Visit(MapExpr& node) override {
    for (const auto& element : node.elements) element->accept(*this);
    Push(heap_.Allocate(runtime::Sexp{"nil", {}}));
    for (std::size_t i = 0; i < node.elements.size(); ++i) {
      const auto fields = PopElements(2);
      Push(heap_.Allocate(runtime::Sexp{"cons", fields}));
    }
  }

  void Visit(ConstructorExpr& node) override {
    for (const auto& argument : node.arguments) argument->accept(*this);
    Push(heap_.Allocate(
        runtime::Sexp{node.name, PopElements(node.arguments.size())}));
  }

  // ============================================================
  // Statements
  // ============================================================

  void Visit(BlockStmt& node) override {
    ExecuteStatements(node.statements);
  }

  void Visit(ReadStmt& node) override {
    Store(node.identifier, ReadInput("read(" + node.identifier + ")"));
  }

  void Visit(WriteStmt& node) override {
    heap_.Write(Eval(*node.expression), output_);
    output_ << '\n';
  }

  void Visit(ExprStmt& node) override {
    auto* call = dynamic_cast<CallExpr*>(node.expression.get());
    if (!call) throw std::runtime_error("expected assignment or call");
    Call(*call, false);
  }

  void Visit(AssignStmt& node) override {
    const bool compound = node.op != "=";
    if (auto* target = dynamic_cast<IdentifierExpr*>(node.target.get())) {
      Value previous{std::int64_t{0}};
      if (compound) {
        if (const auto* found = Lookup(target->name)) previous = *found;
      }
      const auto value = Eval(*node.value);
      if (compound) {
        Store(target->name,
              runtime::BinaryResult(RequireArithmetic(node.op), previous,
                                    value, heap_, mode_));
      } else {
        Store(target->name, value);
      }
      return;
    }
    if (auto* target = dynamic_cast<IndexExpr*>(node.target.get())) {
      AssignElement(*target, node.op, *node.value);
      return;
    }
    throw std::runtime_error("invalid assignment target");
  }

  void Visit(SetElemStmt& node) override {
    const auto object = Eval(*node.object);
    const auto index = runtime::Integer(Eval(*node.index));
    const auto value = Eval(*node.value);
    heap_.Set(object, index, value);
  }

  void Visit(WhileStmt& node) override {
    while (!Returned() && runtime::Integer(Eval(*node.condition)) != 0) {
      node.body->accept(*this);
    }
  }

  void Visit(DoWhileStmt& node) override {
    do {
      node.body->accept(*this);
    } while (!Returned() && runtime::Integer(Eval(*node.condition)) != 0);
  }

  void Visit(ForStmt& node) override {
    node.initialization->accept(*this);
    while (!Returned() && runtime::Integer(Eval(*node.condition)) != 0) {
      node.body->accept(*this);
      if (!Returned()) node.increment->accept(*this);
    }
  }

  void Visit(IfStmt& node) override {
    if (runtime::Integer(Eval(*node.condition)) != 0) {
      node.then_branch->accept(*this);
    } else if (node.else_branch) {
      node.else_branch->accept(*this);
    }
  }

  void Visit(SkipStmt&) override {}

  void Visit(ReturnStmt& node) override {
    if (frames_.empty()) throw std::runtime_error("return outside function");
    if (node.value) frames_.back().result = Eval(*node.value);
    frames_.back().returned = !dynamic_scope_;
  }

  void Visit(ScopeStmt& node) override {
    if (node.declarations.empty()) {
      if (&node == root_ && node.statements.size() == 1) {
        root_ = node.statements.front().get();
      }
      ExecuteStatements(node.statements);
      return;
    }
    scopes_.emplace_back();
    for (auto& declaration : node.declarations) {
      if (auto* var = std::get_if<VarDecl>(&declaration)) {
        scopes_.back()[var->name] = {std::int64_t{0}, &node == root_};
      } else {
        RegisterFunction(std::get<FunctionDecl>(declaration));
      }
    }
    // Source-order initializers run after every name of the scope exists,
    // exactly where the playground form hoists them into the body.
    for (auto& declaration : node.declarations) {
      if (auto* var = std::get_if<VarDecl>(&declaration)) {
        if (var->initializer) Store(var->name, Eval(*var->initializer));
      }
    }
    ExecuteStatements(node.statements);
    scopes_.pop_back();
  }

  void Visit(SwitchStmt& node) override {
    if (node.branches.empty()) {
      throw std::runtime_error("switch expects at least one branch");
    }
    const auto scrutinee = Eval(*node.expression);
    bool matched = false;
    for (auto& branch : node.branches) {
      Bindings bindings;
      if (!Match(scrutinee, *branch.pattern, bindings)) continue;
      scopes_.emplace_back();
      for (const auto& [name, value] : bindings) {
        scopes_.back()[name] = {value};
      }
      ExecuteStatements(branch.statements);
      scopes_.pop_back();
      matched = true;
      break;
    }
    if (!matched) {
      std::ostringstream text;
      heap_.Write(scrutinee, text);
      throw std::runtime_error("match failure on " + text.str());
    }
  }

  // ============================================================
  // Patterns (matching walks the tree directly)
  // ============================================================

  void Visit(WildcardPattern&) override {}
  void Visit(NamePattern&) override {}
  void Visit(LiteralPattern&) override {}
  void Visit(AsPattern&) override {}
  void Visit(SequencePattern&) override {}
  void Visit(ConstructorPattern&) override {}
  void Visit(TypePattern&) override {}
  void Visit(NestedPattern&) override {}

 private:
  struct Frame {
    Value result;
    std::size_t first_scope;
    bool returned = false;
  };
  struct ScopeEntry {
    Value value;
    bool visible_in_calls = false;
  };
  using Bindings = std::vector<std::pair<std::string, Value>>;
  using Environment = std::map<std::string, ScopeEntry>;

  bool Returned() const { return !frames_.empty() && frames_.back().returned; }

  void ExecuteStatements(const std::vector<StmtPtr>& statements) {
    for (const auto& statement : statements) {
      statement->accept(*this);
      if (Returned()) break;
    }
  }

  void Push(Value value) { stack_.push_back(std::move(value)); }

  Value Pop() {
    if (stack_.empty()) throw std::runtime_error("stack underflow");
    Value value = stack_.back();
    stack_.pop_back();
    return value;
  }

  Value Eval(Expression& expression) {
    expression.accept(*this);
    return Pop();
  }

  std::int64_t WrapIfNeeded(std::int64_t value) const {
    return mode_ == IntegerMode::kWrapping32 ? runtime::Wrap32(value) : value;
  }

  runtime::Array PopElements(std::size_t size) {
    if (size > stack_.size()) throw std::runtime_error("stack underflow");
    const auto first = stack_.end() - static_cast<std::ptrdiff_t>(size);
    runtime::Array elements(first, stack_.end());
    stack_.erase(first, stack_.end());
    return elements;
  }

  ir::BinaryOp RequireArithmetic(const std::string& symbol) const {
    const auto op = ir::FindBinaryOp(symbol);
    if (!op || !ir::IsArithmetic(*op)) {
      throw std::runtime_error("invalid compound assignment operator: " +
                               symbol);
    }
    return *op;
  }

  Value* Lookup(const std::string& name) {
    const auto first = frames_.empty() ? 0 : frames_.back().first_scope;
    for (auto i = scopes_.size(); i > 0;) {
      auto& scope = scopes_[--i];
      const auto found = scope.find(name);
      if (found == scope.end()) continue;
      if (i >= first || found->second.visible_in_calls) {
        return &found->second.value;
      }
    }
    const auto found = variables_.find(name);
    return found == variables_.end() ? nullptr : &found->second;
  }

  void Store(const std::string& name, Value value) {
    if (auto* binding = Lookup(name)) {
      if (std::holds_alternative<runtime::Function>(*binding)) {
        throw std::runtime_error("not a variable: " + name);
      }
      *binding = std::move(value);
    } else {
      variables_[name] = std::move(value);
    }
  }

  Value ReadInput(const std::string& operation) {
    if (input_position_ == input_.size()) {
      throw std::runtime_error("not enough input values for " + operation);
    }
    return input_[input_position_++];
  }

  void RegisterFunction(FunctionDecl& declaration) {
    functions_.push_back(
        {ir::Function{declaration.name, declaration.parameters, 0},
         declaration.body.get()});
    functions_body_[&functions_.back().info] = declaration.body.get();
    scopes_.back()[declaration.name] = {&functions_.back().info, true};
  }

  const ir::Function& ResolveFunction(const std::string& name,
                                      std::size_t arity) {
    const auto* binding = Lookup(name);
    if (!binding) throw std::runtime_error("undefined function: " + name);
    const auto* callee = std::get_if<runtime::Function>(binding);
    if (!callee) throw std::runtime_error("not a function: " + name);
    if (arity != (*callee)->parameters.size()) {
      throw std::runtime_error("wrong number of arguments for " + name);
    }
    return **callee;
  }

  // `keep_result` pushes the call result for expression-position calls.
  void Call(CallExpr& call, bool keep_result) {
    const auto* target = dynamic_cast<IdentifierExpr*>(call.callee.get());
    if (!target) throw std::runtime_error("expected function name");
    const auto& info = ResolveFunction(target->name, call.arguments.size());
    for (const auto& argument : call.arguments) argument->accept(*this);
    const auto arguments = PopElements(call.arguments.size());
    Environment parameters;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
      parameters[info.parameters[i]] = {arguments[i]};
    }
    frames_.push_back({std::int64_t{0}, dynamic_scope_ ? 0 : scopes_.size()});
    scopes_.push_back(std::move(parameters));
    functions_body_.at(&info)->accept(*this);
    const auto result = frames_.back().result;
    frames_.pop_back();
    scopes_.pop_back();
    if (keep_result) Push(result);
  }

  void AssignElement(IndexExpr& target, const std::string& op,
                     Expression& value) {
    const bool compound = op != "=";
    // The destination expression is evaluated twice, exactly like the
    // compiled form: once for the statement operands and once inside the
    // updated value.
    const auto object = Eval(*target.object);
    const auto index = runtime::Integer(Eval(*target.index));
    if (!compound) {
      const auto updated = Eval(value);
      heap_.Set(object, index, updated);
      return;
    }
    const auto object2 = Eval(*target.object);
    const auto index2 = runtime::Integer(Eval(*target.index));
    const auto previous = heap_.Elem(object2, index2);
    const auto operand = Eval(value);
    heap_.Set(object2, index2,
              runtime::BinaryResult(RequireArithmetic(op), previous, operand,
                                    heap_, mode_));
  }

  bool Match(const Value& value, Pattern& pattern, Bindings& bindings) {
    const auto test = [&](ir::PatternTest predicate) {
      return heap_.Matches(value, predicate);
    };
    const auto equality = [&](Value other) {
      const auto order = heap_.Compare(value, other);
      return order && *order == 0;
    };

    if (dynamic_cast<WildcardPattern*>(&pattern)) {
      return true;
    }
    if (auto* node = dynamic_cast<NamePattern*>(&pattern)) {
      bindings.emplace_back(node->name, value);
      return true;
    }
    if (auto* node = dynamic_cast<LiteralPattern*>(&pattern)) {
      switch (node->value.front()) {
        case '"':
          return equality(heap_.Allocate(DecodeString(node->value)));
        case '\'':
          return equality(std::int64_t{DecodeCharacter(node->value)});
        default:
          return equality(std::int64_t{DecodeNumber(node->value)});
      }
    }
    if (auto* node = dynamic_cast<AsPattern*>(&pattern)) {
      if (!Match(value, *node->pattern, bindings)) return false;
      bindings.emplace_back(node->name, value);
      return true;
    }
    if (auto* node = dynamic_cast<SequencePattern*>(&pattern)) {
      if (node->kind == SequencePattern::Kind::Array) {
        if (!test({ir::PatternKind::kArray, {}})) return false;
        if (heap_.Length(value) !=
            static_cast<std::int64_t>(node->elements.size())) {
          return false;
        }
        for (std::size_t i = 0; i < node->elements.size(); ++i) {
          if (!Match(heap_.Elem(value, static_cast<std::int64_t>(i)),
                     *node->elements[i], bindings)) {
            return false;
          }
        }
        return true;
      }
      // A list pattern {e0, ..., ek} walks a cons chain.
      auto current = value;
      for (std::size_t i = 0; i < node->elements.size(); ++i) {
        if (!heap_.Matches(current, {ir::PatternKind::kTag, "cons", 2})) {
          return false;
        }
        if (!Match(heap_.Elem(current, 0), *node->elements[i], bindings)) {
          return false;
        }
        current = heap_.Elem(current, 1);
      }
      return heap_.Matches(current, {ir::PatternKind::kTag, "nil", 0});
    }
    if (auto* node = dynamic_cast<ConstructorPattern*>(&pattern)) {
      if (!test({ir::PatternKind::kTag, node->name, node->arguments.size()})) {
        return false;
      }
      for (std::size_t i = 0; i < node->arguments.size(); ++i) {
        if (!Match(heap_.Elem(value, static_cast<std::int64_t>(i)),
                   *node->arguments[i], bindings)) {
          return false;
        }
      }
      return true;
    }
    if (auto* node = dynamic_cast<TypePattern*>(&pattern)) {
      if (const auto kind = ir::FindPatternKind(node->type)) {
        return test({*kind, {}});
      }
      // An unknown #tag degrades to a plain string pattern.
      return equality(heap_.Allocate("#" + node->type));
    }
    if (auto* node = dynamic_cast<NestedPattern*>(&pattern)) {
      if (!test({ir::PatternKind::kTag, "cons", 2})) return false;
      return Match(heap_.Elem(value, 0), *node->left, bindings) &&
             Match(heap_.Elem(value, 1), *node->right, bindings);
    }
    throw std::runtime_error("unknown pattern type");
  }

  const runtime::Array& input_;
  std::ostream& output_;
  IntegerMode mode_;
  runtime::Heap& heap_;
  bool dynamic_scope_;
  const Statement* root_ = nullptr;
  std::map<std::string, Value> variables_;
  std::vector<Environment> scopes_;
  std::vector<Frame> frames_;
  std::vector<Value> stack_;
  std::size_t input_position_ = 0;
  struct InterpretedFunction {
    ir::Function info;
    ScopeStmt* body;
  };
  std::deque<InterpretedFunction> functions_;
  std::map<const ir::Function*, ScopeStmt*> functions_body_;
};

}  // namespace

void ExecuteAst(const StmtPtr& program, runtime::Input& input,
                std::ostream& output, IntegerMode mode, bool dynamic_scope) {
  InterpreterVisitor visitor(input, output, mode, dynamic_scope);
  visitor.Run(program);
}
