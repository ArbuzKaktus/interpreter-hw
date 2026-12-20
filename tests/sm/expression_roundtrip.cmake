execute_process(
  COMMAND "${INTERPRETER}" "${AST}"
  RESULT_VARIABLE status OUTPUT_VARIABLE expected ERROR_VARIABLE error)
if(NOT status STREQUAL "0" OR NOT error STREQUAL "")
  message(FATAL_ERROR "AST execution failed: ${error}")
endif()

execute_process(
  COMMAND "${INTERPRETER}" --emit-sm "${AST}"
  COMMAND "${INTERPRETER}" --sm
  RESULTS_VARIABLE statuses OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT statuses STREQUAL "0;0" OR NOT error STREQUAL "" OR NOT output STREQUAL expected)
  message(FATAL_ERROR "Expected [${expected}], compiled SM produced [${output}]: ${error}")
endif()
