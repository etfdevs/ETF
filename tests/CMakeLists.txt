set(ETF_TEST_SHARED_SOURCES
	"../code/api/et/q_shared.c"
	"../code/api/shared/q_bit.c"
	"../code/api/shared/q_color.c"
	"../code/api/shared/q_endian.c"
	"../code/api/shared/q_math.c"
	"../code/api/shared/q_path.c"
	"../code/api/shared/q_rand.c"
	"../code/api/shared/q_string.c"
)

set(ETF_PMOVE_TEST_SOURCES
	"pmove_weapon_tests.c"
	"pmove_test_stubs.c"
	${ETF_TEST_SHARED_SOURCES}
	"../code/game/bg_pmove.c"
	"../code/game/bg_slidemove.c"
	"../code/game/bg_q3f_playerclass.c"
	"../code/game/bg_q3f_util.c"
	"../code/game/bg_q3f_weapon.c"
)

set(ETF_PANEL_TIMER_TEST_SOURCES
	"panel_timer_tests.c"
	"pmove_test_stubs.c"
	${ETF_TEST_SHARED_SOURCES}
	"../code/game/bg_q3f_util.c"
)

function(etf_add_pmove_test target cgame_mode)
	add_executable(${target} ${ETF_PMOVE_TEST_SOURCES})

	target_include_directories(${target} PRIVATE
		"../code/api/et"
		"../code/api/shared"
		"../code/game"
		"../code/include"
	)

	if(cgame_mode)
		target_compile_definitions(${target} PRIVATE CGAME)
	endif()

	target_link_libraries(${target} PRIVATE cxx_compiler_opts)
endfunction()

# Server-side pmove behaviour.
etf_add_pmove_test(etf_pmove_tests FALSE)
add_test(NAME pmove_weapon COMMAND etf_pmove_tests)

# Client-prediction build; the taunt prediction test covers PMRF_SKIP_TAUNT.
etf_add_pmove_test(etf_pmove_predict_tests TRUE)
add_test(NAME pmove_weapon_predict COMMAND etf_pmove_predict_tests)

# Countdown math/formatting for panel_timer type 8 (no map required).
add_executable(etf_panel_timer_tests ${ETF_PANEL_TIMER_TEST_SOURCES})
target_include_directories(etf_panel_timer_tests PRIVATE
	"../code/api/et"
	"../code/api/shared"
	"../code/game"
	"../code/include"
)
target_link_libraries(etf_panel_timer_tests PRIVATE cxx_compiler_opts)
add_test(NAME panel_timer_countdown COMMAND etf_panel_timer_tests)
