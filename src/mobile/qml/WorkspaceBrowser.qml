import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Controls.Material

ColumnLayout {
    id: root
    required property var workspaceModel
    property bool busy: false
    property bool showHeading: true
    signal importRequested()
    signal filterRequested(string query, bool byName)
    property bool byName: false
    property bool searching: false
    signal openRequested(string key)
    signal renameRequested(string key, string title)
    signal deleteRequested(string key, string title)

    spacing: 8
    RowLayout {
        visible: root.showHeading
        Layout.fillWidth: true
        Label {
            visible: !root.searching
            text: qsTranslate("Main", "Local projects") + "   " + list.count
            font.pixelSize: 20
            font.bold: true
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
        TextField {
            id: query
            objectName: "workspaceQuery"
            visible: root.searching
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            placeholderText: qsTr("Find project")
            onTextChanged: root.filterRequested(text, root.byName)
        }
        IconButton {
            objectName: "findWorkspace"
            iconName: root.searching ? "x" : "search"
            text: root.searching ? qsTranslate("Main", "Dismiss") : qsTr("Find project")
            onClicked: {
                root.searching = !root.searching
                if (root.searching) query.forceActiveFocus()
                else query.clear()
            }
        }
        IconButton {
            iconName: "arrow-down-wide-narrow"
            text: qsTr("Sort projects")
            onClicked: sortMenu.open()
            Menu {
                id: sortMenu
                MenuItem {
                    text: qsTr("Recently edited")
                    checked: !root.byName
                    onTriggered: { root.byName = false; root.filterRequested(query.text, false) }
                }
                MenuItem {
                    text: qsTr("Project name")
                    checked: root.byName
                    onTriggered: { root.byName = true; root.filterRequested(query.text, true) }
                }
            }
        }
    }
    ListView {
        id: list
        objectName: "workspaceList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: root.workspaceModel
        ScrollBar.vertical: ScrollBar {}
        Label {
            anchors.centerIn: parent
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: list.count === 0
            text: query.text.trim().length ? qsTr("No matches") : qsTr("No local projects")
            color: palette.placeholderText
        }
        delegate: RowLayout {
            required property string workspaceKey
            required property string workspaceTitle
            required property date modifiedAt
            required property bool reviewActive
            required property string diagnostic
            width: ListView.view.width
            spacing: 0
            ItemDelegate {
                objectName: "openWorkspace_" + workspaceKey
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                enabled: !root.busy
                onClicked: root.openRequested(workspaceKey)
                leftPadding: 8
                topPadding: 12
                bottomPadding: 12
                contentItem: ColumnLayout {
                    Label { font.bold: true; text: workspaceTitle; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                    Label {
                        text: qsTranslate("Main", "Edited %1").arg(Qt.formatDateTime(modifiedAt, Qt.locale().dateTimeFormat(Locale.ShortFormat)))
                        color: palette.placeholderText
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        visible: reviewActive
                        text: qsTr("Review in progress")
                        font.bold: true
                        font.pixelSize: 12
                        color: palette.highlight
                        padding: 4
                        background: Rectangle { color: "transparent"; border.color: palette.mid; radius: 3 }
                    }
                    Label {
                        objectName: "workspaceDiagnostic_" + workspaceKey
                        visible: diagnostic.length > 0
                        text: diagnostic
                        textFormat: Text.PlainText
                        font.pixelSize: 12
                        wrapMode: Text.WrapAnywhere
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                    }
                }
            }
            IconButton {
                objectName: "manageWorkspace_" + workspaceKey
                iconName: "ellipsis"
                text: qsTranslate("Main", "Manage project")
                enabled: !root.busy
                onClicked: projectMenu.open()
                Menu {
                    id: projectMenu
                    MenuItem { text: qsTranslate("Main", "Rename project"); onTriggered: root.renameRequested(workspaceKey, workspaceTitle) }
                    MenuItem { text: qsTranslate("Main", "Delete project"); onTriggered: root.deleteRequested(workspaceKey, workspaceTitle) }
                }
            }
        }
    }
    Button {
        objectName: "importWorkspaceButton"
        text: qsTranslate("Main", "Import archive or TXT")
        icon.source: "qrc:/icons/folder-open.svg"
        id: importButton
        background: Rectangle {
            implicitHeight: 48
            radius: 8
            color: importButton.Material.theme === Material.Dark ? "#6ec4ff" : "#006eb3"
            opacity: !importButton.enabled ? 0.4 : importButton.down ? 0.8 : 1
        }
        Material.foreground: Material.theme === Material.Dark ? "#08243a" : "white"
        Layout.minimumHeight: 52
        Layout.fillWidth: true
        enabled: !root.busy
        onClicked: { query.clear(); root.searching = false; root.importRequested() }
    }
}
