add_executable(dosctl dosctl.cpp)
target_link_libraries(dosctl PRIVATE dos_client)
install(TARGETS dosctl RUNTIME DESTINATION bin)
