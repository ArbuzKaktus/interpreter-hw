#ifndef HW1_SRC_INTERPRETER_INTERPRETER_VISITOR_H_
#define HW1_SRC_INTERPRETER_INTERPRETER_VISITOR_H_

#include <iosfwd>

#include "parser/ast/ast.h"
#include "vm/vm.h"

// Executes the AST object tree directly, without compiling it to IR. The
// runtime semantics (values, heap, arithmetic, diagnostics) are shared with
// the stack-machine VM.
void ExecuteAst(const StmtPtr& program, runtime::Input& input,
                std::ostream& output, IntegerMode mode = IntegerMode::kChecked64,
                bool dynamic_scope = false);

#endif  // HW1_SRC_INTERPRETER_INTERPRETER_VISITOR_H_
