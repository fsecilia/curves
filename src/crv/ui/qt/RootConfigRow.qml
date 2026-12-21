// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Frank Secilia

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    spacing: 6

    readonly property bool editingEnabled: app.dpiConfigured

    RowLayout {
        Layout.fillWidth: true
        spacing: 16

        GroupBox {
            title: qsTr("Device")
            Layout.fillWidth: true

            ColumnLayout {
                anchors.fill: parent
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16

                    ComboBox {
                        Layout.minimumWidth: 18*em
                        model: sessionView.attachmentLabels
                        currentIndex: sessionView.selectedAttachmentIndex
                        onActivated: (index) => sessionView.selectAttachment(index)
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 24

                        property var sectionModel: deviceModel
                        property int layoutMode: PropertyDelegateChooser.Mode.Horizontal
                        property bool controlsEnabled: root.editingEnabled
                        property string enabledPath: "dpi"
                        property string focusPath: root.editingEnabled ? "" : "dpi"

                        Repeater {
                            model: deviceModel
                            delegate: PropertyDelegateChooser {}
                        }
                    }
                }

                Button {
                    text: qsTr("Refresh")
                    onClicked: sessionView.refresh()
                }
            }
        }

        GroupBox {
            title: qsTr("Profile")
            enabled: root.editingEnabled
            Layout.fillWidth: true

            RowLayout {
                anchors.fill: parent
                spacing: 24

                property var sectionModel: profileModel
                property int layoutMode: PropertyDelegateChooser.Mode.Horizontal
                Repeater {
                    model: profileModel
                    delegate: PropertyDelegateChooser {}
                }
            }
        }

        RowLayout {
            enabled: sessionView.hasSelectedAttachment
            Layout.alignment: Qt.AlignBottom
            Layout.bottomMargin: 9

            Button {
                text: qsTr("Apply")
                enabled: root.editingEnabled
                onClicked: app.apply()
            }

            Button {
                text: qsTr("Disable")
                onClicked: app.disable()
            }
        }
    }

    Label {
        text: sessionView.statusText
        visible: text !== ""
        // the warning color contrasts with light and dark palettes about as well as red does
        color: sessionView.statusIsError ? "red" : sessionView.statusIsWarning ? "#c46a00" : sysPalette.text
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
}
