function(check_failure error)
    set(AST "${CMAKE_CURRENT_BINARY_DIR}/invalid_frame.json")
    string(JOIN "," code ${ARGN})
    file(WRITE "${AST}" "[${code}]")
    set(EXPECTED_ERROR "${error}")
    include("${CMAKE_CURRENT_LIST_DIR}/../failure_case.cmake")
endfunction()

set(frame [[{"OPEN_FRAME":{"locals":1,"parameters":0}}]])
check_failure("nonnegative" [[{"LD":{"local":-1}}]])
check_failure("OPEN_FRAME needs 2 arguments"
    [[{"CONST":7},{"OPEN_FRAME":{"locals":0,"parameters":2}}]])
check_failure("Local variable 0 is not initialized" ${frame} [[{"LD":{"local":0}}]])
check_failure("Local variable index 1 is out of bounds" ${frame} [[{"LD":{"local":1}}]])
check_failure("Parameter index 0 is out of bounds" ${frame} [[{"CONST":1},{"ST":{"parameter":0}}]])

set(start [[{"JMP":"skip"},{"LABEL":"body"}]])
set(definition [[{"LABEL":"skip"},{"FUNCTION":{"name":"f","parameters":[],"entry":"body"}}]])
set(call [[{"CALL":{"name":"f","arity":0}}]])
check_failure("unknown label: body" ${definition})
check_failure("FUNCTION entry must be OPEN_FRAME" ${start} [["RETURN"]] ${definition})
check_failure("wrong number of arguments" ${start} ${frame} [["RETURN"]] ${definition}
    [[{"CALL":{"name":"f","arity":1}}]])
check_failure("stack underflow" ${start} ${frame} [["DROP","RETURN"]]
    ${definition} [[{"CONST":1}]] ${call})
check_failure("uninitialized variable: secret" ${start} ${frame}
    [[{"LD":"secret"},"RETURN"]] ${definition}
    [["SCOPE",{"CONST":1},{"ST":"secret"},"ENTER"]] ${call})

# SM и VM: тело функции заканчивается после OPEN_FRAME, ожидается ошибка об отсутствии RETURN.
check_failure("SM instruction 4: end of program without RETURN"
    ${definition} ${call} [[{"LABEL":"body"}]] ${frame})

# SM и VM: JMP обходит RETURN и ведёт в конец программы, ожидается ошибка на JMP.
check_failure("SM instruction 3: end of program without RETURN"
    ${start} ${frame} [[{"JMP":"end"},"RETURN"]]
    ${definition} ${call} [[{"LABEL":"end"}]])

# SM и VM: RETURN после ручного OPEN_FRAME без CALL должен вызвать ошибку вне функции.
check_failure("return outside function" ${frame} [["RETURN"]])

# SM и VM: SET_RESULT со значением на стеке вне функции должен вызвать ошибку.
check_failure("return outside function" [[{"CONST":1},"SET_RESULT"]])
