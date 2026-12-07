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

set(FONT_FILES
  "${CMAKE_CURRENT_SOURCE_DIR}/fonts/LiberationSerif-Regular.ttf"
  "${CMAKE_CURRENT_SOURCE_DIR}/fonts/LiberationSerif-Bold.ttf"
  "${CMAKE_CURRENT_SOURCE_DIR}/fonts/LiberationSerif-Italic.ttf"
  "${CMAKE_CURRENT_SOURCE_DIR}/fonts/LiberationSerif-BoldItalic.ttf")
set(FONT_STYLES regular bold italic boldItalic)
set(FONTS_CPP "${CMAKE_CURRENT_BINARY_DIR}/appfonts.cpp")
set(FONTS_H   "${CMAKE_CURRENT_BINARY_DIR}/appfonts.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${FONT_FILES})
file(WRITE "${FONTS_H}"
  "#pragma once\n#include <cstddef>\n#include <cstdint>\n\n"
  "namespace AppFonts {\n"
  "  struct Face { const uint8_t* data; size_t len; };\n"
  "  struct Family { Face regular, bold, italic, boldItalic; };\n"
  "  const Family& liberationSerif();\n"
  "}\n")
file(WRITE "${FONTS_CPP}" "#include \"appfonts.h\"\n\nnamespace {\n")
foreach(index RANGE 0 3)
  list(GET FONT_FILES ${index} FONT_FILE)
  list(GET FONT_STYLES ${index} style)
  file(READ "${FONT_FILE}" FONT_HEX HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," FONT_HEX "${FONT_HEX}")
  file(APPEND "${FONTS_CPP}" "static const uint8_t font_${style}[] = {${FONT_HEX}};\n")
endforeach()
file(APPEND "${FONTS_CPP}"
  "static const AppFonts::Family family = {\n"
  "  {font_regular,sizeof(font_regular)}, {font_bold,sizeof(font_bold)},\n"
  "  {font_italic,sizeof(font_italic)}, {font_boldItalic,sizeof(font_boldItalic)}\n"
  "};\n}\n"
  "const AppFonts::Family& AppFonts::liberationSerif() { return family; }\n")
add_library(AppFonts STATIC "${FONTS_CPP}" "${FONTS_H}")
target_include_directories(AppFonts PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
