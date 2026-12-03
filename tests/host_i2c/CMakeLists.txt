# The ninth host suite: khal_i2c_esp.c for real, over a stand-in for ESP-IDF's
# I2C master driver.
#
# Its own project because the main suite mocks khal_i2c.h for every driver on
# the bus, and one binary cannot hold the mock and the real file. The stand-in
# carries the driver's fault the seam exists for: a transfer nobody
# acknowledged leaves a completion pending, and the next one ends with it.
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

set(COMPONENTS main)

project(kode_host_i2c)
