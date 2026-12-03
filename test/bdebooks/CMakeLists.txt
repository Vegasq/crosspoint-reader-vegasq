add_executable(BdeBooksTest BdeBooksTest.cpp ${REPO_ROOT}/src/network/BdeBooksParser.cpp)
target_include_directories(BdeBooksTest PRIVATE ${REPO_ROOT}/src/network)
target_link_libraries(BdeBooksTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(BdeBooksTest)
