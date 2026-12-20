#include "compiler/arm64.h"

#include <concepts>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "sm/sm_loader.h"

namespace {

class Emitter {
 public:
  Emitter() = default;

  void PlaceLabel(std::size_t pc) { body_ << "L" << pc << ":\n"; }

  void Emit(const ir::Instruction& instruction, const nlohmann::json& source) {
    if (const auto* op = std::get_if<ir::Push>(&instruction)) {
      const auto bits = static_cast<std::uint32_t>(op->value);
      body_ << "  movz w8, #" << (bits & 0xffff) << '\n';
      if (bits >> 16) body_ << "  movk w8, #" << (bits >> 16) << ", lsl #16\n";
      Push();
    } else if (const auto* op = std::get_if<ir::OpenFrame>(&instruction)) {
      OpenFrame(*op);
    } else if (const auto* op = std::get_if<ir::Load>(&instruction)) {
      body_ << "  ldr w8, [sp, #" << Offset(*op) << "] // LD "
            << source.at("LD").dump() << '\n';
      Push();
    } else if (const auto* op = std::get_if<ir::Store>(&instruction)) {
      Pop("w0");
      body_ << "  str w0, [sp, #" << Offset(*op) << "] // ST "
            << source.at("ST").dump() << '\n';
      stored_ = true;
    } else if (const auto* op = std::get_if<ir::Binary>(&instruction)) {
      Binary(op->op);
    } else if (const auto* op = std::get_if<ir::Jump>(&instruction)) {
      body_ << "  b L" << op->target << " // JMP\n";
    } else if (const auto* op = std::get_if<ir::Branch>(&instruction)) {
      // JZ takes the branch on zero, JNZ on a nonzero value.
      Pop("w8");
      body_ << "  cmp w8, #0\n  b." << (op->when_true ? "ne" : "eq") << " L"
            << op->target << '\n';
    } else if (std::holds_alternative<ir::ToBool>(instruction)) {
      Pop("w8");
      body_ << "  cmp w8, #0\n  cset w8, ne\n";
      Push();
    } else if (std::holds_alternative<ir::Dup>(instruction)) {
      Pop("w8");
      Push();
      Push();
    } else if (std::holds_alternative<ir::Drop>(instruction)) {
      Pop("w8");
    } else if (std::holds_alternative<ir::Write>(instruction)) {
      writes_ = true;
      Pop("w8");
      // Darwin passes variadic arguments on the stack.
      body_ << "  str w8, [sp, #-16]!\n"
               "  adrp x0, Lformat@PAGE\n"
               "  add x0, x0, Lformat@PAGEOFF\n"
               "  bl _printf\n"
               "  add sp, sp, #16\n";
    } else {
      throw std::runtime_error("unsupported ARM64 instruction: " +
                               source.dump());
    }
  }

  std::string Finish() const {
    const auto frame = (bytes_ + 15) / 16 * 16;
    std::ostringstream out;
    out << ".text\n.globl _main\n.p2align 2\n_main:\n"
           "  stp x29, x30, [sp, #-16]!\n"
           "  mov x29, sp\n";
    if (frame) out << "  sub sp, sp, #" << frame << '\n';
    out << body_.view();
    // ST leaves its value in w0. Programs with output return success.
    if (writes_ || !stored_) out << "  mov w0, #0\n";
    out << "  mov sp, x29\n"
           "  ldp x29, x30, [sp], #16\n"
           "  ret\n";
    if (writes_) out << ".cstring\nLformat:\n  .asciz \"%d\\n\"\n";
    return out.str();
  }

 private:
  // Variables and reusable operand slots share one 16-byte aligned frame.
  std::size_t Allocate() {
    // Largest aligned frame encodable by one unshifted SUB immediate.
    if (bytes_ == 4080) {
      throw std::runtime_error("ARM64 stack frame exceeds 4080 bytes");
    }
    bytes_ += 4;
    return bytes_ - 4;
  }

  void OpenFrame(const ir::OpenFrame& op) {
    if (depth_ < op.parameters) {
      throw std::runtime_error("OPEN_FRAME: stack underflow");
    }
    slots_.insert(slots_.end(), parameters_.begin(), parameters_.end());
    slots_.insert(slots_.end(), locals_.begin(), locals_.end());
    while (slots_.size() - depth_ < op.locals) slots_.push_back(Allocate());

    // Keep arguments in place and remove their slots from the operand stack.
    const auto top = slots_.begin() + depth_;
    parameters_.assign(top - op.parameters, top);
    locals_.assign(top, top + op.locals);
    slots_.erase(top - op.parameters, top + op.locals);
    depth_ -= op.parameters;
    initialized_.assign(op.locals, false);
  }

  template <typename Op>
  std::size_t Offset(const Op& op) {
    constexpr bool store = std::same_as<Op, ir::Store>;
    if (op.location == ir::Location::Parameter) {
      if (op.index >= parameters_.size()) {
        throw std::runtime_error("parameter index out of bounds: " +
                                 std::to_string(op.index));
      }
      return parameters_[op.index];
    }
    if (op.location == ir::Location::Local) {
      if (op.index >= locals_.size()) {
        throw std::runtime_error("local index out of bounds: " +
                                 std::to_string(op.index));
      }
      if (store) initialized_[op.index] = true;
      if (!initialized_[op.index]) {
        throw std::runtime_error("uninitialized local variable: " +
                                 std::to_string(op.index));
      }
      return locals_[op.index];
    }
    if constexpr (store) {
      auto [it, inserted] = variables_.try_emplace(op.name);
      if (inserted) it->second = Allocate();
      return it->second;
    } else {
      const auto it = variables_.find(op.name);
      if (it == variables_.end()) {
        throw std::runtime_error("uninitialized variable: " + op.name);
      }
      return it->second;
    }
  }

  void Push() {
    if (depth_ == slots_.size()) slots_.push_back(Allocate());
    body_ << "  str w8, [sp, #" << slots_[depth_++] << "]\n";
  }

  void Pop(const char* reg) {
    if (!depth_) throw std::runtime_error("stack underflow");
    body_ << "  ldr " << reg << ", [sp, #" << slots_[--depth_] << "]\n";
  }

  void Binary(ir::BinaryOp op) {
    using Op = ir::BinaryOp;
    if (ir::IsComparison(op)) {
      Pop("w9");
      Pop("w8");
      body_ << "  cmp w8, w9\n  cset w8, " << Condition(op) << '\n';
      Push();
      return;
    }
    if (op == Op::kAnd || op == Op::kOr) {
      Pop("w9");
      Pop("w8");
      body_ << "  cmp w8, #0\n  cset w8, ne\n"
               "  cmp w9, #0\n  cset w9, ne\n"
            << "  " << (op == Op::kAnd ? "and" : "orr") << " w8, w8, w9\n";
      Push();
      return;
    }
    if (!ir::IsArithmetic(op)) {
      throw std::runtime_error("unsupported ARM64 BINOP: " +
                               std::string(ir::Symbol(op)));
    }
    Pop("w9");
    Pop("w8");
    switch (op) {
      case Op::kAdd:
        body_ << "  add w8, w8, w9\n";
        break;
      case Op::kSub:
        body_ << "  sub w8, w8, w9\n";
        break;
      case Op::kMul:
        body_ << "  mul w8, w8, w9\n";
        break;
      case Op::kDiv:
      case Op::kRem:
        // AArch64 SDIV would silently return zero for a zero divisor.
        body_ << "  cbnz w9, 1f\n  mov w0, #1\n  bl _exit\n1:\n";
        if (op == Op::kDiv) {
          body_ << "  sdiv w8, w8, w9\n";
        } else {
          body_ << "  sdiv w10, w8, w9\n  msub w8, w10, w9, w8\n";
        }
        break;
      default:
        throw std::logic_error("invalid arithmetic operator");
    }
    Push();
  }

  static const char* Condition(ir::BinaryOp op) {
    using Op = ir::BinaryOp;
    switch (op) {
      case Op::kEq:
        return "eq";
      case Op::kNe:
        return "ne";
      case Op::kLt:
        return "lt";
      case Op::kLe:
        return "le";
      case Op::kGt:
        return "gt";
      case Op::kGe:
        return "ge";
      default:
        throw std::logic_error("invalid comparison operator");
    }
  }

  std::ostringstream body_;
  std::map<std::string, std::size_t> variables_;
  std::vector<std::size_t> slots_;
  std::vector<std::size_t> parameters_;
  std::vector<std::size_t> locals_;
  std::vector<bool> initialized_;
  std::size_t bytes_ = 0;
  std::size_t depth_ = 0;
  bool stored_ = false;
  bool writes_ = false;
};

}  // namespace

std::string EmitArm64(const nlohmann::json& sm) {
  const auto program = LoadSm(sm);
  std::set<std::size_t> targets;
  for (std::size_t pc = 0; pc < program.instructions.size(); ++pc) {
    const auto& instruction = program.instructions[pc];
    if (std::holds_alternative<ir::Function>(instruction) ||
        std::holds_alternative<ir::Call>(instruction)) {
      const auto index = program.source_indices[pc];
      throw std::runtime_error("SM instruction " + std::to_string(index) +
                               ": unsupported ARM64 instruction: " +
                               sm[index].dump());
    }
    if (const auto* jump = std::get_if<ir::Jump>(&instruction)) {
      targets.insert(jump->target);
    } else if (const auto* branch = std::get_if<ir::Branch>(&instruction)) {
      targets.insert(branch->target);
    }
  }
  if (!targets.empty() && *targets.rbegin() > program.instructions.size()) {
    throw std::logic_error("IR jump outside the program");
  }

  Emitter emitter;
  for (std::size_t pc = 0; pc < program.instructions.size(); ++pc) {
    if (targets.contains(pc)) emitter.PlaceLabel(pc);
    const auto index = program.source_indices[pc];
    try {
      if (!targets.empty() &&
          std::holds_alternative<ir::OpenFrame>(program.instructions[pc])) {
        throw std::runtime_error("ARM64 OPEN_FRAME requires straight-line code");
      }
      emitter.Emit(program.instructions[pc], sm[index]);
    } catch (const std::runtime_error& error) {
      throw std::runtime_error("SM instruction " + std::to_string(index) +
                               ": " + error.what());
    }
  }
  if (targets.contains(program.instructions.size())) {
    emitter.PlaceLabel(program.instructions.size());
  }
  return emitter.Finish();
}
