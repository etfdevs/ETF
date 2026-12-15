set(PK3_NAME "zetf_client")
set(PK3_PATH "${BASE_DIR_PATH}/${PK3_NAME}.pk3")

message(STATUS "Creating pk3: ${PK3_PATH}")

# Only clean ETF client paks from the build directory. Do not touch unrelated
# content paks that may be staged alongside the build output.
file(GLOB OLD_PK3S "${BASE_DIR_PATH}/zetf_client*.pk3" "${BASE_DIR_PATH}/zetf-*.pk3")
if(OLD_PK3S)
    file(REMOVE ${OLD_PK3S})
endif()

set(PK3_FILES ${CGAME_FILE} ${UI_FILE} ${VERSION_FILE})

# 2. Debugging (Optional but helpful)
foreach(F IN LISTS PK3_FILES)
    message(STATUS "Found file to zip: ${F}")
endforeach()

# Run the actual zip command
# Note: We use the variables passed in via -D from the parent
execute_process(
	WORKING_DIRECTORY ${BASE_DIR_PATH}
    COMMAND ${CMAKE_COMMAND} -E tar "cf" "${PK3_PATH}" --format=zip ${PK3_FILES}
    RESULT_VARIABLE PK3_RESULT
)

if(NOT PK3_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to create pk3 archive")
endif()
