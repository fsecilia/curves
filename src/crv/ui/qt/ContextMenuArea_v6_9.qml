// SPDX-License-Identifier: MIT
// Copyright (C) 2026 Frank Secilia

// v6.9-specific version that also replaces a menu that the style gives to the item below

import QtQuick
import QtQuick.Controls

Item {
    id: root

    property Menu menu: null

    ContextMenu.menu: root.menu
}
