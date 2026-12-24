FetchContent_GetProperties(arduinojson)
if(NOT arduinojson_POPULATED)
  FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                       SOURCE_SUBDIR no-build)
  FetchContent_MakeAvailable(arduinojson)
endif()

add_executable(BookStatsFileTest
  BookStatsFileTest.cpp
  ${REPO_ROOT}/src/BookStatsStore.cpp
  ${REPO_ROOT}/src/BookStatsStoreFile.cpp
  ${REPO_ROOT}/lib/Serialization/PersistableStore.cpp
)
target_compile_definitions(BookStatsFileTest PRIVATE ARDUINOJSON_ENABLE_ARDUINO_STRING=1)
target_include_directories(BookStatsFileTest PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs
  ${arduinojson_SOURCE_DIR}/src
  ${REPO_ROOT}/src
  ${REPO_ROOT}/lib/Serialization
  ${REPO_ROOT}/lib/LibraryIndex
)
target_link_libraries(BookStatsFileTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(BookStatsFileTest TEST_PREFIX "BookStatsFileTest.")
