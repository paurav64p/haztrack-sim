cmake_minimum_required(VERSION 3.20)
project(haztrack_sim C ASM)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# app/ is portable C with zero vendor headers. If you ever need an #ifdef in
# here, the HAL boundary is in the wrong place.
add_library(app STATIC app/app.c app/level.c app/theft.c app/telemetry.c)
target_include_directories(app PUBLIC app hal)
target_compile_options(app PRIVATE -Wall -Wextra -Werror)

if(TARGET_STM32)
    set(MCU_FLAGS -mcpu=cortex-m4 -mthumb -mfloat-abi=soft)
    target_compile_options(app PUBLIC ${MCU_FLAGS})

    add_executable(ht100.elf port/stm32/main.c port/stm32/hal_stm32.c port/stm32/startup.c)
    target_link_libraries(ht100.elf app)
    target_compile_options(ht100.elf PRIVATE ${MCU_FLAGS} -Wall -Wextra -Werror -Os -ffunction-sections -fdata-sections)
    target_link_options(ht100.elf PRIVATE
        ${MCU_FLAGS}
        -T${CMAKE_SOURCE_DIR}/port/stm32/stm32l432.ld
        -nostartfiles
        --specs=nosys.specs
        -Wl,--gc-sections
        -Wl,-Map=ht100.map)
else()
    add_executable(ht100_sim port/sim/main.c port/sim/hal_sim.c)
    target_link_libraries(ht100_sim app)
    target_compile_options(ht100_sim PRIVATE -Wall -Wextra -Werror -g -O0)

    enable_testing()
    add_test(NAME smoke_boot COMMAND ht100_sim 8)
endif()
