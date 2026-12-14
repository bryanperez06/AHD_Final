# Set the minimum version of CMake that can be used
cmake_minimum_required(VERSION 3.20)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)
set(CMAKE_C_COMPILER_FORCED TRUE)
set(CMAKE_CXX_COMPILER_FORCED TRUE)

# Set target definition variables required by the toolchain file
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/target.cmake)

# Set the toolchain file for cross-compilation
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc-arm-none-eabi.cmake)

# Project definition
project(AHD_Final)

# Enable CMake support for ASM and C/CPP languages
enable_language(C CXX ASM)

set(PROJECT_NAME AHD_Final)

# Create an executable object type
add_executable(${PROJECT_NAME})

# Include additional CMake files for flags, components, and files
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/flags.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/components.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/files.cmake)

# ST drivers copied from STM32CubeL4 (github.com/STMicroelectronics/STM32CubeL4)
set(DRIVERS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/Drivers)

# All HAL modules (stm32l4xx_hal_conf.h enables them all; unused code is
# dropped by --gc-sections). Skip ST's *_template.c files.
file(GLOB HAL_SOURCES ${DRIVERS_DIR}/STM32L4xx_HAL_Driver/Src/*.c)
list(FILTER HAL_SOURCES EXCLUDE REGEX "_template\\.c$")

set(DRIVER_SOURCES
  ${HAL_SOURCES}
  # Board support: LEDs, user button, debug UART, sensor I2C bus.
  ${DRIVERS_DIR}/BSP/B-L4S5I-IOT01/stm32l4s5i_iot01.c
  # LSM6DSL accelerometer
  ${DRIVERS_DIR}/BSP/B-L4S5I-IOT01/stm32l4s5i_iot01_accelero.c
  ${DRIVERS_DIR}/BSP/Components/lsm6dsl/lsm6dsl.c
  # Inventek ISM43362 Wi-Fi module over SPI3 (from ST's WiFi examples)
  ${DRIVERS_DIR}/WiFi/Src/es_wifi.c
  ${DRIVERS_DIR}/WiFi/Src/es_wifi_io.c
  ${DRIVERS_DIR}/WiFi/Src/wifi.c
)

# Vendor code is not ours to fix: build it without our -Wall/-Wextra noise.
set_source_files_properties(${DRIVER_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")

# Add sources to executable/library
target_sources(${PROJECT_NAME} PRIVATE
  # User defined sources
  ${CMAKE_CURRENT_SOURCE_DIR}/Src/system_stm32l4xx.c
  ${CMAKE_CURRENT_SOURCE_DIR}/Src/stm32l4xx_it.c
  ${CMAKE_CURRENT_SOURCE_DIR}/Src/vibration.c
  ${CMAKE_CURRENT_SOURCE_DIR}/Src/laundry.c
  ${CMAKE_CURRENT_SOURCE_DIR}/Src/ui.c
  ${CMAKE_CURRENT_SOURCE_DIR}/Src/wifi_app.c
  ${DRIVER_SOURCES}
)

# Add include directories
target_include_directories(${PROJECT_NAME} PRIVATE
  # User defined include directories
  ${DRIVERS_DIR}/CMSIS/Include
  ${DRIVERS_DIR}/CMSIS/Device/ST/STM32L4xx/Include
  ${DRIVERS_DIR}/STM32L4xx_HAL_Driver/Inc
  ${DRIVERS_DIR}/BSP/B-L4S5I-IOT01
  ${DRIVERS_DIR}/BSP/Components/Common
  ${DRIVERS_DIR}/WiFi/Inc
)

# Compiler options
target_compile_options(${PROJECT_NAME} PRIVATE
  # User defined compiler options
)

# Add additional defined symbols
target_compile_definitions(${PROJECT_NAME} PRIVATE
  # Add additional defined symbols here
  STM32L4S5xx
  USE_HAL_DRIVER
)

# Bench-test builds only: shorten the 5-minute "still" wait, e.g.
#   cube cmake --preset Debug -DLAUNDRY_TEST_FREE_SEC=30
# Clear it again with -DLAUNDRY_TEST_FREE_SEC= before a real wash.
if(LAUNDRY_TEST_FREE_SEC)
  message(WARNING "Test build: cycle ends after ${LAUNDRY_TEST_FREE_SEC} s still, not 300 s")
  target_compile_definitions(${PROJECT_NAME} PRIVATE LAUNDRY_FREE_CONFIRM_SEC=${LAUNDRY_TEST_FREE_SEC}u)
endif()

# Linker options
target_link_options(${PROJECT_NAME} PRIVATE 
  # User defined linker options
)

# Add additional linker search directories
target_link_directories(${PROJECT_NAME} PRIVATE
  # Add additional linker search directories here
)

# Add additional linker libraries
target_link_libraries(${PROJECT_NAME} PRIVATE
  # Add additional linker libraries here
  # libm again after the objects: flags.cmake puts -lm before them, so
  # sqrtf() and friends would otherwise be unresolved.
  m
)
