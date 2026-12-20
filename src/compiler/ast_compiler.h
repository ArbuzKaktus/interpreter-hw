#ifndef HW1_SRC_COMPILER_AST_COMPILER_H_
#define HW1_SRC_COMPILER_AST_COMPILER_H_

#include <nlohmann/json_fwd.hpp>

#include "compiler/compile_visitor.h"

ir::Program CompileAst(const StmtPtr& ast,
                       AstTarget target = AstTarget::kInterpreter,
                       bool check_int32 = false);
ir::Program CompileAst(const nlohmann::json& ast,
                       AstTarget target = AstTarget::kInterpreter,
                       bool check_int32 = false);

#endif  // HW1_SRC_COMPILER_AST_COMPILER_H_
