# Starter and terminal builds share one Ninja tree. Hold the lock across
# configuration too, since that rewrites the manifest Ninja reads.
file(MAKE_DIRECTORY build)
file(LOCK build/moppe.lock TIMEOUT 0 RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
  message(STATUS "Waiting for the current Moppe build to finish")
  file(LOCK build/moppe.lock)
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
  COMMAND_ERROR_IS_FATAL ANY)
execute_process(
  COMMAND "${CMAKE_COMMAND}" --build build --target moppe
  COMMAND_ERROR_IS_FATAL ANY)
