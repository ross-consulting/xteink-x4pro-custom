add_executable(SeriesCatalogTest
  SeriesCatalogTest.cpp
  ${REPO_ROOT}/lib/LibraryIndex/SeriesCatalog.cpp
  ${REPO_ROOT}/lib/LibraryIndex/LibraryText.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)

target_include_directories(SeriesCatalogTest PRIVATE
  ${REPO_ROOT}/lib/LibraryIndex
  ${REPO_ROOT}/lib/Utf8
)

target_link_libraries(SeriesCatalogTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(SeriesCatalogTest TEST_PREFIX "SeriesCatalogTest.")
