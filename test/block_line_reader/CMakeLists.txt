add_executable(BlockLineReaderTest
  BlockLineReaderTest.cpp
)

target_include_directories(BlockLineReaderTest PRIVATE
  ${REPO_ROOT}/src
)

target_link_libraries(BlockLineReaderTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(BlockLineReaderTest)
