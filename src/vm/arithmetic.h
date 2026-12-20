#ifndef HW1_SRC_VM_ARITHMETIC_H_
#define HW1_SRC_VM_ARITHMETIC_H_

#include <limits>
#include <stdexcept>

#include "ir/ir.h"
#include "vm/value.h"

namespace runtime {

inline std::int64_t Wrap32(std::int64_t value) {
  return static_cast<std::int32_t>(value);
}

// Integer arithmetic with overflow checks or 32-bit wrapping.
inline std::int64_t Apply(ir::BinaryOp op, std::int64_t left,
                          std::int64_t right, IntegerMode mode) {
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

// Full binary-operator semantics: string concatenation for `+` and
// structural comparison for the relational operators.
inline Value BinaryResult(ir::BinaryOp op, const Value& left,
                          const Value& right, Heap& heap, IntegerMode mode) {
  if (op == ir::BinaryOp::kAdd) {
    if (const auto result = heap.TryConcat(left, right)) {
      return *result;
    }
  }
  if (ir::IsComparison(op)) {
    const auto order = heap.Compare(left, right);
    if (!order && op != ir::BinaryOp::kEq) {
      throw std::runtime_error("incompatible operands for " +
                               std::string(ir::Symbol(op)));
    }
    return order ? Apply(op, *order, 0, mode) : 0;
  }
  return Apply(op, Integer(left), Integer(right), mode);
}

}  // namespace runtime

#endif  // HW1_SRC_VM_ARITHMETIC_H_
