#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "cli/input.h"
#include "compiler/ast_compiler.h"
#include "parser/source.h"
#include "sm/sm_loader.h"
#include "sm/sm_writer.h"
#include "compiler/arm64.h"
#include "vm/vm.h"

namespace {

nlohmann::json CompileSm(const nlohmann::json& ast) {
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
  std::cout << output.str();
}

enum ExitCodes { SUCCESS, FAIL };

}  // namespace

int main(int argc, char* argv[]) {
  try {
    std::string program_path;
    bool sm = false;
    bool ast_int32 = false;
    bool dump_ir = false;
    bool emit_sm = false;
    bool emit_asm = false;
    std::string input_text;
    for (int index = 1; index < argc; ++index) {
      const std::string argument = argv[index];
      if (argument == "--help") {
        std::cout << "Usage: interpreter [program.json] [--sm] [--int32] "
                     "[--input 1,2,3] [--dump-ir | --emit-sm]\n";
        std::cout << "       interpreter [program.json] [--sm] --emit-asm\n";
        return ExitCodes::SUCCESS;
      }
      if (argument == "--dump-ir") {
        dump_ir = true;
      } else if (argument == "--emit-sm") {
        emit_sm = true;
      } else if (argument == "--emit-asm") {
        emit_asm = true;
      } else if (argument == "--sm") {
        sm = true;
      } else if (argument == "--int32") {
        ast_int32 = true;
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
    const bool is_source =
        program_path.size() >= 3 &&
        program_path.compare(program_path.size() - 3, 3, ".l0") == 0;
    const auto json = is_source ? ParseSource(*source) : ParseProgram(*source);
    const bool is_sm = sm || json.is_array();
    if (emit_asm) {
      if (emit_sm || dump_ir) {
        throw std::runtime_error(
            "--emit-asm cannot be combined with --emit-sm or --dump-ir");
      }
      std::cout << (is_sm ? EmitArm64(json) : EmitArm64(CompileSm(json)));
      return ExitCodes::SUCCESS;
    }
    if (emit_sm) {
      if (is_sm || dump_ir) {
        throw std::runtime_error(
            "--emit-sm requires AST input and no --dump-ir");
      }
      std::cout << CompileSm(json).dump(2) << '\n';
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
      const auto program = CompileAst(json, AstTarget::kInterpreter, use_int32);
      if (dump_ir) {
        ir::Dump(program, std::cout);
      } else {
        Execute(program, input, std::cout,
                use_int32 ? IntegerMode::kWrapping32 : IntegerMode::kChecked64);
      }
    }
  } catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << '\n';
    return ExitCodes::FAIL;
  }
}
