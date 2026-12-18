cmake_minimum_required(VERSION 3.21)

project(psmoveserviceex_gateway
    VERSION 0.1.0
    DESCRIPTION "Network gateway and client for PSMoveServiceEx"
    LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT WIN32)
    # Strict C11 hides POSIX declarations that libuv's headers rely on.
    add_compile_definitions(_DEFAULT_SOURCE _POSIX_C_SOURCE=200809L)
endif()

option(PSGW_BUILD_TESTS "Build the test suite" ON)

find_package(libuv CONFIG REQUIRED)
if(TARGET libuv::uv_a)
    set(PSGW_UV libuv::uv_a)
elseif(TARGET libuv::uv)
    set(PSGW_UV libuv::uv)
elseif(TARGET uv_a)
    set(PSGW_UV uv_a)
else()
    set(PSGW_UV uv)
endif()

if(MSVC)
    set(PSGW_WARNINGS /W4 /wd4996 /wd4100)
else()
    set(PSGW_WARNINGS -Wall -Wextra -Wpedantic -Wno-unused-parameter)
endif()

configure_file(src/common/psgw_version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/psgw_version.h @ONLY)

# Core library: protocol helpers plus the gateway and client engines.
# The executables are thin wrappers so the engines can be tested in-process.
add_library(psgw_core STATIC
    src/common/psgw_log.c
    src/common/psgw_pb.c
    src/common/psgw_framer.c
    src/common/psgw_link.c
    src/common/psgw_net.c
    src/gateway/psgw_gateway.c
    src/client/psgw_client.c
)
target_include_directories(psgw_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/common
    ${CMAKE_CURRENT_SOURCE_DIR}/src/gateway
    ${CMAKE_CURRENT_SOURCE_DIR}/src/client
    ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(psgw_core PUBLIC ${PSGW_UV})
target_compile_options(psgw_core PRIVATE ${PSGW_WARNINGS})
if(WIN32)
    target_compile_definitions(psgw_core PUBLIC WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

add_executable(psmsex-gateway src/gateway/main.c src/common/psgw_cli.c)
target_link_libraries(psmsex-gateway PRIVATE psgw_core)
target_compile_options(psmsex-gateway PRIVATE ${PSGW_WARNINGS})

add_executable(psmsex-client src/client/main.c src/common/psgw_cli.c)
target_link_libraries(psmsex-client PRIVATE psgw_core)
target_compile_options(psmsex-client PRIVATE ${PSGW_WARNINGS})

add_executable(psmsex-probe src/probe/main.c src/common/psgw_cli.c)
target_link_libraries(psmsex-probe PRIVATE psgw_core)
target_compile_options(psmsex-probe PRIVATE ${PSGW_WARNINGS})

install(TARGETS psmsex-gateway psmsex-client psmsex-probe RUNTIME DESTINATION bin)
install(FILES README.md CHANGELOG.md LICENSE DESTINATION .)
install(DIRECTORY docs/ DESTINATION docs)
install(DIRECTORY config/ DESTINATION config)
if(WIN32)
    install(FILES
        scripts/windows/start-gateway.bat
        scripts/windows/start-client.bat
        scripts/windows/probe.bat
        scripts/windows/firewall-gateway.ps1
        DESTINATION .)
endif()

if(PSGW_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
