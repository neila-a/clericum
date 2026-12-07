set(part core)
set(target ${GLOBAL_PROJECT_NAME}_${part})

add_library(${target} SHARED)

target_sources(${target}
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
        FILES
            storemanager.cpp
            clericumfuse.cpp
            commandhandler.cpp
)

target_link_libraries(${target}
    PRIVATE
        fuse3
    PUBLIC
        Qt6::Core
        KF6::I18n
)

# Clang 21 会把各模块全局模块片段里的 Qt 内联变量 synthThreeWay 序列化进 BMI，
# 多个模块互相导入时会产生相同 mangled name；按模块重命名该内部变量以规避。
set_source_files_properties(storemanager.cpp PROPERTIES
    COMPILE_DEFINITIONS synthThreeWay=synthThreeWay_StoreManager)
set_source_files_properties(clericumfuse.cpp PROPERTIES
    COMPILE_DEFINITIONS synthThreeWay=synthThreeWay_ClericumFuse)
set_source_files_properties(commandhandler.cpp PROPERTIES
    COMPILE_DEFINITIONS synthThreeWay=synthThreeWay_CommandHandler)

complete(${part})
