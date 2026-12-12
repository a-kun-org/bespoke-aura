# The XR shell. Not a project of its own: the fork's Source/CMakeLists.txt add_subdirectory()s this folder when
# BESPOKE_XR is ON and BESPOKE_EXTRA_SOURCE_DIR points here, so everything below is added to the BespokeSynth target.
# (see external/BespokeSynth/Source/XRSeams.h for what bespoke offers the shell)

# OpenXR headers and loader: Khronos' prefab package (org.khronos.openxr:openxr_loader_for_android, see android/app/build.gradle)
find_package(OpenXR REQUIRED CONFIG)

target_sources(BespokeSynth PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src/CableRenderer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/Egl.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/JniGlue.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/Overlay.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/PanelRenderer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/PointerInput.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/Shell.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/UiLayer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/UiRenderer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/XrApp.cpp
    )

target_link_libraries(BespokeSynth PRIVATE
    OpenXR::headers
    OpenXR::openxr_loader
    EGL
    GLESv3
    log
    )

