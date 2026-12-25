cmake_minimum_required(VERSION 3.28.0)

# Two images from one directory: -DROLE=watch runs the shipped Bluetooth code and
# configuration, -DROLE=phone is a test central.
set(REPO ${CMAKE_CURRENT_LIST_DIR}/../..)
if(ROLE STREQUAL "watch")
  list(APPEND EXTRA_CONF_FILE ${REPO}/bluetooth.conf)
elseif(ROLE STREQUAL "phone")
  list(APPEND EXTRA_CONF_FILE ${CMAKE_CURRENT_LIST_DIR}/phone.conf)
else()
  message(FATAL_ERROR "Pass -DROLE=watch or -DROLE=phone")
endif()

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ynotificator_bsim)

add_subdirectory(${ZEPHYR_BASE}/tests/bsim/babblekit babblekit)
target_link_libraries(app PRIVATE babblekit)
zephyr_include_directories(
  ${BSIM_COMPONENTS_PATH}/libUtilv1/src/
  ${BSIM_COMPONENTS_PATH}/libPhyComv1/src/
)

target_include_directories(app PRIVATE ${REPO}/src)
target_compile_definitions(app PRIVATE _POSIX_C_SOURCE=200809L)
target_sources(app PRIVATE src/${ROLE}.c)
if(ROLE STREQUAL "watch")
  target_sources(app PRIVATE
    ${REPO}/src/bluetooth/bluetooth.c
    ${REPO}/src/bluetooth/signal.c
    ${REPO}/src/link/link.c
    ${REPO}/src/notifications/icons.c
    ${REPO}/src/notifications/notifications.c
    ${REPO}/src/protocol/protocol.c
    ${REPO}/src/timekeeping/timekeeping.c
  )
else()
  target_sources(app PRIVATE ${REPO}/src/protocol/protocol.c)
endif()
