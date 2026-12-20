file(WRITE slots.l0 [=[
{
  {
    var x = 3, initial = base(), later = 10;
    fun base() { return x + later }
    fun run(n, p) {
      var t, x = n * 10;
      fun sum(k) {
        var saved = k;
        if (k) return sum(k - 1) + saved;
        return x
      }
      read(t);
      read(p);
      p += t;
      { var n = p; n += 1; write(n) }
      switch (p) { case n -> n += 2; write(n) }
      {
        fun n() { return 1 }
        fun x() { return 2 }
        write(n); write(n());
        write(x); write(x())
      }
      result = sum(n) + x + p;
      return result
    }
    fun bar(foo) { fun foo() { return 4 } return foo }
    fun stop() { return; x = 99 }
    fun early() { while (1) { var x = 8; return x } }
    stop();
    write(initial);
    write(run(3, 0));
    write(result);
    write(early());
    write(bar(9));
    write(x)
  }
}
]=])

execute_process(
  COMMAND "${INTERPRETER}" slots.l0 --dump-ir
  RESULT_VARIABLE status OUTPUT_VARIABLE ir ERROR_VARIABLE error)
if(NOT status STREQUAL "0" OR NOT ir MATCHES "open_frame 3 2"
   OR NOT ir MATCHES "store local 2" OR NOT ir MATCHES "load parameter 0")
  message(FATAL_ERROR "Unexpected IR: ${error}${ir}")
endif()

execute_process(
  COMMAND "${INTERPRETER}" slots.l0 --emit-sm
  RESULT_VARIABLE status OUTPUT_VARIABLE sm ERROR_VARIABLE error)
if(NOT status STREQUAL "0")
  message(FATAL_ERROR "Compilation failed: ${error}")
endif()
string(REGEX REPLACE "[ \t\r\n]" "" code "${sm}")
foreach(fragment IN ITEMS
    [=["OPEN_FRAME":{"locals":3,"parameters":2}]=]
    [=["OPEN_FRAME":{"locals":1,"parameters":1}]=]
    [=["OPEN_FRAME":{"locals":0,"parameters":0}]=]
    [=["READ",{"ST":{"local":0}}]=]
    [=["READ",{"ST":{"parameter":1}}]=]
    [=["LD":{"local":2}]=]
    [=["LD":{"parameter":0}]=]
    [=["LD":"x"]=])
  string(FIND "${code}" "${fragment}" index)
  if(index EQUAL -1)
    message(FATAL_ERROR "Missing ${fragment} in ${sm}")
  endif()
endforeach()

file(WRITE slots.json "${sm}")
execute_process(
  COMMAND "${INTERPRETER}" --sm slots.json --input 4,5
  TIMEOUT 5 RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "0" OR
   NOT output STREQUAL "3\n10\n11\nfun ()\n1\nfun ()\n2\n48\n48\n8\nfun ()\n3\n")
  message(FATAL_ERROR "Unexpected SM result (${status}) [${output}]: ${error}")
endif()

set(AST "${CMAKE_CURRENT_BINARY_DIR}/shadow.l0")
set(EXPECTED_ERROR "not a function: foo")
set(MODE --emit-sm)
foreach(bar IN ITEMS "fun bar(foo) { return foo() }"
                     "fun bar(n) { var foo = n; return foo() }")
  file(WRITE "${AST}" "{ fun foo() { return 1 } ${bar} write(bar(9)) }")
  include("${CMAKE_CURRENT_LIST_DIR}/../failure_case.cmake")
endforeach()
