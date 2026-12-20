#ifndef HW1_SRC_COMPILER_COMPILE_VISITOR_H_
#define HW1_SRC_COMPILER_COMPILE_VISITOR_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "ir/ir.h"
#include "parser/ast/ast.h"

enum class AstTarget { kInterpreter, kStackMachine };

// Generates the stack-machine IR from the AST object tree.
class CompileVisitor final : public NodeVisitor {
 public:
  CompileVisitor(AstTarget target, bool check_int32)
      : target_(target), check_int32_(check_int32) {}

  // `top_level` keeps the root scope variables in the global store for
  // assembly output, mirroring the playground.
  ir::Program Compile(Statement& program, bool top_level);

  void Visit(IdentifierExpr& node) override;
  void Visit(LiteralExpr& node) override;
  void Visit(BinaryExpr& node) override;
  void Visit(CallExpr& node) override;
  void Visit(IndexExpr& node) override;
  void Visit(LengthExpr& node) override;
  void Visit(ListExpr& node) override;
  void Visit(MapExpr& node) override;
  void Visit(ConstructorExpr& node) override;

  void Visit(BlockStmt& node) override;
  void Visit(ReadStmt& node) override;
  void Visit(WriteStmt& node) override;
  void Visit(ExprStmt& node) override;
  void Visit(AssignStmt& node) override;
  void Visit(SetElemStmt& node) override;
  void Visit(WhileStmt& node) override;
  void Visit(DoWhileStmt& node) override;
  void Visit(ForStmt& node) override;
  void Visit(IfStmt& node) override;
  void Visit(SkipStmt& node) override;
  void Visit(ReturnStmt& node) override;
  void Visit(ScopeStmt& node) override;
  void Visit(SwitchStmt& node) override;

  void Visit(WildcardPattern& node) override;
  void Visit(NamePattern& node) override;
  void Visit(LiteralPattern& node) override;
  void Visit(AsPattern& node) override;
  void Visit(SequencePattern& node) override;
  void Visit(ConstructorPattern& node) override;
  void Visit(TypePattern& node) override;
  void Visit(NestedPattern& node) override;

 private:
  using Path = std::vector<std::size_t>;
  using Bindings = std::vector<std::pair<std::string, Path>>;

  struct Frame {
    std::size_t locals = 0;
    std::vector<ir::Store> variables;
  };

  ir::Store Resolve(const std::string& name) const;
  std::size_t Emit(ir::Instruction instruction);
  template <typename JumpType>
  void Patch(std::size_t index);
  std::int64_t Constant(std::int64_t value) const;
  ir::BinaryOp ParseOperator(const std::string& symbol, bool compound) const;
  void CompileCall(CallExpr& call);
  void CompileFunction(FunctionDecl& function);
  void CompileRootScope(ScopeStmt& scope, bool top_level);
  void CompileLoop(ExprPtr& condition, const StmtPtr& body, bool post_test);
  void LoadPathValue(const Path& path);
  void LoadPatternValue();
  void Test(ir::PatternTest predicate);
  void EqualityCheck();
  void VisitListElement(const std::vector<PatternPtr>& elements,
                        std::size_t position);

  AstTarget target_;
  bool check_int32_;
  ir::Program program_;
  std::optional<Frame> frame_;
  // Pattern context: the path to the subvalue under test plus the failure
  // jumps and bindings of the branch being compiled.
  Path path_;
  std::vector<std::size_t>* failures_ = nullptr;
  Bindings* bindings_ = nullptr;
};

#endif  // HW1_SRC_COMPILER_COMPILE_VISITOR_H_
