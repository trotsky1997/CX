# SPDX-License-Identifier: Apache-2.0
file(MAKE_DIRECTORY "${FIXTURE_DIR}")
set(cert "${FIXTURE_DIR}/localhost.pem")
set(key "${FIXTURE_DIR}/localhost-key.pem")
execute_process(COMMAND "${OPENSSL}" req -x509 -newkey rsa:2048 -nodes -days 1
  -subj "/CN=localhost" -addext "subjectAltName=DNS:localhost"
  -keyout "${key}" -out "${cert}"
  RESULT_VARIABLE generated OUTPUT_QUIET ERROR_VARIABLE diagnostic)
if(NOT generated EQUAL 0)
  message(FATAL_ERROR "TLS test certificate generation failed: ${diagnostic}")
endif()
execute_process(COMMAND "${TEST_TOOL}" "${cert}" "${key}"
  RESULT_VARIABLE tested OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic TIMEOUT 20)
if(NOT tested EQUAL 0)
  message(FATAL_ERROR "Local TLS server test failed: ${output} ${diagnostic}")
endif()
