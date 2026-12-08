# Compiles the GLSL shaders to SPIR-V and embeds them in the program (as Tempest's examples do).
set(HEADER "${CMAKE_CURRENT_BINARY_DIR}/sprv/shader.h")
set(CPP    "${CMAKE_CURRENT_BINARY_DIR}/sprv/shader.cpp")

find_program(GLSLANGVALIDATOR glslangValidator "$ENV{VULKAN_SDK}/bin" "/opt/homebrew/bin")
if(NOT GLSLANGVALIDATOR)
  message(FATAL_ERROR "glslangValidator required")
endif()

set(SPRV "")
foreach(SRC mesh.vert mesh.frag sky.vert sky.frag ui.vert ui.frag shadow.frag water.frag fire.vert fire.frag particle.vert particle.frag thumb.vert thumb.frag bink.vert bink.frag)
  set(OUT "${CMAKE_CURRENT_BINARY_DIR}/sprv/${SRC}.sprv")
  add_custom_command(
    OUTPUT  ${OUT}
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${SRC}" "${CMAKE_CURRENT_SOURCE_DIR}/common.glsl"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/sprv/"
    COMMAND ${GLSLANGVALIDATOR} -V "${CMAKE_CURRENT_SOURCE_DIR}/${SRC}" -o ${OUT})
  list(APPEND SPRV ${OUT})
endforeach()

add_custom_command(
  OUTPUT  ${HEADER} ${CPP}
  DEPENDS ${SPRV} "${CMAKE_CURRENT_SOURCE_DIR}/link_shaders.cmake"
  COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_SOURCE_DIR}/link_shaders.cmake"
  WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

add_library(G3Shaders STATIC ${HEADER} ${CPP})
target_include_directories(G3Shaders PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/sprv")
