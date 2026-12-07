set(part cli)
set(target ${GLOBAL_PROJECT_NAME}_${part})

qt_add_executable(${target}
    main.cpp
)

target_sources(${target}
    PRIVATE
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES
            commandparser.cpp
)

target_link_libraries(${target}
    PRIVATE
        KF6::CoreAddons
    PUBLIC
        ${GLOBAL_PROJECT_NAME}_core
)

# 与 core 模块一致，规避 Clang 21 对 Qt synthThreeWay 的跨模块重复定义诊断。
set_source_files_properties(commandparser.cpp PROPERTIES
    COMPILE_DEFINITIONS synthThreeWay=synthThreeWay_CommandParser)

complete(${part})
