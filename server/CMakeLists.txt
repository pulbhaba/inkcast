cmake_minimum_required(VERSION 3.25)

project(inkcast VERSION 1.2.0 DESCRIPTION "Live digital whiteboard from a phone camera over paper" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(boost_beast CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(doctest CONFIG REQUIRED)
find_package(Stb REQUIRED)

# High warnings, as errors, on our own targets only. Dependencies come in as imported targets,
# whose headers CMake marks as system headers, so their warnings don't stop the build.
function(inkcast_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /WX /external:W0 /permissive- /utf-8 /bigobj)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
endfunction()

# The web viewer, embedded from web/dist into a generated source file.
set(INKCAST_WEB_DIST "${CMAKE_CURRENT_SOURCE_DIR}/../web/dist" CACHE PATH "Built web viewer to embed")
if(NOT EXISTS "${INKCAST_WEB_DIST}/index.html")
  message(FATAL_ERROR
    "The web viewer is not built: ${INKCAST_WEB_DIST}/index.html is missing.\n"
    "Run `pnpm install --frozen-lockfile && pnpm build` in web/ before configuring the server.")
endif()
file(GLOB_RECURSE web_dist_files CONFIGURE_DEPENDS "${INKCAST_WEB_DIST}/*")
set(web_assets_cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/web_assets.cpp")
add_custom_command(
  OUTPUT "${web_assets_cpp}"
  COMMAND "${CMAKE_COMMAND}" "-DINPUT_DIR=${INKCAST_WEB_DIST}" "-DOUTPUT_FILE=${web_assets_cpp}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_web_assets.cmake"
  DEPENDS ${web_dist_files} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_web_assets.cmake"
  COMMENT "Embedding the web viewer from ${INKCAST_WEB_DIST}"
  VERBATIM)

# The shape model's weights (third_party/shape_cnn, MIT licence), embedded the same way.
set(shape_model_cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/shape_model_data.cpp")
add_custom_command(
  OUTPUT "${shape_model_cpp}"
  COMMAND "${CMAKE_COMMAND}" "-DINPUT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/third_party/shape_cnn/shape_cnn.bin"
          "-DOUTPUT_FILE=${shape_model_cpp}" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_blob.cmake"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/shape_cnn/shape_cnn.bin"
          "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_blob.cmake"
  COMMENT "Embedding the shape model"
  VERBATIM)

# Everything but main(), so the tests link the same code.
add_library(inkcast_core STATIC
  src/board/action_planner.cpp
  src/board/board_store.cpp
  src/cli/command.cpp
  src/collect/collector.cpp
  src/collect/drawing_json.cpp
  src/collect/drawing_store.cpp
  src/http/http_server.cpp
  src/http/router.cpp
  src/http/websockets.cpp
  src/image/codec.cpp
  src/image/components.cpp
  src/ink/drawing_split.cpp
  src/ink/ink_extractor.cpp
  src/ink/marked_image.cpp
  src/ink/region_diff.cpp
  src/interpret/anthropic_api.cpp
  src/interpret/answer.cpp
  src/interpret/http_client.cpp
  src/interpret/local_interpreter.cpp
  src/interpret/model_interpreter.cpp
  src/interpret/null_interpreter.cpp
  src/interpret/openai_chat_api.cpp
  src/interpret/providers.cpp
  src/interpret/root_certificates.cpp
  src/interpret/shape_model.cpp
  src/protocol/board_json.cpp
  src/protocol/frame_message.cpp
  src/protocol/json_reader.cpp
  src/protocol/messages_json.cpp
  src/session/frame_pipeline.cpp
  src/session/session_hub.cpp
  "${web_assets_cpp}"
  "${shape_model_cpp}")
target_include_directories(inkcast_core PUBLIC src)
target_include_directories(inkcast_core SYSTEM PRIVATE "${Stb_INCLUDE_DIR}" third_party/shape_cnn)
target_compile_definitions(inkcast_core PUBLIC
  INKCAST_VERSION="${PROJECT_VERSION}"
  $<$<PLATFORM_ID:Windows>:_WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX>)
target_link_libraries(inkcast_core PUBLIC inkcast_sketch Boost::beast nlohmann_json::nlohmann_json OpenSSL::SSL OpenSSL::Crypto)
if(WIN32)
  # crypt32 reads the Windows root certificate store for TLS.
  target_link_libraries(inkcast_core PUBLIC ws2_32 mswsock crypt32)
endif()
inkcast_warnings(inkcast_core)

add_executable(inkcast src/main.cpp src/debug/debug_command.cpp src/replay/replay_command.cpp)
target_link_libraries(inkcast PRIVATE inkcast_core)
inkcast_warnings(inkcast)

# Renders the page fixtures in ../fixtures: `make-fixtures <output dir>`.
add_executable(make-fixtures tools/make_fixtures.cpp)
target_link_libraries(make-fixtures PRIVATE inkcast_core)
inkcast_warnings(make-fixtures)

# Sends photos to a running server over the phone protocol:
# `fake-phone [--interval <ms>] <ws://host:port/phone> <photo.jpg>...`
add_executable(fake-phone tools/fake_phone.cpp)
target_link_libraries(fake-phone PRIVATE inkcast_core)
inkcast_warnings(fake-phone)

enable_testing()
add_executable(inkcast_tests
  tests/main.cpp
  tests/action_planner_test.cpp
  tests/anthropic_api_test.cpp
  tests/board_store_test.cpp
  tests/collect_test.cpp
  tests/command_test.cpp
  tests/frame_message_test.cpp
  tests/frame_pipeline_test.cpp
  tests/http_client_test.cpp
  tests/http_server_test.cpp
  tests/ink_extractor_test.cpp
  tests/latest_frame_slot_test.cpp
  tests/local_interpreter_test.cpp
  tests/marked_image_test.cpp
  tests/model_interpreter_test.cpp
  tests/openai_chat_api_test.cpp
  tests/providers_test.cpp
  tests/region_diff_test.cpp
  tests/region_split_test.cpp
  tests/session_test.cpp
  tests/shape_model_test.cpp
  tests/stroke_tracing_test.cpp
  tests/protocol_examples_test.cpp)
target_link_libraries(inkcast_tests PRIVATE inkcast_core doctest::doctest)
target_compile_definitions(inkcast_tests PRIVATE
  INKCAST_PROTOCOL_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../protocol/examples"
  INKCAST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures"
  INKCAST_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
inkcast_warnings(inkcast_tests)
include("${doctest_DIR}/doctest.cmake")
doctest_discover_tests(inkcast_tests)

# The shape recogniser: a library of its own, with its own tests.
add_subdirectory(sketch)

include(cmake/packaging.cmake)
