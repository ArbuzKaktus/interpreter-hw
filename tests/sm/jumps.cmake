file(WRITE jumps.json [=[
  {"if":{"cond":{"const":1},
         "then":{"if":{"cond":{"const":0},"then":"skip","else":"skip"}},
         "else":"skip"}}
]=])
execute_process(
  COMMAND "${INTERPRETER}" --emit-sm jumps.json
  OUTPUT_VARIABLE sm COMMAND_ERROR_IS_FATAL ANY)
string(JSON matches EQUAL "${sm}" [=[
  [{"CONST":1},{"JZ":"L_6"},{"CONST":0},{"JZ":"L_6"},{"LABEL":"L_6"}]
]=])
if(NOT matches)
  message(FATAL_ERROR "Unexpected jumps: ${sm}")
endif()
