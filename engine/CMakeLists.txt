# The Euclidean engine: plain C++17, no JUCE, no plugin code. A line-by-line copy of the Scripter script
# (tools/script/euclidean_rhythm_generator.js) working in beats, plus the control list (Controls).

add_library(euclid_engine STATIC
    src/Engine.cpp
    src/Controls.cpp
)

target_include_directories(euclid_engine PUBLIC include)
target_compile_features(euclid_engine PUBLIC cxx_std_17)

if(EUCLID_BUILD_TESTS)
    # Runs the engine through a scenario and prints its notes; the equivalence test (Node.js) compares them with the
    # real script's.
    add_executable(euclid_scriptdump tests/scriptdump.cpp)
    target_link_libraries(euclid_scriptdump PRIVATE euclid_engine)

    find_program(NODE_EXE node)
    if(NODE_EXE)
        add_test(NAME equivalence
                 COMMAND ${NODE_EXE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/equivalence_test.js
                         ${CMAKE_SOURCE_DIR}/tools/script/euclidean_rhythm_generator.js
                         $<TARGET_FILE:euclid_scriptdump>)
    endif()
endif()

# The engine must do the script's arithmetic exactly: no fused multiply-add (Apple's compiler would otherwise fuse
# a * b + c on Apple Silicon, which rounds once instead of twice and can move a note by the last bit of a beat).
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(euclid_engine PRIVATE -ffp-contract=off)
    if(TARGET euclid_scriptdump)
        target_compile_options(euclid_scriptdump PRIVATE -ffp-contract=off)
    endif()
endif()
