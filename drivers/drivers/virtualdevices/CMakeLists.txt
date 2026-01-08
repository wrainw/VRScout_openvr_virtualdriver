cmake_minimum_required(VERSION 3.7)
project(virtualdevices)

set(OPENVR_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../..")
set(OPENVR_INCLUDE_DIR "${OPENVR_ROOT_DIR}/headers")
set(UTILS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../utils")

set(SOURCES
    src/device_provider.cpp
    src/virtual_hmd_driver.cpp
    src/virtual_controller_driver.cpp
    src/tracker_device_driver.cpp
    src/ipc_server.cpp
    src/hmd_driver_factory.cpp
)

set(HEADERS
    src/device_provider.h
    src/virtual_hmd_driver.h
    src/virtual_controller_driver.h
    src/tracker_device_driver.h
    src/ipc_server.h
)

# Add the util libraries
add_subdirectory("${UTILS_DIR}/vrmath" "${CMAKE_BINARY_DIR}/utils/vrmath")
add_subdirectory("${UTILS_DIR}/driverlog" "${CMAKE_BINARY_DIR}/utils/driverlog")

add_library(${PROJECT_NAME} SHARED ${SOURCES} ${HEADERS})

# Link against the util libraries
target_link_libraries(${PROJECT_NAME} PRIVATE util_vrmath util_driverlog)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${OPENVR_INCLUDE_DIR}
    ${UTILS_DIR}
)

if(WIN32)
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        _CRT_SECURE_NO_WARNINGS
    )
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

# Copy the driver to the output directory
set(DRIVER_OUTPUT_DIR "${CMAKE_BINARY_DIR}/../../output/drivers/${PROJECT_NAME}")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DRIVER_OUTPUT_DIR}/bin/win64"
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${PROJECT_NAME}> "${DRIVER_OUTPUT_DIR}/bin/win64/driver_${PROJECT_NAME}.dll"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DRIVER_OUTPUT_DIR}/resources"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/driver.vrdrivermanifest" "${DRIVER_OUTPUT_DIR}/driver.vrdrivermanifest"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/resources" "${DRIVER_OUTPUT_DIR}/resources"
)
