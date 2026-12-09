cmake_minimum_required(VERSION 3.22)
project(AriGramDesktopTests LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core)

set(ARIGRAM_CLIENT_TREE "${CMAKE_CURRENT_SOURCE_DIR}/../upstream"
    CACHE PATH "Patched Telegram Desktop source directory")
set(client_sources "${ARIGRAM_CLIENT_TREE}/Telegram/SourceFiles")

add_executable(arimoderation_test
    arimoderation_test.cpp
    "${client_sources}/settings/sections/arimoderation.cpp"
)
target_compile_features(arimoderation_test PRIVATE cxx_std_20)
target_compile_options(arimoderation_test PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_include_directories(arimoderation_test PRIVATE "${client_sources}")
target_link_libraries(arimoderation_test PRIVATE Qt6::Core)

enable_testing()
add_test(NAME arimoderation_test COMMAND arimoderation_test)

add_executable(ariguard_message_test
    ariguard_message_test.cpp
    "${client_sources}/settings/sections/ariguard_message.cpp"
)
target_compile_features(ariguard_message_test PRIVATE cxx_std_20)
target_compile_options(ariguard_message_test PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_include_directories(ariguard_message_test PRIVATE "${client_sources}")
target_link_libraries(ariguard_message_test PRIVATE Qt6::Core)
add_test(NAME ariguard_message_test COMMAND ariguard_message_test "${CMAKE_CURRENT_SOURCE_DIR}/../docs/ARISHIELD_TEST_VECTORS.tsv")

add_executable(arishield_status_test
    arishield_status_test.cpp
    "${client_sources}/settings/sections/arishield_status.cpp"
)
target_compile_features(arishield_status_test PRIVATE cxx_std_20)
target_compile_options(arishield_status_test PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
target_include_directories(arishield_status_test PRIVATE "${client_sources}")
target_link_libraries(arishield_status_test PRIVATE Qt6::Core)
add_test(NAME arishield_status_test COMMAND arishield_status_test)
