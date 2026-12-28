add_executable(HalDisplayTest
  HalDisplayTest.cpp
  ${REPO_ROOT}/lib/hal/HalDisplay.cpp
)
target_include_directories(HalDisplayTest BEFORE PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${REPO_ROOT}/lib/hal
)
target_link_libraries(HalDisplayTest PRIVATE GTest::gtest_main)
gtest_discover_tests(HalDisplayTest TEST_PREFIX "HalDisplayTest.")
