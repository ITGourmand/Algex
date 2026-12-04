cmake_minimum_required(VERSION 3.30)
project(algex LANGUAGES CXX)

if("cxx_std_26" IN_LIST CMAKE_CXX_COMPILE_FEATURES)
    set(CMAKE_CXX_STANDARD 26)
else()
    set(CMAKE_CXX_STANDARD 23)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

find_package(Python 3.9 REQUIRED COMPONENTS Interpreter Development.Module OPTIONAL_COMPONENTS Development.SABIModule)
find_package(nanobind CONFIG REQUIRED)

set(ALGEX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
file(GLOB ALGEX_LIBRARY_SOURCES CONFIGURE_DEPENDS "${ALGEX_ROOT}/include/Algex/*.cpp")
file(STRINGS "${ALGEX_ROOT}/VERSION" ALGEX_VERSION LIMIT_COUNT 1)

nanobind_add_module(_algex NB_STATIC STABLE_ABI FREE_THREADED AlgexPython.cpp ${ALGEX_LIBRARY_SOURCES})
target_include_directories(_algex PRIVATE "${ALGEX_ROOT}/include")
target_compile_definitions(_algex PRIVATE ALGEX_VERSION="${ALGEX_VERSION}")
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND NOT APPLE)
    include(CheckLinkerFlag)
    check_linker_flag(CXX "-static-libstdc++" ALGEX_CAN_LINK_LIBSTDCXX_STATICALLY)
    if(ALGEX_CAN_LINK_LIBSTDCXX_STATICALLY)
        target_link_options(_algex PRIVATE -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL)
    endif()
endif()

install(TARGETS _algex LIBRARY DESTINATION algex)
install(FILES algex/__init__.py algex/_errors.py algex/py.typed DESTINATION algex)
nanobind_add_stub(_algex_stub INSTALL_TIME MODULE algex._algex OUTPUT algex/_algex.pyi PYTHON_PATH "." MARKER_FILE algex/py.typed
    PATTERN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/AlgexPython.stub-patterns")
