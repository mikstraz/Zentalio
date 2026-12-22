add_executable(MeditationTest
  CalmSoundTest.cpp
  MeditationLogTest.cpp
  ${REPO_ROOT}/src/meditation/CalmSound.cpp
  ${REPO_ROOT}/src/meditation/MeditationLogCore.cpp
  ${REPO_ROOT}/src/stats/ReadingStatsCore.cpp)
target_link_libraries(MeditationTest PRIVATE crosspoint_test_common GTest::gtest_main)
target_include_directories(MeditationTest PRIVATE ${REPO_ROOT}/src)
gtest_discover_tests(MeditationTest)
