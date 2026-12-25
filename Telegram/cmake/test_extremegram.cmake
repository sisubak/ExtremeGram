foreach (name IN ITEMS ignore_commands plugin_files plugin_events)
    set(target_name test_${name})
    add_executable(${target_name} EXCLUDE_FROM_ALL)
    init_non_host_target(${target_name} "(tests)")
    nice_target_sources(${target_name} ${src_loc}
    PRIVATE
        tests/test_named_checks.hpp
        tests/test_${name}.cpp
    )
    target_include_directories(${target_name} PRIVATE ${src_loc})
    target_link_libraries(${target_name} PRIVATE desktop-app::external_qt)
    set_target_properties(${target_name} PROPERTIES
        EXCLUDE_FROM_DEFAULT_BUILD TRUE
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${target_name}
    )
endforeach()
unset(target_name)

# The API tests use a fake host. Never scan the user's plugin directory or
# import third-party plugins as part of a build.
if (NOT CMAKE_CROSSCOMPILING)
    if (NOT Python3_EXECUTABLE)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
    endif()
    foreach (name IN ITEMS command_hints download_eta)
        add_executable(test_${name} EXCLUDE_FROM_ALL Tests/${name}_test.cpp)
        init_non_host_target(test_${name} "(tests)")
        target_include_directories(test_${name} PRIVATE ${src_loc})
        target_link_libraries(test_${name} PRIVATE desktop-app::external_qt)
        if (MSVC)
            target_compile_options(test_${name} PRIVATE /UNDEBUG)
        else()
            target_compile_options(test_${name} PRIVATE -UNDEBUG)
        endif()
    endforeach()
    set(embed_test_command)
    if (TDESKTOP_PLUGINS_PYTHON)
        add_executable(test_python_embed EXCLUDE_FROM_ALL
            Tests/python_embed_test.cpp
            SourceFiles/plugins/components/python_embed.cpp
            SourceFiles/plugins/plugin_pyshims.cpp
        )
        init_non_host_target(test_python_embed "(tests)")
        target_include_directories(test_python_embed PRIVATE ${src_loc})
        target_link_libraries(test_python_embed PRIVATE desktop-app::external_qt Python3::Python)
        set_target_properties(test_python_embed PROPERTIES
            EXCLUDE_FROM_DEFAULT_BUILD TRUE
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_python_embed
        )
        set(embed_test_command COMMAND $<TARGET_FILE:test_python_embed>)
    endif()
    add_custom_target(check_plugin_api
        COMMAND ${Python3_EXECUTABLE} -I -B "${CMAKE_CURRENT_SOURCE_DIR}/Tests/plugin_metadata_test.py"
        COMMAND ${Python3_EXECUTABLE} -I -B "${CMAKE_CURRENT_SOURCE_DIR}/Tests/plugin_runtime_test.py"
        COMMAND ${Python3_EXECUTABLE} -I -B "${CMAKE_CURRENT_SOURCE_DIR}/Tests/plugin_clicker_test.py"
        COMMAND ${Python3_EXECUTABLE} -I -B "${CMAKE_CURRENT_SOURCE_DIR}/Tests/plugin_card_reading_test.py"
        COMMAND $<TARGET_FILE:test_command_hints>
        COMMAND $<TARGET_FILE:test_download_eta>
        COMMAND $<TARGET_FILE:test_plugin_files>
        COMMAND $<TARGET_FILE:test_plugin_events>
        ${embed_test_command}
        VERBATIM
    )
    unset(embed_test_command)
    set_target_properties(check_plugin_api PROPERTIES EXCLUDE_FROM_DEFAULT_BUILD TRUE)
endif()

if (NOT CMAKE_CROSSCOMPILING AND (DESKTOP_APP_USE_PACKAGED OR
    (TARGET Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin AND
     TARGET Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin_init)))
    set(plugin_checks)
    foreach (component IN ITEMS chess clicker corner_pet cubes dancing_frog edit_mode local_name plugin_alert type_flow wpm_test)
        set(target_name test_${component})
        set(test_name ${component})
        if (component STREQUAL "type_flow")
            set(test_name frost_flow)
        endif()
        add_executable(${target_name} EXCLUDE_FROM_ALL
            Tests/${test_name}_test.cpp
            SourceFiles/plugins/components/${component}.cpp
        )
        init_non_host_target(${target_name} "(tests)")
        target_include_directories(${target_name} PRIVATE ${src_loc})
        # These standalone widget tests use assert(), including in Release.
        if (MSVC)
            target_compile_options(${target_name} PRIVATE /UNDEBUG)
        else()
            target_compile_options(${target_name} PRIVATE -UNDEBUG)
        endif()
        target_link_libraries(${target_name} PRIVATE desktop-app::external_qt)
        if (TARGET Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin_init AND
            TARGET Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin)
            target_link_libraries(${target_name} PRIVATE
                $<TARGET_OBJECTS:Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin_init>
                $<TARGET_FILE:Qt${QT_VERSION_MAJOR}::QOffscreenIntegrationPlugin>
            )
        endif()
        set_target_properties(${target_name} PROPERTIES
            EXCLUDE_FROM_DEFAULT_BUILD TRUE
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${target_name}
        )
        list(APPEND plugin_checks COMMAND ${CMAKE_COMMAND} -E env
            QT_QPA_PLATFORM=offscreen $<TARGET_FILE:${target_name}>)
    endforeach()
    add_custom_target(check_plugins ${plugin_checks} VERBATIM)
    set_target_properties(check_plugins PROPERTIES EXCLUDE_FROM_DEFAULT_BUILD TRUE)
    add_dependencies(check_plugins check_plugin_api)
    unset(plugin_checks)
    unset(test_name)
    unset(target_name)
endif()
