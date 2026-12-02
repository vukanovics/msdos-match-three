find_program(SLIME_PYTHON python3 REQUIRED)
set(SLIME_ART_DIR ${CMAKE_CURRENT_BINARY_DIR}/art)
add_custom_command(
  OUTPUT ${SLIME_ART_DIR}/SLIME.DAT ${SLIME_ART_DIR}/art_ids.h
  COMMAND ${SLIME_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/make_assets.py ${SLIME_ART_DIR}
  DEPENDS make_assets.py
  VERBATIM
)
add_custom_command(
  OUTPUT ${SLIME_ART_DIR}/sound_pcm.h
  COMMAND ${CMAKE_COMMAND} -E make_directory ${SLIME_ART_DIR}
  COMMAND ${SLIME_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/make_sound.py ${SLIME_ART_DIR}/sound_pcm.h
  DEPENDS make_sound.py
  VERBATIM
)
add_custom_target(slime_art DEPENDS ${SLIME_ART_DIR}/SLIME.DAT ${SLIME_ART_DIR}/art_ids.h)
add_executable(slime main.c board.c persist.c sound.c ${SLIME_ART_DIR}/sound_pcm.h)
add_dependencies(slime slime_art)
set_target_properties(slime PROPERTIES SUFFIX ".exe" C_STANDARD 17 C_STANDARD_REQUIRED ON)
target_include_directories(slime PRIVATE ${SLIME_ART_DIR})
target_link_libraries(slime PRIVATE engine)
install(TARGETS slime RUNTIME DESTINATION bin)
install(FILES ${SLIME_ART_DIR}/SLIME.DAT DESTINATION bin)

add_executable(slmdost EXCLUDE_FROM_ALL tests/dos.c)
add_dependencies(slmdost slime_art)
set_target_properties(slmdost PROPERTIES SUFFIX ".exe" C_STANDARD 17 C_STANDARD_REQUIRED ON)
target_include_directories(slmdost PRIVATE ${SLIME_ART_DIR} ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(slmdost PRIVATE engine vga)
