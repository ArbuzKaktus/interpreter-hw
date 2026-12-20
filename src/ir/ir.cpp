#include "ir/ir.h"

#include <iomanip>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace ir {
namespace {

struct Operator {
  BinaryOp op;
  std::string_view symbol;
  bool arithmetic = false;
};

constexpr Operator kOperators[] = {
    {BinaryOp::kAdd, "+", true}, {BinaryOp::kSub, "-", true},
    {BinaryOp::kMul, "*", true}, {BinaryOp::kDiv, "/", true},
    {BinaryOp::kRem, "%", true}, {BinaryOp::kEq, "=="},
    {BinaryOp::kNe, "!="},       {BinaryOp::kLt, "<"},
    {BinaryOp::kLe, "<="},       {BinaryOp::kGt, ">"},
    {BinaryOp::kGe, ">="},       {BinaryOp::kAnd, "&&"},
    {BinaryOp::kOr, "!!"},
};

const Operator& Describe(BinaryOp op) {
  for (const auto& entry : kOperators) {
    if (entry.op == op) return entry;
  }
  throw std::logic_error("invalid binary opcode");
}

class Printer {
 public:
  explicit Printer(std::ostream& output) : output_(output) {}

  void operator()(const Push& op) const { output_ << "push " << op.value; }
  void operator()(const Load& op) const {
    output_ << (op.default_zero ? "load_or_zero " : "load ");
    Address(op);
  }
  void operator()(const Store& op) const {
    output_ << "store ";
    Address(op);
  }
  void operator()(const Read& op) const {
    output_ << "read " << std::quoted(op.name);
  }
  void operator()(const ReadStack&) const { output_ << "read"; }
  void operator()(const Write&) const { output_ << "write"; }
  void operator()(const Binary& op) const {
    output_ << "binary " << Symbol(op.op);
  }
  void operator()(const ToBool&) const { output_ << "to_bool"; }
  void operator()(const Jump& op) const { output_ << "jump " << op.target; }
  void operator()(const Branch& op) const {
    output_ << (op.when_true ? "branch_true " : "branch_false ") << op.target;
  }
  void operator()(const Array& op) const { output_ << "array " << op.size; }
  void operator()(const String& op) const {
    output_ << "string " << std::quoted(op.bytes);
  }
  void operator()(const Length&) const { output_ << "length"; }
  void operator()(const Sexp& op) const {
    output_ << "sexp " << std::quoted(op.tag) << ' ' << op.size;
  }
  void operator()(const Elem&) const { output_ << "elem"; }
  void operator()(const SetElem&) const { output_ << "set"; }
  void operator()(const Scope&) const { output_ << "scope"; }
  void operator()(const Enter&) const { output_ << "enter"; }
  void operator()(const Leave&) const { output_ << "leave"; }
  void operator()(const OpenFrame& op) const {
    output_ << "open_frame " << op.locals << ' ' << op.parameters;
  }
  void operator()(const Function& op) const {
    output_ << "function " << std::quoted(op.name) << ' ' << op.entry;
    for (const auto& name : op.parameters) output_ << ' ' << std::quoted(name);
  }
  void operator()(const Call& op) const {
    output_ << "call " << std::quoted(op.name) << ' ' << op.arity;
  }
  void operator()(const SetResult&) const { output_ << "set_result"; }
  void operator()(const Return&) const { output_ << "return"; }
  void operator()(const MatchFailure&) const { output_ << "match_failure"; }
  void operator()(const Dup&) const { output_ << "dup"; }
  void operator()(const Drop&) const { output_ << "drop"; }
  void operator()(const PatternTest& op) const {
    output_ << "patt " << PatternName(op.kind);
    if (op.kind == PatternKind::kTag) {
      output_ << ' ' << std::quoted(op.tag) << ' ' << op.arity;
    }
  }

 private:
  void Address(const auto& op) const {
    if (op.location == Location::Global) {
      output_ << std::quoted(op.name);
    } else {
      output_ << (op.location == Location::Local ? "local " : "parameter ")
              << op.index;
    }
  }

  std::ostream& output_;
};

}  // namespace

std::string_view Symbol(BinaryOp op) { return Describe(op).symbol; }

std::optional<BinaryOp> FindBinaryOp(std::string_view symbol) {
  for (const auto& entry : kOperators) {
    if (entry.symbol == symbol) return entry.op;
  }
  return std::nullopt;
}

bool IsArithmetic(BinaryOp op) { return Describe(op).arithmetic; }
bool IsComparison(BinaryOp op) {
  return !IsArithmetic(op) && op != BinaryOp::kAnd && op != BinaryOp::kOr;
}

constexpr std::string_view kPatternNames[] = {"int", "string", "array", "sexp",
                                              "tag"};

std::string_view PatternName(PatternKind kind) {
  return kPatternNames[std::to_underlying(kind)];
}

std::optional<PatternKind> FindPatternKind(std::string_view name) {
  for (const auto kind : {PatternKind::kInt, PatternKind::kString,
                          PatternKind::kArray, PatternKind::kSexp}) {
    if (PatternName(kind) == name) return kind;
  }
  return std::nullopt;
}

void Dump(const Program& program, std::ostream& output) {
  for (std::size_t pc = 0; pc < program.size(); ++pc) {
    output << pc << ": ";
    std::visit(Printer(output), program[pc]);
    output << '\n';
  }
  output << program.size() << ": end\n";
}

}  // namespace ir
