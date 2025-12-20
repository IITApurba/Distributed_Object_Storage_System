find_package(GTest REQUIRED)
include(GoogleTest)

function(dos_add_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE ${ARGN} GTest::gtest_main)
  gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60)
endfunction()

dos_add_test(crc32c_test dos_common)
dos_add_test(config_test dos_common)
dos_add_test(hash_ring_test dos_ring)
dos_add_test(wal_test dos_storage)
dos_add_test(engine_test dos_storage)
