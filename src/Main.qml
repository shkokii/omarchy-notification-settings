import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 960
    height: 680
    minimumWidth: 720
    minimumHeight: 480
    visible: true
    title: qsTr("Notification Settings")
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property bool typing: filterField.activeFocus
    readonly property var selected: backend.selectedApp

    Shortcut { sequence: "?"; enabled: !win.typing; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: Qt.quit() }
    Shortcut { sequence: "R"; enabled: !win.typing; onActivated: backend.refresh() }
    Shortcut { sequence: "D"; enabled: !win.typing; onActivated: backend.toggleDoNotDisturb() }
    Shortcut { sequence: "H"; enabled: !win.typing; onActivated: backend.openHistory() }
    Shortcut { sequence: "U"; enabled: !win.typing; onActivated: backend.unmuteAll() }
    Shortcut { sequence: "Up"; enabled: !win.typing; onActivated: backend.selectPrevious() }
    Shortcut { sequence: "Down"; enabled: !win.typing; onActivated: backend.selectNext() }
    Shortcut { sequence: "/"; enabled: !win.typing; onActivated: filterField.forceActiveFocus() }
    Shortcut {
        sequence: "1"; enabled: !win.typing && selected.name
        onActivated: backend.setMode(selected.name, "on")
    }
    Shortcut {
        sequence: "2"; enabled: !win.typing && selected.name
        onActivated: backend.setMode(selected.name, "hour")
    }
    Shortcut {
        sequence: "3"; enabled: !win.typing && selected.name
        onActivated: backend.setMode(selected.name, "day")
    }
    Shortcut {
        sequence: "4"; enabled: !win.typing && selected.name
        onActivated: backend.setMode(selected.name, "always")
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: header.implicitHeight + 24
                color: theme.colors.lighter_background || theme.background

                ColumnLayout {
                    id: header
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            objectName: "title"
                            text: qsTr("Notification Settings")
                            font.pixelSize: 22
                            font.bold: true
                        }

                        Item { Layout.fillWidth: true }

                        Switch {
                            id: dndSwitch
                            objectName: "dndSwitch"
                            text: qsTr("Silence all")
                            checked: backend.doNotDisturb
                            Material.roundedScale: theme.radius
                            onToggled: backend.setDoNotDisturb(checked)
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        TextField {
                            id: filterField
                            objectName: "filterField"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Filter apps")
                            text: backend.filter
                            Material.roundedScale: theme.radius
                            onTextChanged: backend.filter = text
                            Keys.onEscapePressed: {
                                text = ""
                                focus = false
                            }
                        }

                        Button {
                            objectName: "historyButton"
                            text: qsTr("History")
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.openHistory()
                        }

                        Button {
                            objectName: "unmuteAllButton"
                            text: qsTr("Unmute all")
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            enabled: backend.mutedCount > 0
                            onClicked: backend.unmuteAll()
                        }
                    }

                    Label {
                        objectName: "status"
                        Layout.fillWidth: true
                        text: backend.statusMessage
                        color: theme.colors.muted_foreground || theme.foreground
                        wrapMode: Text.Wrap
                        opacity: 0.8
                        font.pixelSize: 12
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                Rectangle {
                    Layout.preferredWidth: 340
                    Layout.fillHeight: true
                    color: theme.colors.lighter_background || theme.background

                    ListView {
                        id: list
                        objectName: "appList"
                        anchors.fill: parent
                        clip: true
                        model: backend.apps
                        currentIndex: backend.selectedIndex
                        onCurrentIndexChanged: {
                            if (currentIndex !== backend.selectedIndex)
                                backend.selectedIndex = currentIndex
                        }

                        delegate: ItemDelegate {
                            id: row
                            required property var modelData
                            required property int index
                            width: list.width
                            highlighted: list.currentIndex === index
                            Material.roundedScale: theme.radius
                            onClicked: backend.selectedIndex = index

                            contentItem: RowLayout {
                                spacing: 12

                                Rectangle {
                                    Layout.preferredWidth: 36
                                    Layout.preferredHeight: 36
                                    radius: Math.min(4, theme.radius)
                                    color: theme.colors.selection || theme.accent
                                    opacity: 0.35

                                    Label {
                                        anchors.centerIn: parent
                                        text: (modelData.name || "?").charAt(0).toUpperCase()
                                        font.bold: true
                                        color: theme.foreground
                                    }
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.name
                                        elide: Text.ElideRight
                                        font.bold: true
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.modeLabel
                                        elide: Text.ElideRight
                                        font.pixelSize: 12
                                        opacity: 0.75
                                        color: modelData.muted ? theme.accent : theme.foreground
                                    }
                                }

                                Label {
                                    text: modelData.count > 0 ? String(modelData.count) : ""
                                    opacity: 0.6
                                    font.pixelSize: 12
                                }
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: list.count === 0
                            objectName: "emptyLabel"
                            text: qsTr("No apps have sent notifications yet")
                            wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                            width: parent.width - 48
                            opacity: 0.7
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: theme.background

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 24
                        spacing: 16
                        visible: !!selected.name

                        Label {
                            objectName: "detailName"
                            text: selected.name || ""
                            font.pixelSize: 28
                            font.bold: true
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                        }

                        Label {
                            objectName: "detailMode"
                            text: selected.modeLabel || ""
                            color: selected.muted ? theme.accent : theme.foreground
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                        }

                        Label {
                            visible: selected.count > 0
                            text: qsTr("%Ln notifications in history", "", selected.count || 0)
                            opacity: 0.75
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                        }

                        Label {
                            text: qsTr("Choose how this app may notify you")
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            rowSpacing: 10
                            columnSpacing: 10

                            Repeater {
                                model: [
                                    { id: "on", label: qsTr("Notifications on"), key: "1" },
                                    { id: "hour", label: qsTr("Mute for 1 hour"), key: "2" },
                                    { id: "day", label: qsTr("Mute for 1 day"), key: "3" },
                                    { id: "always", label: qsTr("Always mute"), key: "4" }
                                ]
                                delegate: Button {
                                    id: modeButton
                                    required property var modelData
                                    Layout.fillWidth: true
                                    text: modelData.label
                                    objectName: "mode-" + modelData.id
                                    highlighted: selected.mode === modelData.id
                                    Material.roundedScale: theme.radius
                                    focusPolicy: Qt.NoFocus
                                    onClicked: backend.setMode(selected.name, modelData.id)
                                    contentItem: Label {
                                        text: modeButton.text
                                        font: modeButton.font
                                        color: modeButton.highlighted ? theme.accentForeground : theme.foreground
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            opacity: 0.7
                            text: qsTr("Muted notifications still go to history. Open History or press Super+Shift+Alt+, to review them.")
                        }

                        Item { Layout.fillHeight: true }
                    }

                    Label {
                        anchors.centerIn: parent
                        visible: !selected.name
                        text: qsTr("Select an app")
                        opacity: 0.7
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "↑ ↓", action: qsTr("Move between apps") },
                    { keys: "1", action: qsTr("Notifications on") },
                    { keys: "2", action: qsTr("Mute for 1 hour") },
                    { keys: "3", action: qsTr("Mute for 1 day") },
                    { keys: "4", action: qsTr("Always mute") },
                    { keys: "D", action: qsTr("Toggle silence all") },
                    { keys: "H", action: qsTr("Open notification history") },
                    { keys: "U", action: qsTr("Unmute all apps") },
                    { keys: "R", action: qsTr("Refresh the list") },
                    { keys: "/", action: qsTr("Filter apps") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 72
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
