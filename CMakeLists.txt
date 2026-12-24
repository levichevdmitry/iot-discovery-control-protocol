cmake_minimum_required(VERSION 3.16)
if(NOT COMMAND idf_component_register)
    project(IDCP VERSION 0.2.0 LANGUAGES CXX)
endif()

set(IDCP_SOURCES
    src/idcp/ManifestBuilder.cpp
    src/idcp/DeviceClient.cpp
    src/idcp/HubServer.cpp
    src/internal/protocol/ChannelValidator.cpp
    src/internal/protocol/MessageCodec.cpp
    src/internal/common/GlobMatcher.cpp
    src/internal/common/PolicyEvaluator.cpp
    src/internal/transport/TcpFraming.cpp
    src/internal/platform/SocketTransport.cpp)
list(APPEND IDCP_SOURCES src/internal/platform/ExecutionRunner.cpp)

if(COMMAND idf_component_register)
    idf_component_register(SRCS ${IDCP_SOURCES} INCLUDE_DIRS "src"
        PRIV_REQUIRES lwip esp_timer esp_wifi esp_netif esp_hw_support freertos
        REQUIRES arduinojson)
    target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
    return()
endif()

find_path(ARDUINOJSON_INCLUDE_DIR ArduinoJson.h
    HINTS "$ENV{HOME}/Documents/Arduino/libraries/ArduinoJson/src")
if(NOT ARDUINOJSON_INCLUDE_DIR)
    message(FATAL_ERROR "ArduinoJson 7 headers required; set ARDUINOJSON_INCLUDE_DIR")
endif()
find_package(Threads REQUIRED)

add_library(idcp_core STATIC ${IDCP_SOURCES})
target_include_directories(idcp_core PUBLIC src ${ARDUINOJSON_INCLUDE_DIR})
target_compile_features(idcp_core PUBLIC cxx_std_17)
target_link_libraries(idcp_core PUBLIC Threads::Threads)

include(CTest)
if(BUILD_TESTING)
    add_executable(idcp_unit_tests tests/unit/core_tests.cpp)
    target_link_libraries(idcp_unit_tests PRIVATE idcp_core)
    add_test(NAME idcp_unit_tests COMMAND idcp_unit_tests)
    add_executable(idcp_lifecycle_tests tests/unit/lifecycle_tests.cpp)
    target_link_libraries(idcp_lifecycle_tests PRIVATE idcp_core)
    add_test(NAME idcp_lifecycle_tests COMMAND idcp_lifecycle_tests)
    add_executable(idcp_session_tests tests/unit/session_tests.cpp)
    target_link_libraries(idcp_session_tests PRIVATE idcp_core)
    add_test(NAME idcp_session_tests COMMAND idcp_session_tests)
    add_executable(idcp_discovery_tests tests/unit/discovery_tests.cpp)
    target_link_libraries(idcp_discovery_tests PRIVATE idcp_core)
    add_test(NAME idcp_discovery_tests COMMAND idcp_discovery_tests)
    add_executable(idcp_recovery_tests tests/unit/recovery_tests.cpp)
    target_link_libraries(idcp_recovery_tests PRIVATE idcp_core)
    add_test(NAME idcp_recovery_tests COMMAND idcp_recovery_tests)
    add_executable(idcp_policy_tests tests/unit/policy_tests.cpp)
    target_link_libraries(idcp_policy_tests PRIVATE idcp_core)
    add_test(NAME idcp_policy_tests COMMAND idcp_policy_tests)
    add_executable(idcp_policy_integration_tests tests/unit/policy_integration_tests.cpp)
    target_link_libraries(idcp_policy_integration_tests PRIVATE idcp_core)
    add_test(NAME idcp_policy_integration_tests COMMAND idcp_policy_integration_tests)
    add_executable(idcp_policy_discovery_tests tests/unit/policy_discovery_tests.cpp)
    target_link_libraries(idcp_policy_discovery_tests PRIVATE idcp_core)
    add_test(NAME idcp_policy_discovery_tests COMMAND idcp_policy_discovery_tests)
    add_executable(idcp_policy_async_tests tests/unit/policy_async_tests.cpp)
    target_link_libraries(idcp_policy_async_tests PRIVATE idcp_core)
    add_test(NAME idcp_policy_async_tests COMMAND idcp_policy_async_tests)
    add_executable(idcp_policy_renewal_tests tests/unit/policy_renewal_tests.cpp)
    target_link_libraries(idcp_policy_renewal_tests PRIVATE idcp_core)
    add_test(NAME idcp_policy_renewal_tests COMMAND idcp_policy_renewal_tests)
    add_executable(idcp_multi_hub_tests tests/unit/multi_hub_tests.cpp)
    target_link_libraries(idcp_multi_hub_tests PRIVATE idcp_core)
    add_test(NAME idcp_multi_hub_tests COMMAND idcp_multi_hub_tests)
    add_executable(idcp_registry_capacity_tests tests/unit/registry_capacity_tests.cpp)
    target_link_libraries(idcp_registry_capacity_tests PRIVATE idcp_core)
    add_test(NAME idcp_registry_capacity_tests COMMAND idcp_registry_capacity_tests)
    add_executable(idcp_lifecycle_extension_tests tests/unit/lifecycle_extension_tests.cpp)
    target_link_libraries(idcp_lifecycle_extension_tests PRIVATE idcp_core)
    add_test(NAME idcp_lifecycle_extension_tests COMMAND idcp_lifecycle_extension_tests)
    add_executable(idcp_telemetry_tests tests/unit/telemetry_tests.cpp)
    target_link_libraries(idcp_telemetry_tests PRIVATE idcp_core)
    add_test(NAME idcp_telemetry_tests COMMAND idcp_telemetry_tests)
    add_executable(idcp_sleep_tests tests/unit/sleep_tests.cpp)
    target_link_libraries(idcp_sleep_tests PRIVATE idcp_core)
    add_test(NAME idcp_sleep_tests COMMAND idcp_sleep_tests)
    add_executable(idcp_control_tests tests/unit/control_tests.cpp)
    target_link_libraries(idcp_control_tests PRIVATE idcp_core)
    add_test(NAME idcp_control_tests COMMAND idcp_control_tests)
endif()
