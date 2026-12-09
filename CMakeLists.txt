cmake_minimum_required(VERSION 3.22)
project(BRICK64_MicroVM VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(B64_SANITIZE "Build with ASan+UBSan" OFF)
option(B64_FUZZ "Build libFuzzer harnesses (clang only)" OFF)
option(B64_BUILD_GUEST "Build static guest-agent and init" ON)
option(B64_BUILD_FIRECRACKER "Build the optional Firecracker API transport" OFF)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/CMake)
include(Sanitizers)
include(Fuzzing)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "BRICK-64-MicroVM targets Linux/KVM only")
endif()

add_compile_options(-Wall -Wextra -Werror -Wconversion -Wshadow -Wpedantic
                    -fno-exceptions -fstack-protector-strong -D_FORTIFY_SOURCE=2)

# ---- protocol: header-only, shared by host and guest ----
add_library(b64_protocol INTERFACE)
target_include_directories(b64_protocol INTERFACE ${CMAKE_SOURCE_DIR}/include)

# ---- shared host POSIX boundary ----
add_library(b64_sys STATIC
  src/sys/unique_fd.cpp
  src/sys/monotonic_clock.cpp)
target_link_libraries(b64_sys PUBLIC b64_protocol)
b64_apply_sanitizers(b64_sys)

# ---- optional Firecracker sibling backend transport ----
if(B64_BUILD_FIRECRACKER)
  find_package(Threads REQUIRED)
  add_library(b64_firecracker STATIC
    src/vmm/firecracker/firecracker_client.cpp)
  target_link_libraries(b64_firecracker PUBLIC b64_sys)
  b64_apply_sanitizers(b64_firecracker)

  add_executable(test_firecracker_client tests/integration/test_firecracker_client.cpp)
  target_link_libraries(test_firecracker_client PRIVATE b64_firecracker Threads::Threads)
  b64_apply_sanitizers(test_firecracker_client)
  add_test(NAME firecracker_transport COMMAND test_firecracker_client)
endif()

# ---- vmm-control ----
add_library(b64_vmm STATIC
  src/vmm-control/config.cpp
  src/vmm-control/kvm_backend.cpp
  src/vmm-control/jailer.cpp
  src/vmm-control/seccomp.cpp)
target_link_libraries(b64_vmm PUBLIC b64_protocol b64_sys)
b64_apply_sanitizers(b64_vmm)

add_executable(brick64-vmm src/vmm-control/main.cpp)
target_link_libraries(brick64-vmm PRIVATE b64_vmm)
b64_apply_sanitizers(brick64-vmm)

# ---- verification tools ----
add_executable(b64-bench-compare src/verification/bench_compare.cpp)
target_include_directories(b64-bench-compare PRIVATE ${CMAKE_SOURCE_DIR}/include)
b64_apply_sanitizers(b64-bench-compare)

# ---- guest side (static, no sanitizers: runs inside the VM) ----
if(B64_BUILD_GUEST AND NOT B64_SANITIZE)
  add_executable(b64-guest-agent src/guest-agent/agent.cpp)
  target_link_libraries(b64-guest-agent PRIVATE b64_protocol)
  target_link_options(b64-guest-agent PRIVATE -static)
  add_executable(b64-init rootfs/init/init.c)
  target_compile_options(b64-init PRIVATE -Wno-pedantic)
  target_link_options(b64-init PRIVATE -static)
endif()

# ---- tests ----
enable_testing()
add_executable(test_protocol tests/integration/test_protocol.cpp)
target_link_libraries(test_protocol PRIVATE b64_protocol)
b64_apply_sanitizers(test_protocol)
add_test(NAME protocol COMMAND test_protocol)

add_executable(test_sys tests/integration/test_sys.cpp)
target_link_libraries(test_sys PRIVATE b64_sys)
b64_apply_sanitizers(test_sys)
add_test(NAME sys_boundary COMMAND test_sys)

add_executable(test_config tests/integration/test_config.cpp)
target_link_libraries(test_config PRIVATE b64_vmm)
b64_apply_sanitizers(test_config)
add_test(NAME config COMMAND test_config)

add_executable(test_seccomp tests/isolation/test_seccomp.cpp)
target_link_libraries(test_seccomp PRIVATE b64_vmm)
b64_apply_sanitizers(test_seccomp)
add_test(NAME seccomp_kills_disallowed COMMAND test_seccomp)

add_test(NAME kernel_config_audit
  COMMAND bash ${CMAKE_SOURCE_DIR}/scripts/verify-kernel.sh --audit-fragments-only)
add_test(NAME determinism
  COMMAND bash ${CMAKE_SOURCE_DIR}/tests/determinism/run-determinism.sh 5)
set_tests_properties(determinism PROPERTIES LABELS "kvm" SKIP_RETURN_CODE 77)
add_test(NAME abi_contract
  COMMAND bash ${CMAKE_SOURCE_DIR}/tests/abi/run-abi.sh)
set_tests_properties(abi_contract PROPERTIES LABELS "kvm" SKIP_RETURN_CODE 77)
add_test(NAME upgrade_matrix
  COMMAND bash ${CMAKE_SOURCE_DIR}/scripts/proof-gate.sh --matrix)
set_tests_properties(upgrade_matrix PROPERTIES LABELS "kvm;matrix" SKIP_RETURN_CODE 77)

b64_add_fuzzers()
