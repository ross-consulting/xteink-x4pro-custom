FetchContent_GetProperties(arduinojson)
if(NOT arduinojson_POPULATED)
  FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                       SOURCE_SUBDIR no-build)
  FetchContent_MakeAvailable(arduinojson)
endif()

add_executable(RecentBooksStoreTest
  RecentBooksStoreTest.cpp
  ${REPO_ROOT}/src/RecentBooksStore.cpp
)
# PersistableStore.h and Logging.h come from the book_stats_store stubs.
target_include_directories(RecentBooksStoreTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${CMAKE_CURRENT_SOURCE_DIR}/../book_stats_store/stubs
  ${arduinojson_SOURCE_DIR}/src
  ${REPO_ROOT}/src
)
target_link_libraries(RecentBooksStoreTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(RecentBooksStoreTest TEST_PREFIX "RecentBooksStoreTest.")
