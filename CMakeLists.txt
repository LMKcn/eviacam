cmake_minimum_required(VERSION 3.20)
project(eviacam LANGUAGES C CXX)

# Community Windows build for Enable Viacam 2.1.4.
# Tested with Visual Studio 2022 Build Tools (MSVC 14.44), wxWidgets 3.2.12
# prebuilt DLLs (vc14x_x64_dll) and OpenCV 4.10.0 prebuilt (vc16 x64).

if(NOT WIN32)
  message(FATAL_ERROR "This CMake build is for the Windows build only.")
endif()

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 99)

set(WXWIN "C:/build/wx" CACHE PATH "wxWidgets 3.2 root")
set(CVPATH "C:/build/opencv/opencv/build" CACHE PATH "OpenCV build dir (contains include/ and x64/vc16/)")

set(WXLIB "${WXWIN}/lib/vc14x_x64_dll")
set(CVINC "${CVPATH}/include")
set(CVLIB "${CVPATH}/x64/vc16/lib")

if(NOT EXISTS "${WXWIN}/include/wx/wx.h")
  message(FATAL_ERROR "wxWidgets headers not found under ${WXWIN}")
endif()
if(NOT EXISTS "${CVLIB}/opencv_world4100.lib")
  message(FATAL_ERROR "OpenCV world library not found under ${CVLIB}")
endif()

set(SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(EVIACAM_SOURCES
  src/cautostart.cpp
  src/checkupdates.cpp
  src/checkupdates_manager.cpp
  src/checkupdates_ui.cpp
  src/keyboardcode.cpp
  src/clickwindow.cpp
  src/clickwindowbitmap.cpp
  src/clickwindowcontroller.cpp
  src/clickwindowtext.cpp
  src/cmotioncalibration.cpp
  src/cvisualalert.cpp
  src/dwellclick.cpp
  src/eviacamapp.cpp
  src/gestureclick.cpp
  src/hotkeymanager.cpp
  src/paths.cpp
  src/pointeraction.cpp
  src/viacamcontroller.cpp
  src/visionpipeline.cpp
  src/wabout.cpp
  src/wcameradialog.cpp
  src/wconfiguration.cpp
  src/wconfirmcalibration.cpp
  src/website.cpp
  src/wgetkey.cpp
  src/wmotioncalibrationx.cpp
  src/wmotioncalibrationy.cpp
  src/wviacam.cpp
  src/wwizard.cpp
  src/wwizardmanager.cpp
  wxcamwindow/camwindow.cpp
  wxcamwindow/capturethread.cpp
  wxcamwindow/visiblenormroi.cpp
  wxcamwindow/wxnormroi.cpp
  wxutil/configbase.cpp
  wxutil/configmanager.cpp
  wxutil/mousecontrol.cpp
  wxutil/timeutil.cpp
  wxutil/waittime.cpp
  wxutil/warnbaroverlap.cpp
  wxutil/wxappbar.cpp
  creavision/crvcamera.cpp
  creavision/crvcamera_cv.cpp
  creavision/crvcamera_enum.cpp
  creavision/crvimage.cpp
  creavision/crvnormroi.cpp
  simplelog/simplelog.c
  src/gui.rc
)

add_executable(eviacam WIN32 ${EVIACAM_SOURCES})

target_include_directories(eviacam PRIVATE
  "${SRC_DIR}/src"
  "${SRC_DIR}/creavision"
  "${SRC_DIR}/wxcamwindow"
  "${SRC_DIR}/wxutil"
  "${SRC_DIR}/simplelog"
  "${WXWIN}/include"
  "${WXLIB}/mswu"
  "${CVINC}"
)

target_compile_definitions(eviacam PRIVATE
  WIN32
  _WINDOWS
  NOPCH
  __WXMSW__
  _UNICODE
  UNICODE
  WXUSINGDLL
  _CRT_SECURE_NO_WARNINGS
  _USE_MATH_DEFINES
  NOMINMAX
)

if(MSVC)
  target_compile_options(eviacam PRIVATE /utf-8 /EHsc /bigobj)
  target_link_options(eviacam PRIVATE /MANIFEST:EMBED)
endif()

set(WX_LIBS
  "${WXLIB}/wxmsw32u_core.lib"
  "${WXLIB}/wxmsw32u_adv.lib"
  "${WXLIB}/wxmsw32u_aui.lib"
  "${WXLIB}/wxmsw32u_html.lib"
  "${WXLIB}/wxmsw32u_xrc.lib"
  "${WXLIB}/wxmsw32u_richtext.lib"
  "${WXLIB}/wxbase32u.lib"
  "${WXLIB}/wxbase32u_net.lib"
  "${WXLIB}/wxbase32u_xml.lib"
  "${WXLIB}/wxregexu.lib"
  "${WXLIB}/wxzlib.lib"
  "${WXLIB}/wxpng.lib"
  "${WXLIB}/wxjpeg.lib"
  "${WXLIB}/wxtiff.lib"
  "${WXLIB}/wxexpat.lib"
)

target_link_libraries(eviacam PRIVATE
  ${WX_LIBS}
  "${CVLIB}/opencv_world4100.lib"
  strmiids.lib
  ole32.lib
  oleaut32.lib
  uuid.lib
  comctl32.lib
  rpcrt4.lib
  winmm.lib
  ws2_32.lib
  wsock32.lib
  comdlg32.lib
  shell32.lib
  shlwapi.lib
  gdi32.lib
  user32.lib
  advapi32.lib
  version.lib
  uxtheme.lib
)

# Copy the runtime DLLs next to the executable so that the build directory is
# directly runnable.
add_custom_command(TARGET eviacam POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${WXLIB}/wxbase32u_vc14x_x64.dll"
    "${WXLIB}/wxbase32u_net_vc14x_x64.dll"
    "${WXLIB}/wxbase32u_xml_vc14x_x64.dll"
    "${WXLIB}/wxmsw32u_core_vc14x_x64.dll"
    "${WXLIB}/wxmsw32u_adv_vc14x_x64.dll"
    "${WXLIB}/wxmsw32u_aui_vc14x_x64.dll"
    "${WXLIB}/wxmsw32u_html_vc14x_x64.dll"
    "${WXLIB}/wxmsw32u_xrc_vc14x_x64.dll"
    "${WXLIB}/wxmsw32u_richtext_vc14x_x64.dll"
    "${CVPATH}/x64/vc16/bin/opencv_world4100.dll"
    "${CVPATH}/x64/vc16/bin/opencv_videoio_ffmpeg4100_64.dll"
    "${CVPATH}/x64/vc16/bin/opencv_videoio_msmf4100_64.dll"
    $<TARGET_FILE_DIR:eviacam>
)
