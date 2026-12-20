cmake_minimum_required(VERSION 3.20)
project(ast_interpreter LANGUAGES CXX)

include(FetchContent)

set(FETCHCONTENT_QUIET OFF)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE
    GIT_CONFIG http.lowSpeedLimit=1 http.lowSpeedTime=30
)
FetchContent_MakeAvailable(nlohmann_json)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(interpreter_ir src/ir/ir.cpp src/vm/vm.cpp src/vm/value.cpp)
target_include_directories(interpreter_ir PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(interpreter_ir PRIVATE -Wall -Wextra -Wpedantic)

set(INTERPRETER_SOURCES
    src/compiler/arm64.cpp
    src/cli/input.cpp
    src/compiler/ast_compiler.cpp
    src/compiler/compile_visitor.cpp
    src/interpreter/interpreter_visitor.cpp
    src/parser/ast/ast_loader.cpp
    src/parser/source.cpp
    src/sm/sm_loader.cpp
    src/sm/sm_writer.cpp)
list(TRANSFORM INTERPRETER_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
add_executable(interpreter src/cli/main.cpp ${INTERPRETER_SOURCES})
target_link_libraries(interpreter PRIVATE interpreter_ir)
target_link_libraries(interpreter PRIVATE nlohmann_json::nlohmann_json)
target_compile_options(interpreter PRIVATE -Wall -Wextra -Wpedantic)

include(CTest)
if(NOT BUILD_TESTING)
    return()
endif()
option(ENABLE_ARM64_TESTS "Build and run Darwin ARM64 assembly tests" OFF)
if(ENABLE_ARM64_TESTS AND NOT (APPLE AND CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "arm64" AND NOT CMAKE_CROSSCOMPILING))
    message(FATAL_ERROR "ENABLE_ARM64_TESTS requires native macOS ARM64")
endif()
add_subdirectory(tests)

add_test(
    NAME sm_jumps
    COMMAND ${CMAKE_COMMAND}
        -DINTERPRETER=$<TARGET_FILE:interpreter>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/jumps.cmake)

add_test(
    NAME ast_to_sm_roundtrip
    COMMAND ${CMAKE_COMMAND}
        -DINTERPRETER=$<TARGET_FILE:interpreter>
        -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/sample.json
        -DOUTPUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/compiled_sample.json
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/compiler_roundtrip.cmake)

if(ENABLE_ARM64_TESTS)
    add_test(
        NAME sm_to_arm64
        COMMAND ${CMAKE_COMMAND}
            -DINTERPRETER=$<TARGET_FILE:interpreter>
            -DHOST=${CMAKE_HOST_SYSTEM_NAME}-${CMAKE_HOST_SYSTEM_PROCESSOR}
            -DCXX=${CMAKE_CXX_COMPILER}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/arm64.cmake)
endif()

function(add_interpreter_test name ast input expected)
    add_test(
        NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            -DINTERPRETER=$<TARGET_FILE:interpreter>
            -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/${ast}
            "-DINPUT=${input}"
            -DMODE=${ARGN}
            "-DEXPECTED=${expected}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_case.cmake)
endfunction()

add_interpreter_test(sample_program sample.json 5 "15\\n")
add_interpreter_test(
    expressions
    expressions.json
    ""
    "10\\n4\\n21\\n2\\n1\\n1\\n0\\n1\\n1\\n1\\n0\\n1\\n1\\n"
)
foreach(program IN ITEMS expressions short_circuit)
    add_test(
        NAME sm_${program}_roundtrip
        COMMAND ${CMAKE_COMMAND}
            -DINTERPRETER=$<TARGET_FILE:interpreter>
            -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/${program}.json
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/expression_roundtrip.cmake)
endforeach()
add_interpreter_test(control_flow control_flow.json 3 "111\\n3\\n2\\n1\\n6\\n")
add_interpreter_test(ast_functions functions.json "" "13\\n0\\n" --dynamic-scope)
add_interpreter_test(ast_functions_strict functions.json "" "0\\n")
add_interpreter_test(
    ast_function_scope function_scope.l0 9 "25\\n[10, 20, 30]\\n[5, 8, 9]\\n"
)
add_interpreter_test(ast_function_return function_return.l0 "" "0\\n8\\n[7, 0]\\n")
set_tests_properties(ast_function_return PROPERTIES TIMEOUT 5)
add_interpreter_test(compound_assignment compound.json "" "7\\n")
add_interpreter_test(source_program source.l0 5 "15\\n")
add_test(
    NAME source_to_sm_roundtrip
    COMMAND ${CMAKE_COMMAND}
        -DINTERPRETER=$<TARGET_FILE:interpreter>
        -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/source.l0
        -DOUTPUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/compiled_source.json
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/compiler_roundtrip.cmake)
add_test(
    NAME function_slots_roundtrip
    COMMAND ${CMAKE_COMMAND}
        -DINTERPRETER=$<TARGET_FILE:interpreter>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/function_slots_roundtrip.cmake)
add_interpreter_test(
    sm_playground_export
    sm/control_flow.json
    7
    "6\\n4\\n2\\n1\\n1\\n"
)
add_interpreter_test(sm_reads_in_order sm/read_operands.json "7,2" "5\\n")
add_interpreter_test(sm_open_frame sm/open_frame.json "" "5\\n11\\n100\\n42\\n")
add_interpreter_test(sm_frame_calls sm/frame_calls.json "" "14\\n99\\n7\\n100\\n11\\n11\\n")
add_test(
    NAME sm_frame_errors
    COMMAND ${CMAKE_COMMAND}
        -DINTERPRETER=$<TARGET_FILE:interpreter>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/frame_errors.cmake)
add_interpreter_test(
    ast_structured_input
    structured_input.json
    "[\"a,b\", {4, -2}], Pair (Leaf, {})"
    "[[\"a,b\", {4, -2}], Pair (Leaf, {})]\\n"
)
add_interpreter_test(
    sm_structured_input
    sm/read.json
    "{Box([\"x,y\", -7]), {}, []}"
    "{Box ([\"x,y\", -7]), {}, []}\\n"
)
add_interpreter_test(
    sm_mixed_array_input
    sm/read.json
    "[-2; [3, \"a; b\"]; plain text]"
    "[-2, [3, \"a; b\"], \"plain text\"]\\n"
)
add_interpreter_test(
    ast_mixed_list_input
    structured_input.json
    "{1; [plain  text  , 2; 3], Leaf}, 4"
    "[{1, [\"plain  text\", 2, 3], Leaf}, 4]\\n"
)
add_interpreter_test(
    sm_overflow_branch
    sm/overflow_branch.json
    ""
    "-2147483648\\n2147483647\\n-2147483648\\n"
)
add_interpreter_test(
    ast_integer_range
    ast_integer_range.json
    ""
    "2147483648\\n"
)
add_interpreter_test(
    ast_integer_range_int32
    ast_integer_range.json
    ""
    "-2147483648\\n"
    --int32
)
add_interpreter_test(
    sm_playground_operators_negative
    sm/playground_operators.json
    " -7 , 3 "
    "-4\\n-10\\n-21\\n-2\\n-1\\n0\\n1\\n1\\n1\\n0\\n0\\n1\\n1\\n"
)
add_interpreter_test(
    sm_playground_operators_equal
    sm/playground_operators.json
    "3,3"
    "6\\n0\\n9\\n1\\n0\\n1\\n0\\n0\\n1\\n0\\n1\\n1\\n1\\n"
)
add_interpreter_test(
    sm_playground_for_elif
    sm/playground_for_elif.json
    6
    "26\\n"
)
add_interpreter_test(
    sm_playground_for_zero_iterations
    sm/playground_for_elif.json
    0
    "0\\n"
)
add_interpreter_test(sm_playground_skip sm/empty.json "" "")
add_interpreter_test(
    sm_accepts_int32_min
    sm/read.json
    "-2147483648, 2147483647"
    "-2147483648\\n"
)
add_interpreter_test(
    sm_arrays_strings
    sm/arrays_strings.json
    ""
    "5\\n2\\n98\\n3\\n"
)
add_interpreter_test(
    ast_arrays_strings
    arrays_strings.json
    ""
    "5\\n2\\n98\\n3\\n"
)
add_interpreter_test(
    array_operations
    array_operations.l0
    ""
    "[1, [4]]\\n[3]\\n[9, [4], 8]\\n1\\n1\\n1\\n1\\n"
)
add_test(
    NAME sm_array_operations_roundtrip
    COMMAND ${CMAKE_COMMAND}
        -DINTERPRETER=$<TARGET_FILE:interpreter>
        -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/array_operations.l0
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/expression_roundtrip.cmake)
add_interpreter_test(ast_string_concat string_concat.json "" "\"n=-12!\"\\n")
add_interpreter_test(sm_string_concat sm/string_concat.json "" "\"3/10\"\\n\"3/\"\\n")
add_interpreter_test(sm_string_alias sm/string_alias.json "" "90\\n90\\n3\\n")
add_interpreter_test(ast_sexp sexp.json "" "Node (1, Leaf)\\n{2}\\n")
add_test(
    NAME empty_list_pattern
    COMMAND ${CMAKE_COMMAND}
        -DINTERPRETER=$<TARGET_FILE:interpreter>
        -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/empty_list_pattern.l0
        -DOUTPUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/compiled_empty_list_pattern.json
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/pattern_roundtrip.cmake)
add_interpreter_test(ast_patterns patterns.json "" "5\\n10\\n7\\n8\\n")
add_interpreter_test(
    ast_structural_comparison
    structural_comparison.json
    ""
    "1\\n0\\n1\\n0\\n0\\n"
)
add_interpreter_test(ast_pattern_fallback pattern_fallback.json "" "4\\n")
add_interpreter_test(ast_array_pattern_string array_pattern_string.json "" "1\\n")
add_interpreter_test(
    sm_playground_patterns
    sm/playground_patterns.json
    ""
    "3\\n"
)
add_interpreter_test(
    sm_playground_pattern_fallback
    sm/playground_pattern_fallback.json
    ""
    "9\\n"
)
function(add_pattern_roundtrip name ast)
    add_test(
        NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            -DINTERPRETER=$<TARGET_FILE:interpreter>
            -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/${ast}.json
            -DOUTPUT_FILE=${CMAKE_CURRENT_BINARY_DIR}/compiled_${ast}.json
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/sm/pattern_roundtrip.cmake)
endfunction()

add_pattern_roundtrip(sm_pattern_roundtrip patterns)
add_pattern_roundtrip(sm_pattern_fallback_roundtrip pattern_fallback)
add_pattern_roundtrip(sm_array_pattern_string_roundtrip array_pattern_string)
add_interpreter_test(
    sm_sexp
    sm/sexp.json
    ""
    "Node (1, Leaf)\\n{1, 2}\\nNode (2)\\n"
)

function(add_interpreter_failure_test name ast input expected_error)
    add_test(
        NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            -DINTERPRETER=$<TARGET_FILE:interpreter>
            -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/${ast}
            -DINPUT=${input}
            -DMODE=${ARGN}
            -DEXPECTED_ERROR=${expected_error}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/failure_case.cmake)
endfunction()

add_interpreter_failure_test(
    ast_hidden_parameter function_hidden.l0 1 "uninitialized variable: p"
)
add_interpreter_failure_test(
    ast_hidden_local function_hidden.l0 2 "uninitialized variable: local"
)
add_interpreter_failure_test(
    ast_hidden_case function_hidden.l0 3 "uninitialized variable: matched"
)
add_interpreter_failure_test(
    ast_unknown_function function_call_error.l0 1 "undefined function: missing"
)
add_interpreter_failure_test(
    ast_not_function function_call_error.l0 2 "not a function: x"
)
add_interpreter_failure_test(
    ast_wrong_arity function_call_error.l0 3 "wrong number of arguments for sideEffect"
)
add_interpreter_failure_test(
    sm_reject_dynamic_scope sm/empty.json "" "--dynamic-scope requires AST execution"
    --dynamic-scope
)
add_interpreter_failure_test(
    undefined_variable
    undefined_variable.json
    ""
    "uninitialized variable: x"
)
add_interpreter_failure_test(
    division_by_zero
    division_by_zero.json
    ""
    "division by zero"
)
add_interpreter_failure_test(
    missing_input
    missing_input.json
    ""
    "not enough input values"
)
add_interpreter_failure_test(
    malformed_ast
    malformed_ast.json
    ""
    "unknown statement type"
)
add_interpreter_failure_test(
    invalid_unreachable_ast
    invalid_unreachable.json
    ""
    "unknown statement type"
)
add_interpreter_failure_test(
    ast_duplicate_declaration duplicate_declaration.json "" "duplicate declaration: x" --emit-json)
add_interpreter_failure_test(
    source_duplicate_variable duplicate_variable.l0 "" "duplicate declaration: x")
add_interpreter_failure_test(
    source_duplicate_parameter duplicate_parameter.l0 "" "duplicate parameter: x" --emit-json)
add_interpreter_failure_test(ast_empty_name empty_name.json "" "empty name")
add_interpreter_failure_test(ast_empty_parameter empty_parameter.json "" "empty parameter")
add_interpreter_test(ast_empty_return empty_return.json "" "0\\n")
add_test(NAME ast_emit_empty_return
    COMMAND interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/empty_return.json --emit-json)
set_tests_properties(ast_emit_empty_return PROPERTIES PASS_REGULAR_EXPRESSION [=["return": ""]=])
add_interpreter_failure_test(
    sm_unknown_label
    sm/unknown_label.json
    ""
    "unknown label: missing"
)
add_interpreter_failure_test(
    ast_pattern_failure
    pattern_failure.json
    ""
    "match failure on 1"
)
add_interpreter_failure_test(
    sm_playground_pattern_failure
    sm/playground_pattern_failure.json
    ""
    "match failure on 1"
)
add_interpreter_failure_test(
    ast_int32_invalid_constant
    ast_int32_invalid_constant.json
    ""
    "const must be a signed 32-bit integer"
    --int32
)
add_interpreter_failure_test(
    ast_int32_unused_input_out_of_range
    ast_integer_range.json
    -2147483649
    "input value is outside the signed 32-bit range"
    --int32
)
add_interpreter_failure_test(
    sm_invalid_constant
    sm/invalid_constant.json
    ""
    "CONST expects a signed 32-bit integer"
)
add_interpreter_failure_test(
    sm_stack_underflow
    sm/stack_underflow.json
    ""
    "stack underflow"
)
add_interpreter_failure_test(
    sm_missing_input
    sm/read_operands.json
    7
    "not enough input values for READ"
)
add_interpreter_failure_test(
    sm_discards_partial_output
    sm/partial_output.json
    ""
    "SM instruction 5: division by zero"
)
add_interpreter_failure_test(
    sm_duplicate_key
    sm/duplicate_key.json
    ""
    "duplicate JSON key: CONST"
)
add_interpreter_failure_test(
    sm_input_out_of_range
    sm/read.json
    2147483648
    "input value is outside the signed 32-bit range"
)
add_interpreter_failure_test(
    sm_unused_input_out_of_range
    sm/read.json
    "7,2147483648"
    "input value is outside the signed 32-bit range"
)
add_interpreter_failure_test(
    sm_nested_input_out_of_range
    sm/read.json
    "1, [{Box(2147483648)}]"
    "input value is outside the signed 32-bit range"
)
add_interpreter_failure_test(
    ast_invalid_nested_input
    structured_input.json
    "[1, 2}, 3"
    "unexpected token in --input"
)
add_interpreter_failure_test(
    sm_invalid_array_number sm/read.json "[12abc]" "unexpected token in --input"
)
add_interpreter_failure_test(
    sm_invalid_array_string sm/read.json "[\"bad]" "invalid string in --input"
)
add_interpreter_failure_test(
    sm_invalid_array_sexp sm/read.json "[Upper case]" "unexpected token in --input"
)
add_interpreter_failure_test(
    sm_trailing_input_comma
    sm/read.json
    "7,"
    "empty value in --input"
)
add_interpreter_failure_test(
    sm_input_leading_plus
    sm/read.json
    "+7"
    "invalid number in --input"
)
add_interpreter_failure_test(
    sm_eager_logical_error
    sm/eager_logical_error.json
    ""
    "SM instruction 3: division by zero"
)
add_interpreter_failure_test(
    sm_undefined_load
    sm/undefined_load.json
    ""
    "SM instruction 0: uninitialized variable: x"
)

add_test(
    NAME dump_ir
    COMMAND ${CMAKE_COMMAND}
        -DINTERPRETER=$<TARGET_FILE:interpreter>
        -DAST=${CMAKE_CURRENT_SOURCE_DIR}/tests/missing_input.json
        -DMODE=--dump-ir
        "-DEXPECTED=0: read \"x\"\\n1: end\\n"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_case.cmake)
