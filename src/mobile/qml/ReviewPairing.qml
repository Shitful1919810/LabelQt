pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ScrollDialog {
    id: root
    required property var session
    readonly property var draft: session.pairing
    readonly property color accent: Material.accentColor
    readonly property color warning: Material.theme === Material.Dark ? "#ffd18a" : "#875400"
    property int activeRow: -1
    property bool searching: false
    readonly property var current: {
        draft.revision
        return draft.info(activeRow)
    }
    readonly property bool compact: safeHeight < 460
    modal: true
    focus: true
    padding: 8
    topPadding: 0
    bottomPadding: 0
    width: Math.min(780, safeWidth)
    height: Math.min(980, safeHeight)
    closePolicy: Popup.NoAutoClose
    title: qsTranslate("Pairing", "Adjust pairing")
    function locate(index) {
        activeRow = index
        const pos = rows.model.indexOf(index)
        if (pos >= 0) {
            rows.forceLayout()
            rows.positionViewAtIndex(pos, ListView.Center)
        }
    }
    function edit(index, sequence) {
        activeRow = index
        if (!current.fixed) picker.start(index, sequence)
    }
    function cancel() {
        if (searching) {
            query.clear()
            searching = false
        } else if (draft.dirty) confirm.open()
        else reject()
    }
    onAboutToShow: {
        draft.begin()
        searching = false
        query.clear()
        filters.currentIndex = 0
        activeRow = session.index
    }
    onOpened: locate(activeRow)
    onClosed: {
        picker.close()
        confirm.close()
        details.close()
        draft.discard()
    }
    property Connections listener: Connections {
        target: root.draft
        function onInvalidated() { root.close() }
    }
    property PairingPicker picker: PairingPicker {
        draft: root.draft
        onStaged: index => {
            root.searching = false
            query.clear()
            filters.currentIndex = 0
            root.locate(index)
        }
    }
    property ScrollDialog confirm: ScrollDialog {
        modal: true
        title: qsTranslate("Pairing", "Discard changes?")
        standardButtons: Dialog.Discard | Dialog.Cancel
        onDiscarded: { close(); root.reject() }
    }
    property ToolTip details: ToolTip {
        parent: root.contentItem
        objectName: "reviewPairDetails"
        y: Math.max(0, (parent.height - height) / 2)
        width: root.availableWidth
        timeout: 3500
        contentItem: Label {
            text: root.details.text
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }
    header: RowLayout {
        spacing: 0
        IconButton {
            iconName: "chevron-left"
            text: qsTranslate("ReviewIssuePanel", "Cancel")
            onClicked: root.cancel()
        }
        Label {
            Layout.fillWidth: true
            visible: !root.searching
            font.pixelSize: 19
            font.bold: true
            text: root.title
            elide: Text.ElideRight
        }
        TextField {
            id: query
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.searching
            placeholderText: qsTranslate("Pairing", "Page number or filename")
            onAccepted: Qt.inputMethod.hide()
        }
        IconButton {
            iconName: "undo-2"
            visible: !root.searching
            text: qsTranslate("Pairing", "Undo")
            enabled: root.draft.canUndo
            onClicked: root.draft.undo()
        }
        IconButton {
            iconName: "redo-2"
            visible: !root.searching
            text: qsTranslate("Pairing", "Redo")
            enabled: root.draft.canRedo
            onClicked: root.draft.redo()
        }
        IconButton {
            iconName: root.searching ? "x" : "search"
            text: qsTranslate("Pairing", "Page number or filename")
            onClicked: {
                root.searching = !root.searching
                if (root.searching) query.forceActiveFocus()
                else { query.clear(); Qt.inputMethod.hide() }
            }
        }
        IconButton {
            iconName: "ellipsis"
            text: qsTranslate("Pairing", "Match filenames")
            onClicked: actions.open()
            Menu {
                id: actions
                x: parent.width - width
                y: parent.height
                MenuItem {
                    text: qsTranslate("Pairing", "Match filenames")
                    onTriggered: root.draft.matchNames()
                }
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 2
        focus: true
        Keys.onBackPressed: root.cancel()
        Keys.onEscapePressed: root.cancel()
        TabBar {
            id: filters
            Layout.fillWidth: true
            TabButton { text: qsTranslate("Pairing", "All") }
            TabButton { text: qsTranslate("Pairing", "Unpaired") }
            TabButton { text: qsTranslate("Pairing", "Changed") }
        }
        RowLayout {
            visible: !root.compact
            Layout.fillWidth: true
            Layout.leftMargin: 32
            Repeater {
                model: [qsTranslate("Pairing", "A  Original"), qsTranslate("Pairing", "B  Result")]
                Label {
                    required property string modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    text: modelData
                    color: root.accent
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    padding: 6
                }
            }
        }
        ListView {
            id: rows
            objectName: "reviewPairRows"
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredHeight: 360
            Layout.minimumHeight: 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            model: {
                root.draft.revision
                return root.draft.filtered(filters.currentIndex, query.text)
            }
            onModelChanged: {
                if (model.indexOf(root.activeRow) < 0) root.activeRow = model.length ? model[0] : -1
                if (root.activeRow >= 0) Qt.callLater(function() { root.locate(root.activeRow) })
            }
            Label {
                anchors.centerIn: parent
                visible: !rows.count
                text: qsTranslate("Pairing", "No matches")
            }
            delegate: Rectangle {
                id: line
                required property int modelData
                objectName: "reviewPairRow" + modelData
                readonly property var entry: {
                    root.draft.revision
                    return root.draft.info(modelData)
                }
                readonly property bool selected: root.activeRow === modelData
                width: ListView.view.width
                height: root.compact ? 104 : Math.min(185, Math.max(128, width * 0.39))
                radius: 5
                color: selected ? Qt.alpha(root.accent, 0.09) : "transparent"
                border.color: selected ? root.accent : "transparent"
                function details() {
                    root.details.text = root.draft.name(true, entry.a) + "\n" + root.draft.name(false, entry.b)
                    root.details.open()
                }
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 3
                    spacing: 0
                    ToolButton {
                        Layout.preferredWidth: Math.max(32, contentItem.implicitWidth + 6)
                        text: (line.entry.a >= 0 ? line.entry.a + 1 : "B" + (line.entry.b + 1))
                        font.bold: line.selected
                        onClicked: root.activeRow = line.modelData
                    }
                    component Side: PairPageTile {
                        objectName: (original ? "pairOriginal" : "pairResult") + line.modelData
                        draft: root.draft
                        page: original ? line.entry.a : line.entry.b
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.preferredWidth: 1
                        Layout.fillHeight: true
                        onClicked: {
                            root.activeRow = line.modelData
                            if (!line.entry.fixed && (page < 0 || (!original && line.entry.a >= 0)))
                                root.edit(line.modelData, false)
                        }
                        onPressAndHold: line.details()
                    }
                    Side { original: true }
                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: false
                        Layout.preferredWidth: 56
                        Layout.maximumWidth: 56
                        IconButton {
                            Layout.alignment: Qt.AlignHCenter
                            iconName: line.entry.fixed ? "map-pin" : line.entry.a < 0 || line.entry.b < 0 ? "unlink-2" : "link-2"
                            icon.color: line.entry.a < 0 || line.entry.b < 0 ? root.warning : root.accent
                            text: line.entry.fixed ? qsTranslate("Pairing", "Unpin") : qsTranslate("Pairing", "Change pairing")
                            onClicked: root.activeRow = line.modelData
                        }
                        Label {
                            visible: text.length > 0
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: line.entry.inference
                            color: root.accent
                            font.pixelSize: 11
                            minimumPixelSize: 9
                            fontSizeMode: Text.HorizontalFit
                        }
                    }
                    Side { original: false }
                }
                Rectangle { width: parent.width; height: 1; anchors.bottom: parent.bottom; color: Qt.alpha(root.palette.text, 0.1) }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.activeRow >= 0
            spacing: 0
            ToolButton {
                objectName: "reviewSequence"
                Layout.fillWidth: true
                enabled: !root.current.fixed
                text: qsTranslate("Pairing", "Pair in order")
                onClicked: root.edit(root.activeRow, true)
            }
            ToolButton {
                objectName: "reviewDetach"
                Layout.fillWidth: true
                enabled: root.current.a >= 0 && root.current.b >= 0 && !root.current.fixed
                text: qsTranslate("Pairing", "Unpair")
                onClicked: root.draft.detach([root.activeRow])
            }
            ToolButton {
                Layout.fillWidth: true
                enabled: root.current.a >= 0 && root.current.b >= 0
                text: root.current.fixed ? qsTranslate("Pairing", "Unpin") : qsTranslate("Pairing", "Pin")
                onClicked: root.draft.pin([root.activeRow], !root.current.fixed)
            }
        }
    }
    footer: ColumnLayout {
        spacing: 0
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: root.draft.notice || qsTranslate("Pairing", "Paired %1    No result %2    No original %3")
                  .arg(root.draft.paired).arg(root.draft.missingB).arg(root.draft.missingA)
                  + (root.draft.approvalsLost ? "   " + qsTranslate("Pairing", "Passes reset: %1").arg(root.draft.approvalsLost) : "")
            textFormat: Text.PlainText
            font.pixelSize: 13
            color: root.draft.notice || root.draft.approvalsLost ? root.warning : root.Material.foreground
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.margins: 6
            Button {
                flat: true
                text: qsTranslate("ReviewIssuePanel", "Cancel")
                onClicked: root.reject()
            }
            PrimaryButton {
                objectName: "submitDialogButton"
                Layout.fillWidth: true
                text: qsTranslate("Pairing", "Apply changes")
                enabled: root.draft.dirty && !root.session.loading
                onClicked: if (root.draft.apply(root.activeRow)) root.accept()
            }
        }
    }
}
