set(SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/../../..")

file(GLOB CASE_SOURCES "${CMAKE_CURRENT_LIST_DIR}/../cases/test_*.c")
# Sorted: link order is run order (see tests/host/main/CMakeLists.txt).
list(SORT CASE_SOURCES)

file(GLOB khal_includes LIST_DIRECTORIES true "${SDK_DIR}/components/khal/*/include")

idf_component_register(
    SRCS "runner.c"
         "log_stub.c"
         "fake_idf.c"
         ${CASE_SOURCES}
         "${SDK_DIR}/components/khal/i2c/src/khal_i2c_esp.c"
    INCLUDE_DIRS "."
                 # The I2C master driver's, the GPIO driver's and the
                 # controller's headers, cut to what the seam uses: none
                 # builds for the host.
                 "shim"
                 ${khal_includes}
                 "${SDK_DIR}/components/kdefs/include"
                 "${SDK_DIR}/components/klog/include"
                 "${SDK_DIR}/components/kbsp/board/include"
    REQUIRES unity log
    WHOLE_ARCHIVE)

# Sanitizers, only when KODE_SANITIZE is set; see tests/sanitize.cmake.
include(${CMAKE_CURRENT_LIST_DIR}/../../sanitize.cmake)
