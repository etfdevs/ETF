set(ETF_PMOVE_TEST_SOURCES
	"pmove_weapon_tests.c"
	"pmove_test_stubs.c"
	"../code/api/et/q_shared.c"
	"../code/api/shared/q_bit.c"
	"../code/api/shared/q_color.c"
	"../code/api/shared/q_endian.c"
	"../code/api/shared/q_math.c"
	"../code/api/shared/q_path.c"
	"../code/api/shared/q_rand.c"
	"../code/api/shared/q_string.c"
	"../code/game/bg_pmove.c"
	"../code/game/bg_slidemove.c"
	"../code/game/bg_q3f_playerclass.c"
	"../code/game/bg_q3f_util.c"
	"../code/game/bg_q3f_weapon.c"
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
