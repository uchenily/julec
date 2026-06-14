cmake_minimum_required(VERSION 3.20)
project(julec_llvm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(LLVM REQUIRED CONFIG)
message(STATUS "Using LLVM ${LLVM_PACKAGE_VERSION}")

set(ANTLR_JAR "${CMAKE_SOURCE_DIR}/antlr/antlr.jar")
set(ANTLR_INSTALL "${CMAKE_SOURCE_DIR}/antlr/install")
set(ANTLR_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated/antlr")
set(ANTLR_STAMP "${ANTLR_GENERATED_DIR}/JuleParser.stamp")

add_custom_command(
  OUTPUT "${ANTLR_STAMP}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${ANTLR_GENERATED_DIR}"
  COMMAND java -jar "${ANTLR_JAR}" -Dlanguage=Cpp -visitor -no-listener
          -o "${ANTLR_GENERATED_DIR}" "${CMAKE_SOURCE_DIR}/grammar/Jule.g4"
  COMMAND "${CMAKE_COMMAND}" -E touch "${ANTLR_STAMP}"
  DEPENDS "${CMAKE_SOURCE_DIR}/grammar/Jule.g4"
  COMMENT "Generating ANTLR parser"
  VERBATIM
)

add_custom_target(generate_parser DEPENDS "${ANTLR_STAMP}")

set(GENERATED_SOURCES
  "${ANTLR_GENERATED_DIR}/JuleLexer.cpp"
  "${ANTLR_GENERATED_DIR}/JuleParser.cpp"
  "${ANTLR_GENERATED_DIR}/JuleBaseVisitor.cpp"
  "${ANTLR_GENERATED_DIR}/JuleVisitor.cpp"
)
set_source_files_properties(${GENERATED_SOURCES} PROPERTIES GENERATED TRUE)

add_executable(jlc
  src/main.cpp
  src/ast.cpp
  src/codegen.cpp
  src/parser.cpp
  ${GENERATED_SOURCES}
)
add_dependencies(jlc generate_parser)

target_include_directories(jlc PRIVATE
  include
  "${ANTLR_GENERATED_DIR}"
)
target_include_directories(jlc SYSTEM PRIVATE
  "${ANTLR_INSTALL}/include/antlr4-runtime"
  ${LLVM_INCLUDE_DIRS}
)

target_compile_definitions(jlc PRIVATE ${LLVM_DEFINITIONS})
target_compile_options(jlc PRIVATE -Wall -Wextra -Wpedantic)
target_link_directories(jlc PRIVATE "${ANTLR_INSTALL}/lib")
target_link_libraries(jlc PRIVATE antlr4-runtime LLVM)

set_target_properties(jlc PROPERTIES
  BUILD_RPATH "${ANTLR_INSTALL}/lib"
  INSTALL_RPATH "${ANTLR_INSTALL}/lib"
)
