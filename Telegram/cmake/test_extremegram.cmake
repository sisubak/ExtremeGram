foreach (name IN ITEMS ignore_commands plugin_files)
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
