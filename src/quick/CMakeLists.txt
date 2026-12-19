# SPDX-FileCopyrightText: 2020 Carl Schwan <carl@carlschwan.eu>
# SPDX-License-Identifier: BSD-2-Clause

ecm_add_qml_module(akonadi_quick_plugin
    URI org.kde.akonadi
    GENERATE_PLUGIN_SOURCE
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/src/org/kde/akonadi
    DEPENDENCIES
        QtQuick
        QtCore
        org.kde.ki18n
        org.kde.kirigami
        org.kde.kirigamiaddons.delegates
        org.kde.kirigamiaddons.formcard
        org.kde.kirigamiaddons.components
        org.kde.kitemmodels
)

target_sources(
    akonadi_quick_plugin
    PRIVATE
        agentconfiguration.cpp
        agentconfiguration.h
        agentconfigurationsession.cpp
        agentconfigurationsession.h
        collectioncomboboxmodel.cpp
        collectioncomboboxmodel.h
        collectionpickermodel.cpp
        collectionpickermodel.h
        collectioneditorcontroller.cpp
        collectioneditorcontroller.h
        etmtreeviewstatesaver.cpp
        etmtreeviewstatesaver.h
        mimetypes.cpp
        mimetypes.h
        tagmanager.h
        tagmanager.cpp
        types.cpp
        types.h
)
if(COMPILE_WITH_UNITY_CMAKE_SUPPORT)
    set_target_properties(
        akonadi_quick_plugin
        PROPERTIES
            UNITY_BUILD
                ON
    )
endif()

ecm_target_qml_sources(akonadi_quick_plugin SOURCES
    qml/AgentConfigurationForm.qml
    qml/AgentConfigurationPage.qml
    qml/CollectionComboBox.qml
    qml/CollectionChooserPage.qml
    qml/FormCollectionComboBox.qml
    qml/TagManagerPage.qml
)

ecm_qt_declare_logging_category(akonadi_quick_plugin
    HEADER akonadi_quick_debug.h
    IDENTIFIER AKONADI_QUICK_LOG
    CATEGORY_NAME org.kde.pim.akonadiquick
    DESCRIPTION "Akonadi QtQuick Plugin"
    EXPORT AKONADI
)

target_link_libraries(
    akonadi_quick_plugin
    PRIVATE
        KPim6AkonadiCore
        KPim6AkonadiWidgets # Needed for AgentConfigurationDialog
        Qt6::Qml
)

ecm_finalize_qml_module(akonadi_quick_plugin
    DESTINATION ${KDE_INSTALL_QMLDIR}
    BUILD_SHARED_LIBS OFF
)
