#include "compiler/arm64.h"

#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "sm/sm_loader.h"

namespace {

class Emitter {
 public:
  void Emit(const ir::Instruction& instruction, const nlohmann::json& source) {
    if (const auto* op = std::get_if<ir::Push>(&instruction)) {
      const auto bits = static_cast<std::uint32_t>(op->value);
      body_ << "  movz w8, #" << (bits & 0xffff) << '\n';
      if (bits >> 16) body_ << "  movk w8, #" << (bits >> 16) << ", lsl #16\n";
      Push();
    } else if (const auto* op = std::get_if<ir::Load>(&instruction)) {
      const auto it = variables_.find(op->name);
      if (it == variables_.end()) {
        throw std::runtime_error("uninitialized variable: " + op->name);
      }
      body_ << "  ldr w8, [sp, #" << it->second << "] // LD "
            << source.at("LD").dump() << '\n';
      Push();
    } else if (const auto* op = std::get_if<ir::Store>(&instruction)) {
      Pop("w0");
      auto [it, inserted] = variables_.try_emplace(op->name);
      if (inserted) it->second = Allocate();
      body_ << "  str w0, [sp, #" << it->second << "] // ST "
            << source.at("ST").dump() << '\n';
    } else if (const auto* op = std::get_if<ir::Binary>(&instruction)) {
      Binary(op->op);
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
    if (writes_ || variables_.empty()) out << "  mov w0, #0\n";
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

  std::ostringstream body_;
  std::map<std::string, std::size_t> variables_;
  std::vector<std::size_t> slots_;
  std::size_t bytes_ = 0;
  std::size_t depth_ = 0;
  bool writes_ = false;
};

}  // namespace

std::string EmitArm64(const nlohmann::json& sm) {
  const auto program = LoadSm(sm);
  Emitter emitter;
  for (std::size_t pc = 0; pc < program.instructions.size(); ++pc) {
    const auto index = program.source_indices[pc];
    try {
      emitter.Emit(program.instructions[pc], sm[index]);
    } catch (const std::runtime_error& error) {
      throw std::runtime_error("SM instruction " + std::to_string(index) +
                               ": " + error.what());
    }
  }
  return emitter.Finish();
}
