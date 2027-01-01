// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Frank Secilia

// Opens a menu on right click, and leaves every other button to the item below.

import QtQuick
import QtQuick.Controls

MouseArea {
    property Menu menu: null

    acceptedButtons: Qt.RightButton
    onClicked: menu.popup()
}
