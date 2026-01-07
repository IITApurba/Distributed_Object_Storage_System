set(GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${GENERATED_DIR})

set(PROTO_FILE ${CMAKE_CURRENT_SOURCE_DIR}/dos.proto)
set(GENERATED_SOURCES ${GENERATED_DIR}/dos.pb.cc ${GENERATED_DIR}/dos.grpc.pb.cc)

add_custom_command(
  OUTPUT ${GENERATED_SOURCES} ${GENERATED_DIR}/dos.pb.h ${GENERATED_DIR}/dos.grpc.pb.h
  COMMAND protobuf::protoc
  ARGS --proto_path=${CMAKE_CURRENT_SOURCE_DIR}
       --cpp_out=${GENERATED_DIR}
       --grpc_out=${GENERATED_DIR}
       --plugin=protoc-gen-grpc=${DOS_GRPC_PLUGIN}
       ${PROTO_FILE}
  DEPENDS ${PROTO_FILE}
  COMMENT "Generating gRPC sources"
  VERBATIM)

add_library(dos_proto STATIC ${GENERATED_SOURCES})
target_include_directories(dos_proto SYSTEM PUBLIC ${GENERATED_DIR})
target_link_libraries(dos_proto PUBLIC ${DOS_GRPC_LIB} protobuf::libprotobuf)
