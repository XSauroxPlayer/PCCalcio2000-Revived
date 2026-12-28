cmake_minimum_required(VERSION 3.24)
project(pcc2000_wrapper C)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32-bit: configure with -A Win32")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/out)

# The port's Utils.dll, next to managcal.exe: the game's own (UtilsDM.dll) forwarded, our DirectDraw 7 / Direct3D 7 on
# Direct3D 9Ex, the window, the virtual CD, the test runs.
add_library(Utils SHARED src/main.c src/game.c src/files.c src/overlay.c src/match.c src/test.c src/dd7_ddraw.c
            src/dd7_device.c src/gpu9.c src/log.c src/Utils.def)
target_compile_definitions(Utils PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(Utils PRIVATE /W3 /utf-8)
target_link_libraries(Utils PRIVATE d3d9 dxguid ole32 user32 gdi32 shlwapi advapi32)

# ddraw.dll, imported by the engine's video plug-ins: forwards to Utils.dll.
add_library(ddraw SHARED src/ddraw.c)
target_compile_options(ddraw PRIVATE /GS- /Zl)
target_link_options(ddraw PRIVATE /NOENTRY /NODEFAULTLIB)

# PCC2000.exe: the choice of the edition, and the passage between the manager and the data bank. Its icon is the game's,
# if the PLUS disc has been unpacked (tools/build.py).
set(LAUNCHER ${CMAKE_CURRENT_SOURCE_DIR}/../launcher)
add_executable(PCC2000 WIN32 ${LAUNCHER}/launcher.c ${LAUNCHER}/launcher.rc)
target_compile_definitions(PCC2000 PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(PCC2000 PRIVATE /W3 /utf-8)
target_link_options(PCC2000 PRIVATE /MANIFEST:NO)
target_link_libraries(PCC2000 PRIVATE user32 gdi32 shell32 comctl32)
set(ICON ${CMAKE_CURRENT_SOURCE_DIR}/../orig/iso_plus/PCX2000.ico)
if(EXISTS ${ICON})
  configure_file(${ICON} ${CMAKE_BINARY_DIR}/launcher.ico COPYONLY)
  file(WRITE ${CMAKE_BINARY_DIR}/launcher_icon.rc "1 ICON \"launcher.ico\"\n")
  target_sources(PCC2000 PRIVATE ${CMAKE_BINARY_DIR}/launcher_icon.rc)
endif()
