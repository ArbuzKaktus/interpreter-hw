#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "cli/input.h"
#include "compiler/ast_compiler.h"
#include "compiler/arm64.h"
#include "interpreter/interpreter_visitor.h"
#include "parser/ast/ast_loader.h"
#include "parser/lexer/Lexer.h"
#include "parser/parser/Parser.h"
#include "parser/source.h"
#include "sm/sm_loader.h"
#include "sm/sm_writer.h"
#include "vm/vm.h"

namespace {

nlohmann::json CompileSm(const StmtPtr& ast) {
  return WriteSm(CompileAst(ast, AstTarget::kStackMachine));
}

nlohmann::json ParseProgram(std::istream& source) {
  using Event = nlohmann::json::parse_event_t;
  std::vector<std::set<std::string>> object_keys;
  return nlohmann::json::parse(
      source, [&object_keys](int, Event event, nlohmann::json& value) {
        if (event == Event::object_start) {
          object_keys.emplace_back();
        } else if (event == Event::object_end) {
          object_keys.pop_back();
        } else if (event == Event::key) {
          const auto& key = value.get_ref<const std::string&>();
          if (!object_keys.back().insert(key).second) {
            throw std::runtime_error("duplicate JSON key: " + key);
          }
        }
        return true;
      });
}

void RunSm(const SmProgram& program, runtime::Input& input) {
  std::ostringstream output;
  try {
    Execute(program.instructions, input, output, IntegerMode::kWrapping32);
  } catch (const ExecutionError& error) {
    throw std::runtime_error(
        "SM instruction " +
        std::to_string(program.source_indices.at(error.pc())) + ": " +
        error.what());
  }
  std::cout << output.view();
}

enum ExitCodes { SUCCESS, FAIL };

}  // namespace

int main(int argc, char* argv[]) {
  try {
    std::string program_path;
    bool sm = false;
    bool ast_int32 = false;
    bool dynamic_scope = false;
    bool dump_ir = false;
    bool emit_sm = false;
    bool emit_asm = false;
    bool emit_json = false;
    std::string input_text;
    for (int index = 1; index < argc; ++index) {
      const std::string_view argument = argv[index];
      if (argument == "--help") {
        std::cout << "Usage: interpreter [program.l0 | program.json] [--sm] "
                     "[--int32] [--input 1,2,3]\n"
                     "       [--dynamic-scope | --dump-ir | --emit-sm | "
                     "--emit-json | --emit-asm]\n"
                     "  --dynamic-scope  Legacy AST execution only. Expose caller "
                     "variables\n"
                     "                   and continue after return.\n";
        return ExitCodes::SUCCESS;
      }
      if (argument == "--dump-ir") {
        dump_ir = true;
      } else if (argument == "--emit-sm") {
        emit_sm = true;
      } else if (argument == "--emit-asm") {
        emit_asm = true;
      } else if (argument == "--emit-json") {
        emit_json = true;
      } else if (argument == "--sm") {
        sm = true;
      } else if (argument == "--int32") {
        ast_int32 = true;
      } else if (argument == "--dynamic-scope") {
        dynamic_scope = true;
      } else if (argument == "--input") {
        if (++index == argc) {
          throw std::runtime_error("--input requires values");
        }
        input_text = argv[index];
      } else if (program_path.empty()) {
        program_path = argument;
      } else {
        throw std::runtime_error("too many positional arguments");
      }
    }

    std::istream* source = &std::cin;
    std::ifstream file;
    if (!program_path.empty()) {
      file.open(program_path);
      if (!file) {
        throw std::runtime_error("cannot open file: " + program_path);
      }
      source = &file;
    }
    const bool is_source = program_path.ends_with(".l0");
    StmtPtr ast;
    nlohmann::json json;
    if (is_source) {
      const std::string code(std::istreambuf_iterator<char>{*source}, {});
      ast = Parser(Lexer(code).Tokenize()).Parse();
    } else {
      json = ParseProgram(*source);
      if (!json.is_array()) ast = LoadProgram(json);
    }
    const bool is_sm = sm || (!is_source && json.is_array());
    if (dynamic_scope &&
        (is_sm || dump_ir || emit_sm || emit_json || emit_asm)) {
      throw std::runtime_error("--dynamic-scope requires AST execution");
    }
    if (emit_asm) {
      if (emit_sm || dump_ir || emit_json) {
        throw std::runtime_error(
            "--emit-asm cannot be combined with --emit-sm, --emit-json or "
            "--dump-ir");
      }
      std::cout << (is_sm ? EmitArm64(json) : EmitArm64(CompileSm(ast)));
      return ExitCodes::SUCCESS;
    }
    if (emit_json) {
      if (is_sm || emit_sm || emit_asm) {
        throw std::runtime_error("--emit-json requires AST input");
      }
      std::cout << EmitJson(ast).dump(2) << '\n';
      return ExitCodes::SUCCESS;
    }
    if (emit_sm) {
      if (is_sm || dump_ir) {
        throw std::runtime_error(
            "--emit-sm requires AST input and no --dump-ir");
      }
      std::cout << CompileSm(ast).dump(2) << '\n';
      return ExitCodes::SUCCESS;
    }
    const bool use_int32 = is_sm || ast_int32;
    auto input = ParseInput(input_text, use_int32);
    if (is_sm) {
      const auto program = LoadSm(json);
      if (dump_ir) {
        ir::Dump(program.instructions, std::cout);
      } else {
        RunSm(program, input);
      }
    } else {
      // Compile first: the whole AST is validated before execution.
      const auto program = CompileAst(ast, AstTarget::kInterpreter, use_int32);
      if (dump_ir) {
        ir::Dump(program, std::cout);
      } else {
        ExecuteAst(ast, input, std::cout,
                   use_int32 ? IntegerMode::kWrapping32
                             : IntegerMode::kChecked64,
                   dynamic_scope);
      }
    }
  } catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << '\n';
    return ExitCodes::FAIL;
  }
}
