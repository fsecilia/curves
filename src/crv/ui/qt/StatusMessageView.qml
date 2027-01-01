// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Frank Secilia

// Read-only view of status messages, which can be selected and copied.

import QtQuick
import QtQuick.Controls

// As small as its text allows, up to a maximum size, beyond which it scrolls. It is hidden when there is no text.
ScrollView {
    id: root

    property string markup: ""
    property real maximumWidth: Infinity
    property real maximumHeight: Infinity

    visible: markup !== ""
    width: Math.max(0, Math.min(Math.ceil(unwrapped.implicitWidth) + textArea.leftPadding + textArea.rightPadding,
        maximumWidth))
    height: Math.max(0, Math.min(textArea.implicitHeight, maximumHeight))
    contentWidth: availableWidth

    // stays visible while there is more to read, or messages past the end would go unnoticed
    ScrollBar.vertical.policy: textArea.implicitHeight > height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff

    // The implicit width of wrapped text depends on its actual width, so the natural width is measured apart from it.
    Text {
        id: unwrapped
        visible: false
        text: root.markup
        textFormat: Text.RichText
        font: textArea.font
    }

    // keeps the text readable where a trace passes behind it
    background: Rectangle {
        color: "#1e1e1e"
        opacity: 0.9
        border.color: "#606060"
        radius: 3
    }

    TextArea {
        id: textArea
        objectName: "statusText"

        text: root.markup
        textFormat: TextEdit.RichText
        wrapMode: TextEdit.Wrap
        color: "#e6e6e6"
        background: null

        // the scroll bar covers this part of the text area
        rightPadding: leftPadding + root.ScrollBar.vertical.width

        readOnly: true
        selectByMouse: true
        selectByKeyboard: true

        Menu {
            id: contextMenu
            objectName: "statusMenu"

            MenuItem {
                text: qsTr("Copy")
                enabled: textArea.selectedText !== ""
                onTriggered: textArea.copy()
            }

            MenuItem {
                text: qsTr("Select All")
                onTriggered: textArea.selectAll()
            }
        }

        Loader {
            anchors.fill: parent
            source: qtVersion >= 0x060900 ? "ContextMenuArea_v6_9.qml" : "ContextMenuArea.qml"
            onLoaded: item.menu = contextMenu
        }
    }
}
