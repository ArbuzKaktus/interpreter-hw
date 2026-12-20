#include "vm/vm.h"

#include <limits>
#include <map>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "vm/value.h"

namespace {

std::int64_t Wrap32(std::int64_t value) {
  constexpr std::int64_t kModulus = std::int64_t{1} << 32;
  const std::int64_t low = static_cast<std::uint32_t>(value);
  return low > std::numeric_limits<std::int32_t>::max() ? low - kModulus : low;
}

std::int64_t Apply(ir::BinaryOp op, std::int64_t left, std::int64_t right,
                   IntegerMode mode) {
  using Op = ir::BinaryOp;
  if (op == Op::kDiv || op == Op::kRem) {
    if (right == 0) {
      throw std::runtime_error(op == Op::kDiv ? "division by zero"
                                              : "remainder by zero");
    }
    if (left == std::numeric_limits<std::int64_t>::min() && right == -1) {
      if (op == Op::kRem) return 0;
      throw std::runtime_error("integer overflow");
    }
  }

  std::int64_t result;
  switch (op) {
    case Op::kAdd:
      if (mode == IntegerMode::kWrapping32) return Wrap32(left + right);
      if (!__builtin_add_overflow(left, right, &result)) return result;
      break;
    case Op::kSub:
      if (mode == IntegerMode::kWrapping32) return Wrap32(left - right);
      if (!__builtin_sub_overflow(left, right, &result)) return result;
      break;
    case Op::kMul:
      if (mode == IntegerMode::kWrapping32) return Wrap32(left * right);
      if (!__builtin_mul_overflow(left, right, &result)) return result;
      break;
    case Op::kDiv:
      return mode == IntegerMode::kWrapping32 ? Wrap32(left / right)
                                              : left / right;
    case Op::kRem:
      return left % right;
    case Op::kEq:
      return left == right;
    case Op::kNe:
      return left != right;
    case Op::kLt:
      return left < right;
    case Op::kLe:
      return left <= right;
    case Op::kGt:
      return left > right;
    case Op::kGe:
      return left >= right;
    case Op::kAnd:
      return left != 0 && right != 0;
    case Op::kOr:
      return left != 0 || right != 0;
  }
  throw std::runtime_error("integer overflow");
}

class Machine {
 public:
  Machine(const std::vector<std::int64_t>& input, std::ostream& output,
          IntegerMode mode)
      : input_(input), output_(output), mode_(mode) {}

  void Run(const ir::Program& program) {
    while (pc_ < program.size()) {
      const auto address = pc_++;
      try {
        std::visit([this](const auto& instruction) { Step(instruction); },
                   program[address]);
      } catch (const std::runtime_error& error) {
        throw ExecutionError(address, error.what());
      }
    }
    if (pc_ != program.size()) {
      throw std::logic_error("invalid IR at program exit");
    }
  }

 private:
  struct Frame {
    std::size_t pc;
    runtime::Value result;
  };

  runtime::Value Pop() {
    if (stack_.empty()) throw std::runtime_error("stack underflow");
    const auto value = stack_.back();
    stack_.pop_back();
    return value;
  }

  void Step(const ir::Push& op) {
    stack_.push_back(mode_ == IntegerMode::kWrapping32 ? Wrap32(op.value)
                                                       : op.value);
  }

  runtime::Value* Lookup(const std::string& name) {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
      const auto found = scope->find(name);
      if (found != scope->end()) return &found->second;
    }
    const auto found = variables_.find(name);
    return found == variables_.end() ? nullptr : &found->second;
  }

  void Step(const ir::Load& op) {
    if (const auto* value = Lookup(op.name)) {
      stack_.push_back(*value);
    } else if (op.default_zero) {
      stack_.push_back(std::int64_t{0});
    } else {
      throw std::runtime_error("uninitialized variable: " + op.name);
    }
  }

  void Store(const std::string& name, runtime::Value value) {
    if (pending_scope_) {
      (*pending_scope_)[name] = value;
    } else if (auto* binding = Lookup(name)) {
      if (std::holds_alternative<runtime::Function>(*binding)) {
        throw std::runtime_error("not a variable: " + name);
      }
      *binding = value;
    } else {
      variables_[name] = value;
    }
  }

  void Step(const ir::Store& op) { Store(op.name, Pop()); }

  std::int64_t ReadInput(const std::string& operation) {
    if (input_position_ == input_.size()) {
      throw std::runtime_error("not enough input values for " + operation);
    }
    const auto value = input_[input_position_++];
    if (mode_ == IntegerMode::kWrapping32 &&
        (value < std::numeric_limits<std::int32_t>::min() ||
         value > std::numeric_limits<std::int32_t>::max())) {
      throw std::runtime_error(
          "input value is outside the signed 32-bit range");
    }
    return value;
  }

  void Step(const ir::Read& op) {
    Store(op.name, ReadInput("read(" + op.name + ")"));
  }

  void Step(const ir::ReadStack&) { stack_.push_back(ReadInput("READ")); }

  void Step(const ir::Write&) {
    heap_.Write(Pop(), output_);
    output_ << '\n';
  }

  void Step(const ir::Binary& op) {
    const auto right = Pop();
    const auto left = Pop();
    if (ir::IsComparison(op.op)) {
      const auto order = heap_.Compare(left, right);
      if (!order && op.op != ir::BinaryOp::kEq) {
        throw std::runtime_error("incompatible operands for " +
                                 std::string(ir::Symbol(op.op)));
      }
      const auto result = order ? Apply(op.op, *order, 0, mode_) : 0;
      stack_.push_back(result);
      return;
    }
    stack_.push_back(
        Apply(op.op, runtime::Integer(left), runtime::Integer(right), mode_));
  }

  void Step(const ir::ToBool&) {
    stack_.push_back(static_cast<std::int64_t>(runtime::Integer(Pop()) != 0));
  }

  void Step(const ir::Jump& op) { pc_ = op.target; }

  void Step(const ir::Branch& op) {
    if ((runtime::Integer(Pop()) != 0) == op.when_true) pc_ = op.target;
  }

  runtime::Array PopElements(std::size_t size) {
    if (size > stack_.size()) throw std::runtime_error("stack underflow");
    const auto first = stack_.end() - size;
    runtime::Array elements(first, stack_.end());
    stack_.erase(first, stack_.end());
    return elements;
  }

  void Step(const ir::Array& op) {
    stack_.push_back(heap_.Allocate(PopElements(op.size)));
  }

  void Step(const ir::Sexp& op) {
    stack_.push_back(
        heap_.Allocate(runtime::Sexp{op.tag, PopElements(op.size)}));
  }

  void Step(const ir::String& op) {
    stack_.push_back(heap_.Allocate(op.bytes));
  }

  void Step(const ir::Length&) { stack_.push_back(heap_.Length(Pop())); }

  void Step(const ir::Elem&) {
    const auto index = runtime::Integer(Pop());
    stack_.push_back(heap_.Elem(Pop(), index));
  }

  void Step(const ir::SetElem&) {
    const auto element = Pop();
    const auto index = runtime::Integer(Pop());
    heap_.Set(Pop(), index, element);
  }

  void Step(const ir::Scope&) {
    if (pending_scope_) throw std::runtime_error("scope already pending");
    pending_scope_.emplace();
  }

  void Step(const ir::Enter&) {
    if (!pending_scope_) throw std::runtime_error("no pending scope");
    scopes_.push_back(std::move(*pending_scope_));
    pending_scope_.reset();
  }

  void Step(const ir::Leave&) {
    if (scopes_.empty()) throw std::runtime_error("no active scope");
    scopes_.pop_back();
  }

  void Step(const ir::Function& op) {
    if (!pending_scope_) throw std::runtime_error("no pending scope");
    (*pending_scope_)[op.name] = &op;
  }

  void Step(const ir::Call& op) {
    const auto* binding = Lookup(op.name);
    if (!binding) throw std::runtime_error("undefined function: " + op.name);
    const auto* callee = std::get_if<runtime::Function>(binding);
    if (!callee) throw std::runtime_error("not a function: " + op.name);
    const auto& function = **callee;
    if (op.arity != function.parameters.size()) {
      throw std::runtime_error("wrong number of arguments for " + op.name);
    }
    const auto args = PopElements(op.arity);
    Environment parameters;
    for (std::size_t i = 0; i < args.size(); ++i) {
      parameters[function.parameters[i]] = args[i];
    }
    frames_.push_back({pc_, std::int64_t{0}});
    scopes_.push_back(std::move(parameters));
    pc_ = function.entry;
  }

  // In the playground, return statements update the result without jumping.
  void Step(const ir::SetResult&) {
    if (frames_.empty()) throw std::runtime_error("return outside function");
    frames_.back().result = Pop();
  }

  void Step(const ir::Return&) {
    if (frames_.empty()) throw std::runtime_error("return outside function");
    stack_.push_back(frames_.back().result);
    pc_ = frames_.back().pc;
    frames_.pop_back();
    scopes_.pop_back();
  }

  void Step(const ir::PatternTest& op) {
    stack_.push_back(static_cast<std::int64_t>(heap_.Matches(Pop(), op)));
  }

  void Step(const ir::MatchFailure&) {
    std::ostringstream text;
    heap_.Write(Pop(), text);
    throw std::runtime_error("match failure on " + text.str());
  }

  void Step(const ir::Dup&) {
    if (stack_.empty()) throw std::runtime_error("stack underflow");
    const auto value = stack_.back();
    stack_.push_back(value);
  }

  void Step(const ir::Drop&) { Pop(); }

  const std::vector<std::int64_t>& input_;
  std::ostream& output_;
  IntegerMode mode_;
  runtime::Heap heap_;
  using Environment = std::map<std::string, runtime::Value>;
  Environment variables_;
  std::vector<Environment> scopes_;
  std::optional<Environment> pending_scope_;
  std::vector<Frame> frames_;
  std::vector<runtime::Value> stack_;
  std::size_t pc_ = 0;
  std::size_t input_position_ = 0;
};

}  // namespace

void Execute(const ir::Program& program, const std::vector<std::int64_t>& input,
             std::ostream& output, IntegerMode mode) {
  Machine(input, output, mode).Run(program);
}
