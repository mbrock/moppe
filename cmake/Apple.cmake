function(moppe_configure_apple_target target)
  target_compile_options(${target} PRIVATE
    $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  set_target_properties(${target} PROPERTIES
    XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC "YES")
  target_link_libraries(${target} PRIVATE
    "-framework Foundation"
    "-framework CoreGraphics"
    "-framework AVFoundation"
    "-framework GameController")
endfunction()

if(APPLE AND NOT MOPPE_MOBILE_APPLE)
  add_library(moppe-apple-test OBJECT EXCLUDE_FROM_ALL
    moppe/platform/apple/apple_common.mm)
  moppe_configure_code_target(moppe-apple-test)
  moppe_configure_apple_target(moppe-apple-test)
  target_compile_definitions(moppe-apple-test PRIVATE
    MOPPE_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
endif()

if(APPLE AND MOPPE_IOS)
  set(MOPPE_IOS_ASSETS
    ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/ios/Assets.xcassets)
  set_source_files_properties(${MOPPE_IOS_ASSETS} PROPERTIES
    MACOSX_PACKAGE_LOCATION Resources)

  add_executable(moppe-ios MACOSX_BUNDLE
    moppe/game/main.cc
    ${MOPPE_APPLE_COMMON_SOURCES}
    moppe/platform/ios/main_ios.mm
    ${MOPPE_IOS_ASSETS}
  )
  target_link_libraries(moppe-ios PRIVATE moppe-game)
  target_compile_definitions(moppe-ios PRIVATE MOPPE_PHONE_WORLD)
  moppe_configure_apple_target(moppe-ios)
  moppe_add_nhal_renderer(moppe-ios msl metal
    moppe/renderer/world_shaders_metal.cc)
  set_source_files_properties(moppe/platform/ios/main_ios.mm
    TARGET_DIRECTORY moppe-ios PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  target_link_libraries(moppe-ios PRIVATE
    "-framework Metal" "-weak_framework MetalFX" "-framework QuartzCore"
    "-framework MetalKit")
  target_link_libraries(moppe-ios PRIVATE "-framework UIKit")
  set_target_properties(moppe-ios PROPERTIES
    OUTPUT_NAME "Moppe"
    XCODE_GENERATE_SCHEME TRUE
    MACOSX_BUNDLE_INFO_PLIST
      ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/ios/Info.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME "Moppe"
    MACOSX_BUNDLE_GUI_IDENTIFIER "se.brockman.moppe"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${MOPPE_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${MOPPE_BUILD_NUMBER}"
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
    XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "${MOPPE_BUILD_NUMBER}"
    XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
    XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS "YES"
    XCODE_ATTRIBUTE_INSTALL_PATH "$(LOCAL_APPS_DIR)"
    XCODE_ATTRIBUTE_MARKETING_VERSION "${MOPPE_VERSION}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "se.brockman.moppe"
    XCODE_ATTRIBUTE_SKIP_INSTALL "NO"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2")
  # An archive stages the app outside the normal build products folder.
  # Expand Xcode's variables in the build phase, keeping spaces in paths.
  set(ios_bundle $<TARGET_BUNDLE_CONTENT_DIR:moppe-ios>)
  if(CMAKE_GENERATOR STREQUAL "Xcode")
    set(ios_bundle "\"\${TARGET_BUILD_DIR}/\${CONTENTS_FOLDER_PATH}\"")
  endif()
  add_custom_command(TARGET moppe-ios POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/textures
      ${ios_bundle}/textures
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/data
      ${ios_bundle}/data
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/fonts
      ${ios_bundle}/fonts
    COMMENT "Bundling assets into Moppe.app (iOS)")
  if(MOPPE_IOS_BAKED_WORLD)
    if(NOT EXISTS "${MOPPE_IOS_BAKED_WORLD}/topology.bin")
      message(FATAL_ERROR "MOPPE_IOS_BAKED_WORLD needs a finished world")
    endif()
    target_compile_definitions(moppe-ios PRIVATE
      MOPPE_BUNDLED_WORLD_CACHE="world/default")
    add_custom_command(TARGET moppe-ios POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${MOPPE_IOS_BAKED_WORLD}"
        ${ios_bundle}/world/default
      COMMENT "Bundling the finished iOS world")
  endif()
endif()

if(APPLE AND MOPPE_TVOS)
  add_executable(moppe-tvos MACOSX_BUNDLE
    moppe/game/main.cc
    ${MOPPE_APPLE_COMMON_SOURCES}
    moppe/platform/tvos/main_tvos.mm
  )
  target_link_libraries(moppe-tvos PRIVATE moppe-game)
  moppe_configure_apple_target(moppe-tvos)
  moppe_add_nhal_renderer(moppe-tvos msl metal
    moppe/renderer/world_shaders_metal.cc)
  set_source_files_properties(moppe/platform/tvos/main_tvos.mm
    TARGET_DIRECTORY moppe-tvos PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
  target_link_libraries(moppe-tvos PRIVATE
    "-framework Metal" "-weak_framework MetalFX" "-framework QuartzCore"
    "-framework MetalKit")
  target_compile_definitions(moppe-tvos PRIVATE
    MOPPE_DEFAULT_APPLE_TV_GRAPHICS)
  if(MOPPE_TVOS_BAKED_WORLD)
    if(NOT IS_DIRECTORY "${MOPPE_TVOS_BAKED_WORLD}")
      message(FATAL_ERROR
        "MOPPE_TVOS_BAKED_WORLD is not a directory: "
        "${MOPPE_TVOS_BAKED_WORLD}")
    endif()
    target_compile_definitions(moppe-tvos PRIVATE
      MOPPE_BUNDLED_WORLD_CACHE="world/apple-tv-default")
  endif()
  target_link_libraries(moppe-tvos PRIVATE "-framework UIKit")
  set_target_properties(moppe-tvos PROPERTIES
    OUTPUT_NAME "Moppe"
    XCODE_GENERATE_SCHEME TRUE
    MACOSX_BUNDLE_INFO_PLIST
      ${CMAKE_CURRENT_SOURCE_DIR}/moppe/platform/tvos/Info.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME "Moppe"
    MACOSX_BUNDLE_GUI_IDENTIFIER "se.brockman.moppe.tvos"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${MOPPE_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${MOPPE_BUILD_NUMBER}"
    XCODE_ATTRIBUTE_CURRENT_PROJECT_VERSION "${MOPPE_BUILD_NUMBER}"
    XCODE_ATTRIBUTE_DEBUG_INFORMATION_FORMAT "dwarf-with-dsym"
    XCODE_ATTRIBUTE_GCC_GENERATE_DEBUGGING_SYMBOLS "YES"
    XCODE_ATTRIBUTE_INSTALL_PATH "$(LOCAL_APPS_DIR)"
    XCODE_ATTRIBUTE_MARKETING_VERSION "${MOPPE_VERSION}"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "se.brockman.moppe.tvos"
    XCODE_ATTRIBUTE_SKIP_INSTALL "NO"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "3")
  add_custom_command(TARGET moppe-tvos POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/textures
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/textures
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/data
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/data
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      ${CMAKE_CURRENT_SOURCE_DIR}/fonts
      $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/fonts
    COMMENT "Bundling assets into Moppe.app (tvOS)")
  if(MOPPE_TVOS_BAKED_WORLD)
    add_custom_command(TARGET moppe-tvos POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E remove_directory
        $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/terrain
      COMMAND ${CMAKE_COMMAND} -E make_directory
        $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/world/apple-tv-default
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${MOPPE_TVOS_BAKED_WORLD}
        $<TARGET_BUNDLE_CONTENT_DIR:moppe-tvos>/world/apple-tv-default
      COMMENT "Bundling host-baked Apple TV world")
  endif()
endif()

if(APPLE AND NOT MOPPE_MOBILE_APPLE)
  # The core probe from the command line (moppe/game/core_probe.hh): the
  # headless world generation and simulation measurement moppe-core-xbox
  # makes on the console, for comparison.
  add_executable(moppe-core-probe EXCLUDE_FROM_ALL
    moppe/game/core_probe.cc
    moppe/platform/mac/core_probe_mac.cc)
  target_link_libraries(moppe-core-probe PRIVATE moppe-game moppe-apple-test)
  moppe_configure_apple_target(moppe-core-probe)
endif()
