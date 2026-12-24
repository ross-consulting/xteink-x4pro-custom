FetchContent_GetProperties(arduinojson)
if(NOT arduinojson_POPULATED)
  FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                       SOURCE_SUBDIR no-build)
  FetchContent_MakeAvailable(arduinojson)
endif()

add_executable(BookStatsStoreTest
  BookStatsStoreTest.cpp
  ${REPO_ROOT}/src/BookStatsStore.cpp
)
target_include_directories(BookStatsStoreTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${arduinojson_SOURCE_DIR}/src
  ${REPO_ROOT}/src
  ${REPO_ROOT}/lib/LibraryIndex
)
target_link_libraries(BookStatsStoreTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(BookStatsStoreTest TEST_PREFIX "BookStatsStoreTest.")
