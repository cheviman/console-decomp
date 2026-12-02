# Name:        test.cmake
# Description: builds the checks of the Neo Geo Pocket Color's runtime that need nothing but the runtime (no MAME,
#              no dump, no assets), as tests of CTest: test_data_assets (the loader of a game's assets, on folders it
#              writes), test_tables (the tables the C reads by name), test_game (what never comes back to the C),
#              test_insert (a cartridge with no dump), test_copies (--copied-code) and test_ram (the decompiled C's addresses), the last and test_tables with
#              the guard when NGP_RAM_GUARD is on
# Version:     0.1.0
# Created:     29-11-2026
# Modified:    29-11-2026
# Author:      Sebastian Toyos
#
# A game's CMakeLists.txt includes it after runtime.cmake, with enable_testing() before. The checks against MAME's
# code are reference.cmake's.

add_executable(test_data_assets ${CMAKE_CURRENT_LIST_DIR}/test_data_assets.c)
target_link_libraries(test_data_assets PRIVATE ngp_game)
add_executable(test_tables ${CMAKE_CURRENT_LIST_DIR}/test_tables.c)
target_link_libraries(test_tables PRIVATE ngp_game)
add_executable(test_game ${CMAKE_CURRENT_LIST_DIR}/test_game.c)
target_link_libraries(test_game PRIVATE ngp_game)
add_executable(test_insert ${CMAKE_CURRENT_LIST_DIR}/test_insert.c)
target_link_libraries(test_insert PRIVATE ngp_runtime)
add_executable(test_bios ${CMAKE_CURRENT_LIST_DIR}/test_bios.c)
target_link_libraries(test_bios PRIVATE ngp_runtime)
add_executable(test_copies ${CMAKE_CURRENT_LIST_DIR}/test_copies.c)
target_link_libraries(test_copies PRIVATE ngp_runtime)
add_executable(test_ram ${CMAKE_CURRENT_LIST_DIR}/test_ram.c)
target_link_libraries(test_ram PRIVATE ngp_runtime)

# (one load a run: the folders it refuses are runs of their own)
set(NGP_TEST_FOLDER ${CMAKE_BINARY_DIR}/test_data_assets)
add_test(NAME ngp_data_assets COMMAND test_data_assets ${NGP_TEST_FOLDER})
add_test(NAME ngp_data_assets_overlap COMMAND test_data_assets ${NGP_TEST_FOLDER} overlap)
add_test(NAME ngp_data_assets_nosection COMMAND test_data_assets ${NGP_TEST_FOLDER} nosection)
add_test(NAME ngp_data_assets_refused COMMAND test_data_assets ${NGP_TEST_FOLDER} refused)
set(NGP_TABLES_FOLDER ${CMAKE_BINARY_DIR}/test_tables)
add_test(NAME ngp_tables COMMAND test_tables ${NGP_TABLES_FOLDER})
add_test(NAME ngp_game COMMAND test_game)
# (a host that comes back: the process must end at the call)
foreach(case IN ITEMS jump unreachable nothing power power-nothing)
	add_test(NAME ngp_game_${case} COMMAND test_game ${case})
	set_tests_properties(ngp_game_${case} PROPERTIES
		PASS_REGULAR_EXPRESSION "and the host did not end the run" FAIL_REGULAR_EXPRESSION "FAILED")
endforeach()
add_test(NAME ngp_insert COMMAND test_insert)
add_test(NAME ngp_bios COMMAND test_bios)
add_test(NAME ngp_copies COMMAND test_copies)
add_test(NAME ngp_ram COMMAND test_ram)
if(NGP_RAM_GUARD)
	# (each must stop at the access: what it prints says where, 'went on' is the failure)
	foreach(case IN ITEMS "below 003FFF" "above 007000" "null 000040" "top FFFFFF" "long 00(7000|6FFE)" "record 007030"
			"index 00AF00" "write 008000")
		separate_arguments(case UNIX_COMMAND ${case})
		list(GET case 0 name)
		list(GET case 1 address)
		add_test(NAME ngp_ram_guard_${name} COMMAND test_ram ${name})
		set_tests_properties(ngp_ram_guard_${name} PROPERTIES
			PASS_REGULAR_EXPRESSION "${address}, outside the work RAM.*200100" FAIL_REGULAR_EXPRESSION "FAILED")
	endforeach()
	# (the same for the tables. An access across the end may be given by its start or by its first byte outside. Each
	# writes the same folder first, so one at a time)
	foreach(case IN ITEMS "past 8" "across (6|8)" "far 65532" "next 3" "before -4096" "write 0")
		separate_arguments(case UNIX_COMMAND ${case})
		list(GET case 0 name)
		list(GET case 1 byte)
		set(table Short)
		if(name STREQUAL next)
			set(table Last)
		endif()
		add_test(NAME ngp_tables_guard_${name} COMMAND test_tables ${NGP_TABLES_FOLDER} ${name})
		set_tests_properties(ngp_tables_guard_${name} PROPERTIES RUN_SERIAL TRUE
			PASS_REGULAR_EXPRESSION "byte ${byte} of the table ${table} .*200100" FAIL_REGULAR_EXPRESSION "FAILED")
	endforeach()
endif()

# The reads over the bus that find nothing, and the ones that end the run
add_executable(test_no_data ${CMAKE_CURRENT_LIST_DIR}/test_no_data.c)
target_link_libraries(test_no_data PRIVATE ngp_runtime)
add_test(NAME ngp_no_data COMMAND test_no_data)

# The Z80 driver's code in a check's hashes (--z80-code)
add_executable(test_z80_code ${CMAKE_CURRENT_LIST_DIR}/test_z80_code.c)
target_link_libraries(test_z80_code PRIVATE ngp_runtime)
add_test(NAME ngp_z80_code COMMAND test_z80_code ${CMAKE_BINARY_DIR}/test_z80_code.txt)

# The decompiled Z80 program's jump to code it does not have (two runs have a host that does not end the run: the
# process must end at the jump)
add_executable(test_sound ${CMAKE_CURRENT_LIST_DIR}/test_sound.c)
target_link_libraries(test_sound PRIVATE ngp_game)
add_test(NAME ngp_sound COMMAND test_sound)
foreach(case IN ITEMS back nothing)
	add_test(NAME ngp_sound_${case} COMMAND test_sound ${case})
	set_tests_properties(ngp_sound_${case} PROPERTIES
		PASS_REGULAR_EXPRESSION "to 0EEE, and the host did not end the run" FAIL_REGULAR_EXPRESSION "FAILED")
endforeach()
