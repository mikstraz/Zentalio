add_executable(ChessTest
  ChessCoreTest.cpp
  ${REPO_ROOT}/src/chess/ChessCore.cpp)
target_link_libraries(ChessTest PRIVATE crosspoint_test_common GTest::gtest_main)
target_include_directories(ChessTest PRIVATE ${REPO_ROOT}/src)
gtest_discover_tests(ChessTest)
