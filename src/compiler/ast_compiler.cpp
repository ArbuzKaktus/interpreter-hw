#include "compiler/ast_compiler.h"

#include <utility>

#include "parser/ast/ast_loader.h"

ir::Program CompileAst(const StmtPtr& ast, AstTarget target,
                       bool check_int32) {
  CompileVisitor visitor(target, check_int32);
  return visitor.Compile(*ast, true);
}

ir::Program CompileAst(const nlohmann::json& ast, AstTarget target,
                       bool check_int32) {
  return CompileAst(LoadProgram(ast), target, check_int32);
}
