function(check_program json pattern expected_status expected_output)
  file(WRITE arm64.json "${json}")
  execute_process(
    COMMAND "${INTERPRETER}" --emit-asm arm64.json
    RESULT_VARIABLE status OUTPUT_VARIABLE asm ERROR_VARIABLE error)
  if(NOT status STREQUAL "0" OR NOT asm MATCHES "_main:"
     OR NOT asm MATCHES "${pattern}")
    message(FATAL_ERROR "Unexpected assembly: ${error}${asm}")
  endif()

  if(HOST STREQUAL "Darwin-arm64")
    file(WRITE arm64.s "${asm}")
    execute_process(
      COMMAND "${CXX}" -arch arm64 arm64.s -o arm64_test
      RESULT_VARIABLE status)
    if(NOT status STREQUAL "0")
      message(FATAL_ERROR "Cannot build arm64.s")
    endif()
    execute_process(
      COMMAND ./arm64_test
      RESULT_VARIABLE status OUTPUT_VARIABLE output)
    if(NOT status STREQUAL expected_status OR NOT output STREQUAL expected_output)
      message(FATAL_ERROR "Unexpected result: exit ${status}, stdout [${output}]")
    endif()
  endif()
endfunction()

check_program([=[
  [{"CONST":9},{"ST":"n"},{"LD":"n"},{"CONST":2},{"BINOP":"-"},
   {"CONST":6},{"BINOP":"*"},{"ST":"z"}]
]=] [=[ST "z"]=] 42 "")

check_program([=[
  {"write":{"binop":"%","left":{"const":-17},"right":{"const":5}}}
]=] "_printf" 0 "-2\n")

file(WRITE arm64.json [=[[{"CONST":1},{"LABEL":"here"},"READ"]]=])
execute_process(
  COMMAND "${INTERPRETER}" --sm --emit-asm arm64.json
  RESULT_VARIABLE status OUTPUT_VARIABLE asm ERROR_VARIABLE error)
if(NOT status STREQUAL "1" OR NOT asm STREQUAL ""
   OR NOT error MATCHES "SM instruction 2: unsupported.*READ")
  message(FATAL_ERROR "Expected READ diagnostic without assembly: ${error}${asm}")
endif()

# Control flow: a countdown loop must place labels and conditional branches.
check_program([=[
  [{"CONST":3},{"ST":"i"},{"LABEL":"loop"},{"LD":"i"},{"CONST":0},
   {"BINOP":">"},{"JZ":"done"},{"LD":"i"},{"CONST":1},{"BINOP":"-"},
   {"ST":"i"},{"JMP":"loop"},{"LABEL":"done"},{"LD":"i"},"WRITE"]
]=] "b\\.eq" 0 "0\\n")

# Comparisons are computed with cmp/cset.
check_program([=[
  [{"CONST":2},{"CONST":3},{"BINOP":"<"},"WRITE"]
]=] "cset w8, lt" 0 "1\\n")
