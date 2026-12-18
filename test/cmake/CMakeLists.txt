cmake_minimum_required(VERSION 3.22)
project(ZeroCCDialectSmoke LANGUAGES C)

enable_testing()
include(CheckCSourceCompiles)
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
check_c_source_compiles([=[
  #if __STDC_VERSION__ != 202311L || __ZEROCC__ != 1
  #error incorrect compiler or dialect in try_compile
  #endif
  int main(void) { return 0; }
]=] ZEROCC_TRY_COMPILE_C23)
if(NOT ZEROCC_TRY_COMPILE_C23)
  message(FATAL_ERROR "ZeroCC C23 did not propagate into try_compile")
endif()

foreach(mode IN ITEMS strict gnu)
  foreach(std IN ITEMS 99 11 23)
    set(target ${mode}${std})
    # Keep the fixture out of Makefile's host-GCC test/*/*.c glob.
    add_executable(${target} src/dialect.c)
    set_target_properties(${target} PROPERTIES C_STANDARD ${std})
    target_compile_features(${target} PRIVATE c_std_${std})
    if(mode STREQUAL "gnu")
      set_target_properties(${target} PROPERTIES C_EXTENSIONS ON)
    endif()
    if(std EQUAL 99)
      target_compile_definitions(${target} PRIVATE EXPECTED=199901L)
    elseif(std EQUAL 11)
      target_compile_definitions(${target} PRIVATE EXPECTED=201112L)
    else()
      target_compile_definitions(${target} PRIVATE EXPECTED=202311L)
    endif()
    add_test(NAME ${target} COMMAND ${target})
  endforeach()
endforeach()
