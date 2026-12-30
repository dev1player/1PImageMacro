cmake_minimum_required(VERSION 3.21)

# vcpkg 툴체인 자동 감지 (환경 변수 우선 -> Visual Studio 내장 경로 자동 탐색)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{VCPKG_INSTALLATION_ROOT} AND EXISTS "$ENV{VCPKG_INSTALLATION_ROOT}/scripts/buildsystems/vcpkg.cmake")
        set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_INSTALLATION_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH "Vcpkg toolchain file")
    elseif(DEFINED ENV{VCPKG_ROOT} AND EXISTS "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")
        set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE FILEPATH "Vcpkg toolchain file")
    else()
        # 로컬 Visual Studio 내장 vcpkg 경로 자동 탐색
        file(GLOB _vs_vcpkg "C:/Program Files/Microsoft Visual Studio/*/*/VC/vcpkg/scripts/buildsystems/vcpkg.cmake")
        if(_vs_vcpkg)
            list(GET _vs_vcpkg 0 _first_vcpkg)
            set(CMAKE_TOOLCHAIN_FILE "${_first_vcpkg}" CACHE FILEPATH "Vcpkg toolchain file")
        endif()
    endif()
endif()

# Qt 경로 자동 감지 (환경 변수 우선 -> C:/Qt 최신 버전 자동 탐색)
if(NOT DEFINED CMAKE_PREFIX_PATH)
    if(DEFINED ENV{QT_ROOT_DIR} AND EXISTS "$ENV{QT_ROOT_DIR}")
        set(CMAKE_PREFIX_PATH "$ENV{QT_ROOT_DIR}" CACHE PATH "Qt prefix path")
    else()
        file(GLOB _local_qt "C:/Qt/6.*/msvc*")
        if(_local_qt)
            list(SORT _local_qt ORDER DESCENDING)
            list(GET _local_qt 0 _first_qt)
            set(CMAKE_PREFIX_PATH "${_first_qt}" CACHE PATH "Qt prefix path")
        endif()
    endif()
endif()

project(ImageMacroQt VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)   # src/MainWindow.ui -> ui_MainWindow.h 자동 생성

if(MSVC)
    # 소스 파일(UTF-8, 한글 포함)을 UTF-8 로 해석
    add_compile_options(/utf-8 /Zc:__cplusplus /permissive-)
endif()

# CMake가 한국어 /showIncludes 출력을 잘못 변환하면 Ninja가 헤더 변경을 놓친다.
# 실제 컴파일러의 접두사를 인코딩 변환 없이 읽어 사용한다.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_GENERATOR MATCHES "Ninja")
    set(_probe_dir "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles")
    file(WRITE "${_probe_dir}/include_probe.h" "")
    file(WRITE "${_probe_dir}/include_probe.cpp" "#include \"include_probe.h\"\n")
    execute_process(
        COMMAND "${CMAKE_CXX_COMPILER}" /nologo /Zs /showIncludes /utf-8 include_probe.cpp
        WORKING_DIRECTORY "${_probe_dir}"
        OUTPUT_VARIABLE _includes ENCODING NONE)
    string(REGEX MATCH "([^\r\n]+: )([A-Za-z]:[/\\\\][^\r\n]*include_probe[.]h)" _match "${_includes}")
    if(_match)
        set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_1}")
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)

add_executable(ImageMacro WIN32
    src/main.cpp
    src/Models.cpp
    src/ImageIO.cpp
    src/AdbBackend.cpp
    src/Engine.cpp
    src/MacroRecorder.cpp
    src/RecognitionOverlay.cpp
    src/Theme.cpp
    src/ActionListWidget.cpp
    src/MacroTreeWidget.cpp
    src/Dialogs.cpp
    src/SettingsDialog.cpp
    src/MainWindow.cpp
    src/MainWindow.ui
    resources.qrc
)
if(WIN32)
    target_link_libraries(ImageMacro PRIVATE gdi32 user32)
    target_sources(ImageMacro PRIVATE 
        resources/app_icon.rc
    )
endif()
set_target_properties(ImageMacro PROPERTIES OUTPUT_NAME "1PImageMacro")

target_include_directories(ImageMacro PRIVATE src ${OpenCV_INCLUDE_DIRS})
target_link_libraries(ImageMacro PRIVATE Qt6::Widgets Qt6::Network ${OpenCV_LIBS})

# 빌드 후 Qt 파일과 MSVC 런타임 DLL을 exe 옆에 복사해 단독 배포 가능하게 합니다.
if(WIN32)
    get_target_property(_qmake_exe Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_exe}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_bin_dir}")
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET ImageMacro POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations --no-system-d3d-compiler --no-opengl-sw --no-compiler-runtime
                    $<$<CONFIG:Release>:--release> $<TARGET_FILE:ImageMacro>
            COMMENT "windeployqt: Qt 런타임 배포 파일 복사")
    endif()

    if(MSVC)
        get_filename_component(_msvc_toolset_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        get_filename_component(_msvc_toolset_dir "${_msvc_toolset_dir}/../../.." ABSOLUTE)
        get_filename_component(_msvc_toolset_version "${_msvc_toolset_dir}" NAME)
        get_filename_component(_vc_install_dir "${_msvc_toolset_dir}/../../.." ABSOLUTE)
        file(GLOB _msvc_crt_dlls
            "${_vc_install_dir}/Redist/MSVC/${_msvc_toolset_version}/x64/Microsoft.VC*.CRT/*.dll")
        if(NOT _msvc_crt_dlls)
            message(FATAL_ERROR "MSVC x64 CRT DLLs were not found for toolset ${_msvc_toolset_version}")
        endif()
        add_custom_command(TARGET ImageMacro POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_msvc_crt_dlls} "$<TARGET_FILE_DIR:ImageMacro>"
            COMMENT "Copying MSVC runtime DLLs next to the executable")
    endif()

    set(_bundled_adb_dir "${CMAKE_CURRENT_SOURCE_DIR}/tools/adb")
    if(NOT EXISTS "${_bundled_adb_dir}/adb.exe")
        message(FATAL_ERROR "Bundled ADB not found: ${_bundled_adb_dir}/adb.exe")
    endif()
    file(GLOB _bundled_adb_files CONFIGURE_DEPENDS "${_bundled_adb_dir}/*")
    add_custom_command(TARGET ImageMacro POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:ImageMacro>/tools/adb"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${_bundled_adb_files} "$<TARGET_FILE_DIR:ImageMacro>/tools/adb"
        COMMENT "Copying bundled ADB and its support files")

    set(_license_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES")
    set(_opencv_copyright "${OpenCV_DIR}/copyright")
    foreach(_license_file LGPL-3.0.txt GPL-3.0.txt)
        if(NOT EXISTS "${_license_source_dir}/${_license_file}")
            message(FATAL_ERROR "Required third-party license file not found: ${_license_source_dir}/${_license_file}")
        endif()
    endforeach()
    if(NOT EXISTS "${_opencv_copyright}")
        message(FATAL_ERROR "OpenCV copyright notice not found: ${_opencv_copyright}")
    endif()
    add_custom_command(TARGET ImageMacro POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:ImageMacro>/LICENSES"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${_license_source_dir}/LGPL-3.0.txt" "${_license_source_dir}/GPL-3.0.txt"
                "$<TARGET_FILE_DIR:ImageMacro>/LICENSES"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_opencv_copyright}"
                "$<TARGET_FILE_DIR:ImageMacro>/LICENSES/OpenCV-copyright.txt"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
                "$<TARGET_FILE_DIR:ImageMacro>/LICENSE"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
                "$<TARGET_FILE_DIR:ImageMacro>/THIRD_PARTY_NOTICES.md"
        COMMENT "Copying third-party license notices")
endif()
