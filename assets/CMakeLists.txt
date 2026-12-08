# The icons of the touch controls (assets/icons/*.png), embedded in the program: AppIcons::get("jump")
file(GLOB ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/icons/*.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ICONS})

set(ICONS_CPP "${CMAKE_CURRENT_BINARY_DIR}/appicons.cpp")
set(ICONS_H   "${CMAKE_CURRENT_BINARY_DIR}/appicons.h")
file(WRITE ${ICONS_H}
  "#pragma once\n#include <cstddef>\n#include <cstdint>\n#include <string_view>\n\n"
  "namespace AppIcons {\n  struct Icon { const uint8_t* data; size_t len; };\n"
  "  // empty data when there is no such icon\n  Icon get(std::string_view name);\n}\n")
file(WRITE ${ICONS_CPP} "#include \"appicons.h\"\n\n")
set(TABLE "")
foreach(f ${ICONS})
  get_filename_component(N ${f} NAME_WE)
  string(MAKE_C_IDENTIFIER ${N} ID)
  file(READ ${f} HEX HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," HEX "${HEX}")
  file(APPEND ${ICONS_CPP} "static const uint8_t icon_${ID}[] = {${HEX}};\n")
  string(APPEND TABLE "  if(n==\"${N}\") return {icon_${ID},sizeof(icon_${ID})};\n")
endforeach()
file(APPEND ${ICONS_CPP} "\nAppIcons::Icon AppIcons::get(std::string_view n) {\n${TABLE}  return {nullptr,0};\n  }\n")

add_library(AppIcons STATIC ${ICONS_CPP} ${ICONS_H})
target_include_directories(AppIcons PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
