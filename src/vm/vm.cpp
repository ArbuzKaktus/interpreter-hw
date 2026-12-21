#include "vm/vm.h"

#include <map>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "vm/arithmetic.h"
#include "vm/value.h"

namespace {

class Machine {
 public:
  Machine(const ir::Program& program, runtime::Input& input,
          std::ostream& output, IntegerMode mode)
      : program_(program), input_(input.values), output_(output), mode_(mode),
        heap_(input.heap) {}

  void Run() {
    while (pc_ < program_.size()) {
      const auto address = pc_++;
      try {
        std::visit([this](const auto& instruction) { Step(instruction); },
                   program_[address]);
        if (pc_ == program_.size() && frames_.size() > 1) {
          throw std::runtime_error("end of program without RETURN");
        }
      } catch (const std::runtime_error& error) {
        throw ExecutionError(address, error.what());
      }
    }
    if (pc_ != program_.size()) {
      throw std::logic_error("invalid IR at program exit");
    }
  }

 private:
  using Environment = std::map<std::string, runtime::Value>;
  struct Frame {
    std::size_t pc = 0;
    std::size_t stack_base = 0;
    std::size_t scope_base = 0;
    runtime::Value result = std::int64_t{0};
    std::optional<Environment> pending;
    std::size_t local_count = 0;
    std::map<std::size_t, runtime::Value> locals;
    runtime::Array parameters;
  };

  std::size_t Available() const {
    return stack_.size() - frames_.back().stack_base;
  }

  runtime::Value Pop() {
    if (!Available()) throw std::runtime_error("stack underflow");
    const auto value = stack_.back();
    stack_.pop_back();
    return value;
  }

  void Step(const ir::Push& op) {
    stack_.push_back(mode_ == IntegerMode::kWrapping32
                         ? runtime::Wrap32(op.value)
                         : op.value);
  }

  runtime::Value* Lookup(const std::string& name) {
    for (auto i = scopes_.size(); i > 0; --i) {
      auto& scope = scopes_[i - 1];
      const auto found = scope.find(name);
      if (found == scope.end()) continue;
      if (i > frames_.back().scope_base || (i == 1 && root_scope_) ||
          std::holds_alternative<runtime::Function>(found->second)) {
        return &found->second;
      }
    }
    const auto found = variables_.find(name);
    return found == variables_.end() ? nullptr : &found->second;
  }

  runtime::Value& Slot(ir::Location location, std::size_t index, bool store) {
    auto& frame = frames_.back();
    const bool local = location == ir::Location::Local;
    const auto size = local ? frame.local_count : frame.parameters.size();
    if (index >= size) {
      const std::string kind = local ? "Local variable" : "Parameter";
      throw std::runtime_error(kind + " index " + std::to_string(index) +
                               " is out of bounds for size " +
                               std::to_string(size));
    }
    if (!local) return frame.parameters[index];
    if (!store && !frame.locals.contains(index)) {
      throw std::runtime_error("Local variable " + std::to_string(index) +
                               " is not initialized");
    }
    return frame.locals[index];
  }

  void Step(const ir::Load& op) {
    if (op.location != ir::Location::Global) {
      stack_.push_back(Slot(op.location, op.index, false));
    } else if (const auto* value = Lookup(op.name)) {
      stack_.push_back(*value);
    } else if (op.default_zero) {
      stack_.push_back(std::int64_t{0});
    } else {
      throw std::runtime_error("uninitialized variable: " + op.name);
    }
  }

  void Store(const std::string& name, runtime::Value value) {
    if (auto& pending = frames_.back().pending) {
      (*pending)[name] = value;
    } else if (auto* binding = Lookup(name)) {
      if (std::holds_alternative<runtime::Function>(*binding)) {
        throw std::runtime_error("not a variable: " + name);
      }
      *binding = value;
    } else {
      variables_[name] = value;
    }
  }

  void Step(const ir::Store& op) {
    if (op.location == ir::Location::Global) {
      Store(op.name, Pop());
    } else {
      Slot(op.location, op.index, true) = Pop();
    }
  }

  runtime::Value ReadInput(const std::string& operation) {
    if (input_position_ == input_.size()) {
      throw std::runtime_error("not enough input values for " + operation);
    }
    return input_[input_position_++];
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
    stack_.push_back(
        runtime::BinaryResult(op.op, left, right, heap_, mode_));
  }

  void Step(const ir::ToBool&) {
    stack_.push_back(static_cast<std::int64_t>(runtime::Integer(Pop()) != 0));
  }

  void Step(const ir::Jump& op) { pc_ = op.target; }

  void Step(const ir::Branch& op) {
    if ((runtime::Integer(Pop()) != 0) == op.when_true) pc_ = op.target;
  }

  runtime::Array PopElements(std::size_t size) {
    if (size > Available()) throw std::runtime_error("stack underflow");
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
    auto& pending = frames_.back().pending;
    if (pending) throw std::runtime_error("scope already pending");
    pending.emplace();
    if (pc_ == 1 && frames_.size() == 1) root_scope_ = true;
  }

  void Step(const ir::Enter&) {
    auto& pending = frames_.back().pending;
    if (!pending) throw std::runtime_error("no pending scope");
    scopes_.push_back(std::move(*pending));
    pending.reset();
  }

  void Step(const ir::Leave&) {
    if (scopes_.size() == frames_.back().scope_base) {
      throw std::runtime_error("no active scope");
    }
    scopes_.pop_back();
    if (scopes_.empty()) root_scope_ = false;
  }

  void Step(const ir::OpenFrame& op) {
    if (op.parameters > Available()) {
      throw std::runtime_error(
          "OPEN_FRAME needs " + std::to_string(op.parameters) +
          " arguments, but the stack has " + std::to_string(Available()));
    }
    auto& frame = frames_.back();
    frame.parameters = PopElements(op.parameters);
    frame.local_count = op.locals;
    frame.locals.clear();
  }

  void Step(const ir::Function& op) {
    auto& frame = frames_.back();
    if (frame.pending) {
      (*frame.pending)[op.name] = &op;
    } else if (scopes_.size() > frame.scope_base) {
      scopes_.back()[op.name] = &op;
    } else if (frames_.size() == 1) {
      variables_[op.name] = &op;
    } else {
      scopes_.emplace_back()[op.name] = &op;
    }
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
    if (op.arity > Available()) throw std::runtime_error("stack underflow");
    if (function.entry >= program_.size()) {
      throw std::runtime_error("invalid function entry");
    }
    auto& frame = frames_.emplace_back();
    frame.pc = pc_;
    frame.stack_base = stack_.size() - op.arity;
    frame.scope_base = scopes_.size();
    pc_ = function.entry;
    if (!std::holds_alternative<ir::OpenFrame>(program_[pc_])) {
      const auto args = PopElements(op.arity);
      auto& parameters = scopes_.emplace_back();
      for (std::size_t i = 0; i < args.size(); ++i) {
        parameters[function.parameters[i]] = args[i];
      }
    }
  }

  void Step(const ir::SetResult&) {
    if (frames_.size() == 1) throw std::runtime_error("return outside function");
    frames_.back().result = Pop();
  }

  void Step(const ir::Return&) {
    if (frames_.size() == 1) throw std::runtime_error("return outside function");
    const auto& frame = frames_.back();
    scopes_.resize(frame.scope_base);
    stack_.resize(frame.stack_base);
    stack_.push_back(frame.result);
    pc_ = frame.pc;
    frames_.pop_back();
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
    if (!Available()) throw std::runtime_error("stack underflow");
    const auto value = stack_.back();
    stack_.push_back(value);
  }

  void Step(const ir::Drop&) { Pop(); }

  const ir::Program& program_;
  const runtime::Array& input_;
  std::ostream& output_;
  IntegerMode mode_;
  runtime::Heap& heap_;
  Environment variables_;
  std::vector<Environment> scopes_;
  bool root_scope_ = false;
  std::vector<Frame> frames_{1};
  std::vector<runtime::Value> stack_;
  std::size_t pc_ = 0;
  std::size_t input_position_ = 0;
};

}

void Execute(const ir::Program& program, runtime::Input& input,
             std::ostream& output, IntegerMode mode) {
  Machine(program, input, output, mode).Run();
}
