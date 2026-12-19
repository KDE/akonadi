project(protocolgen)

add_executable(protocolgen)
target_sources(
    protocolgen
    PRIVATE
        main.cpp
        cppgenerator.cpp
        cpphelper.cpp
        nodetree.cpp
        typehelper.cpp
        xmlparser.cpp
        cppgenerator.h
        cpphelper.h
        nodetree.h
        typehelper.h
        xmlparser.h
)
if(COMPILE_WITH_UNITY_CMAKE_SUPPORT)
    set_target_properties(
        protocolgen
        PROPERTIES
            UNITY_BUILD
                ON
    )
endif()

set_target_properties(
    protocolgen
    PROPERTIES
        MACOSX_BUNDLE
            FALSE
)
target_link_libraries(protocolgen Qt::Core)
