# Build alternativo com o Pico SDK oficial (extensao "Raspberry Pi Pico" do VS
# Code ou linha de comando). O build principal e o do PlatformIO (platformio.ini).
#   mkdir build && cd build && cmake .. -DPICO_BOARD=pico_w && make -j
cmake_minimum_required(VERSION 3.13)
set(PICO_BOARD pico_w CACHE STRING "Placa")
include(pico_sdk_import.cmake)
project(pearl_ads131m04 C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

file(GLOB CORE_SRC ${CMAKE_CURRENT_LIST_DIR}/src/core/*.cpp)
file(GLOB HW_SRC ${CMAKE_CURRENT_LIST_DIR}/src/hw/*.cpp)
file(GLOB APP_SRC ${CMAKE_CURRENT_LIST_DIR}/src/app/*.cpp)

add_executable(pearl_ads131m04
    src/main.cpp ${CORE_SRC} ${HW_SRC} ${APP_SRC}
    lib/fatfs/src/ff.c lib/fatfs/src/ffunicode.c)

target_include_directories(pearl_ads131m04 PRIVATE
    include src/core src/hw src/app lib/fatfs/src)

target_compile_definitions(pearl_ads131m04 PRIVATE
    CFG_TUD_CDC_TX_BUFSIZE=1024
    CFG_TUD_CDC_RX_BUFSIZE=256)

set_source_files_properties(lib/fatfs/src/ff.c lib/fatfs/src/ffunicode.c PROPERTIES COMPILE_OPTIONS "-w")
target_compile_options(pearl_ads131m04 PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-missing-field-initializers>)

target_link_libraries(pearl_ads131m04
    pico_stdlib pico_multicore pico_unique_id pico_cyw43_arch_lwip_threadsafe_background
    hardware_spi hardware_i2c hardware_pio hardware_pwm hardware_adc hardware_watchdog hardware_clocks)

pico_enable_stdio_usb(pearl_ads131m04 1)
pico_enable_stdio_uart(pearl_ads131m04 0)
pico_add_extra_outputs(pearl_ads131m04)
