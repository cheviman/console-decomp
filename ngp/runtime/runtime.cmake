# Name:        runtime.cmake
# Description: builds the Neo Geo Pocket Color's runtime: the console's model and what its tools share
#              (ngp_runtime: the board, the TLCS-900/H's operations, the TMP95C061's devices, the K2GE, the T6W28, the DACs' mix, the BIOS's
#              boot, the controls scripts, frame timing), and the reader of the player's cartridge (ngp_cartridge, for the tools
#              that run the original code)
# Version:     0.1.0
# Created:     26-11-2026
# Modified:    28-11-2026
# Author:      Sebastian Toyos
#
# A game's CMakeLists.txt includes it and links ngp_runtime (and, for its reference tools, ngp_cartridge).

set(NGP_RUNTIME ${CMAKE_CURRENT_LIST_DIR})

add_library(ngp_runtime STATIC ${NGP_RUNTIME}/src/script.c ${NGP_RUNTIME}/src/k2ge.c ${NGP_RUNTIME}/src/t6w28.c
	${NGP_RUNTIME}/src/machine.c ${NGP_RUNTIME}/src/ram.c ${NGP_RUNTIME}/src/copies.c ${NGP_RUNTIME}/src/z80_code.c ${NGP_RUNTIME}/src/no_data.c
	${NGP_RUNTIME}/src/tmp95c061.c ${NGP_RUNTIME}/src/mix.c
	${NGP_RUNTIME}/src/bios.c ${NGP_RUNTIME}/src/handover_values.c
	${NGP_RUNTIME}/src/tlcs900.c ${NGP_RUNTIME}/src/frames.c ${NGP_RUNTIME}/src/program.c ${NGP_RUNTIME}/src/console.c)
target_include_directories(ngp_runtime PUBLIC ${NGP_RUNTIME}/include)
# A check's build (ngp/ram.h): an access of the decompiled C outside the work RAM stops the program. It changes the
# board's layout, so everything that links the runtime has it
if(NGP_RAM_GUARD)
	target_compile_definitions(ngp_runtime PUBLIC NGP_RAM_GUARD=1)
endif()

# What a game's decompiled C calls (ngp/game.h): its own library, since the function form's runtime (program.c)
# has functions of the same names
add_library(ngp_game STATIC ${NGP_RUNTIME}/src/game.c ${NGP_RUNTIME}/src/hardware.c ${NGP_RUNTIME}/src/data_assets.c
	${NGP_RUNTIME}/src/sound_cpu.c)
target_link_libraries(ngp_game PUBLIC ngp_runtime)
# A check's build (ngp/hardware.h): a call of the hardware's interface at an address outside its region stops the program
if(NGP_HARDWARE_CHECK)
	target_compile_definitions(ngp_game PRIVATE NGP_HARDWARE_CHECK=1)
endif()

# The reader of the player's cartridge is the Mega Drive's (md/cartridge.h: a ROM file, a .zip holding it or
# a folder, known by its CRC32), which knows nothing of the console it reads for
set(NGP_MD_RUNTIME ${NGP_RUNTIME}/../../megadrive/runtime)
add_library(ngp_cartridge STATIC
	${NGP_MD_RUNTIME}/src/cartridge.c
	${NGP_MD_RUNTIME}/src/inflate.c
)
target_include_directories(ngp_cartridge PUBLIC ${NGP_MD_RUNTIME}/include PRIVATE ${NGP_MD_RUNTIME}/src)
