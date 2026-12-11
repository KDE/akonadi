// SPDX-FileCopyrightText: 2026 Carl Schwan <carl@carlschwan.eu>
// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls as Controls
import org.kde.kirigami as Kirigami
import org.kde.ki18n
import org.kde.kirigamiaddons.formcard as FormCard
import org.kde.akonadi

FormCard.FormCardPage {
    id: root

    required property AgentConfigurationSession configuration

    /*!
        \qmlproperty var AgentConfigurationPage::saveHandler

        The function called when the user clicks Save. The default handler
        calls \c configuration.save(). Override this function to ask for
        confirmation before calling \c configuration.save().
    */
    property var saveHandler: () => root.configuration.save()

    /*!
        \qmlproperty bool AgentConfigurationPage::saving

        Set this property to \c true while an asynchronous save is in progress.
        This disables the Save and Cancel buttons until the operation finishes.
        The default is \c false.
    */
    property bool saving: false

    KI18nContext {
        id: _tr
        translationDomain: "libakonadi6"
    }

    footer: Controls.ToolBar {
        contentItem: Controls.DialogButtonBox {
            enabled: !root.saving
            standardButtons: Controls.DialogButtonBox.Cancel
            onRejected: root.closeDialog()

            Controls.Button {
                text: _tr.i18nc("@action:button", "Save")
                enabled: root.configuration.canSave
                onClicked: root.saveHandler()
            }
        }
    }
}
