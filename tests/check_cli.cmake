# 清除当前测试进程继承的凭据，避免开发机的真实环境改变无凭据用例的结果。
unset(ENV{TG_BOT_TOKEN})
unset(ENV{TG_PROXY_USER})
unset(ENV{TG_PROXY_PASSWORD})
execute_process(COMMAND "${PROGRAM}" ${ARGS}
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error
    ENCODING UTF-8 TIMEOUT 5)

if(NOT "${status}" STREQUAL "${CODE}")
    message(FATAL_ERROR "Expected exit ${CODE}, got ${status}")
endif()
if("${output}${error}" MATCHES "DO_NOT_ECHO")
    message(FATAL_ERROR "Input leaked to output")
endif()

if(CODE EQUAL 0)
    set(actual "${output}")
    set(unexpected "${error}")
else()
    set(actual "${error}")
    set(unexpected "${output}")
endif()
string(FIND "${actual}" "${EXPECTED}" position)
if(NOT "${unexpected}" STREQUAL "" OR position LESS 0)
    message(FATAL_ERROR "Wrong output stream or missing text: ${EXPECTED}")
endif()
