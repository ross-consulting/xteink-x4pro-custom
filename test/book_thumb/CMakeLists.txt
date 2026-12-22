add_executable(BookThumbTest
  BookThumbTest.cpp
  ${REPO_ROOT}/src/util/BookThumb.cpp
)
target_include_directories(BookThumbTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${REPO_ROOT}/src
)
target_link_libraries(BookThumbTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(BookThumbTest TEST_PREFIX "BookThumbTest.")
