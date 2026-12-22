add_executable(ReadingStatsTest ReadingStatsTest.cpp ${REPO_ROOT}/src/stats/ReadingStatsCore.cpp)
target_link_libraries(ReadingStatsTest PRIVATE crosspoint_test_common GTest::gtest_main)
target_include_directories(ReadingStatsTest PRIVATE ${REPO_ROOT}/src)
gtest_discover_tests(ReadingStatsTest)
