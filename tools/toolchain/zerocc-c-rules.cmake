# CMake detects GNU 4.2 from ZeroCC's compatibility macros. Keep that ID for
# the platform rules, but replace its version-based C dialect capability map.
execute_process(COMMAND "${CMAKE_C_COMPILER}" --version
                RESULT_VARIABLE _zerocc_version_result
                OUTPUT_VARIABLE _zerocc_version)
if(NOT _zerocc_version_result STREQUAL "0" OR
   NOT _zerocc_version MATCHES "^ZeroCC C Compiler version ")
  message(FATAL_ERROR "The ZeroCC toolchain requires zerocc as CMAKE_C_COMPILER")
endif()
unset(_zerocc_version_result)
unset(_zerocc_version)

# Use the dependency-file switch the driver supports in generated build rules.
set(CMAKE_DEPFILE_FLAGS_C "-MMD -MT <DEP_TARGET> -MF <DEP_FILE>")

# C17 currently aliases C11, and the driver does not accept C90 as a mode.
foreach(_zerocc_std IN ITEMS 90 17)
  unset(CMAKE_C${_zerocc_std}_STANDARD_COMPILE_OPTION)
  unset(CMAKE_C${_zerocc_std}_EXTENSION_COMPILE_OPTION)
endforeach()
foreach(_zerocc_std IN ITEMS 99 11 23)
  set(CMAKE_C${_zerocc_std}_STANDARD_COMPILE_OPTION "-std=c${_zerocc_std}")
  set(CMAKE_C${_zerocc_std}_EXTENSION_COMPILE_OPTION "-std=gnu${_zerocc_std}")
endforeach()
unset(_zerocc_std)

# Advertise only level selectors, not GNU's version-based individual features.
macro(cmake_record_c_compile_features)
  set(_result 0)
  set(CMAKE_C99_COMPILE_FEATURES c_std_99)
  set(CMAKE_C11_COMPILE_FEATURES c_std_11)
  set(CMAKE_C23_COMPILE_FEATURES c_std_23)
endmacro()
