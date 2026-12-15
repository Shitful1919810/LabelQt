pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ScrollDialog {
    id: root
    required property var draft
    property int row: -1
    property int choice: -1
    property bool batch: false
    property bool preview: false
    readonly property var entry: {
        draft.revision
        return draft.info(row)
    }
    readonly property bool original: entry.a < 0
    readonly property int around: original ? entry.b : entry.b >= 0 ? entry.b : entry.a
    readonly property int a: original ? choice : entry.a
    readonly property int b: original ? entry.b : choice
    readonly property int occupied: { draft.revision; return draft.owner(b) }
    readonly property var plan: { draft.revision; return draft.range(a,b) }
    readonly property bool conflict: !batch && occupied >= 0 && occupied !== a
    readonly property bool exchange: conflict && draft.info(a).b >= 0
    readonly property bool valid: choice >= 0 && plan.count > 0 && (batch || occupied !== a)
    readonly property bool compact: safeHeight < 480
    readonly property color accent: Material.accentColor
    readonly property color warning: Material.theme === Material.Dark ? "#ffd18a" : "#875400"
    signal staged(int index)
    function start(index, sequence) {
        row = index
        batch = sequence
        preview = false
        query.clear()
        filters.currentIndex = 0
        choice = original || entry.b < 0 ? -1 : entry.b
        open()
    }
    function revealStart() {
        if (!opened || preview || grid.height <= 0) return
        grid.forceLayout()
        grid.positionViewAtIndex(Math.max(0, grid.model.indexOf(around)), GridView.Center)
    }
    onOpened: Qt.callLater(revealStart)
    function submit(swap) {
        Qt.inputMethod.hide()
        if (batch && !preview) {
            quantity.value = plan.count
            preview = true
            return
        }
        const target = a
        if (valid && draft.pair(a,b,batch ? quantity.value : 1,swap)) {
            staged(target)
            close()
        }
    }
    modal: true
    focus: true
    width: Math.min(780,safeWidth)
    height: Math.min(980,safeHeight)
    padding: 10
    topPadding: 0
    bottomPadding: 0
    title: preview ? qsTranslate("Pairing","Pair in order")
                   : original ? qsTranslate("Pairing","Choose original") : qsTranslate("Pairing","Choose result")
    header: RowLayout {
        IconButton {
            iconName: "chevron-left"
            text: qsTranslate("ReviewIssuePanel","Cancel")
            onClicked: root.preview ? root.preview = false : root.reject()
        }
        Label {
            text: root.title
            Layout.fillWidth: true
            font.pixelSize: 19
            font.bold: true
            elide: Text.ElideRight
        }
    }
    contentItem: ColumnLayout {
        spacing: 4
        RowLayout {
            visible: !root.compact
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(root.height * (root.preview ? 0.30 : 0.18),250)
            Layout.maximumHeight: Layout.preferredHeight
            Layout.minimumHeight: 0
            Repeater {
                model: 2
                PairPageTile {
                    required property int index
                    draft: root.draft
                    original: index === 0
                    page: original ? root.a : root.b
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.minimumWidth: 0
                    Layout.fillHeight: true
                    Layout.minimumHeight: 0
                    onClicked: {
                        if (root.preview && original === root.original) root.preview = false
                        else if (page >= 0) {
                            large.source = root.draft.source(original,page)
                            zoom.title = file
                            zoom.open()
                        }
                    }
                }
            }
        }
        TextField {
            id: query
            visible: !root.preview
            Layout.fillWidth: true
            placeholderText: qsTranslate("Pairing", "Page number or filename")
            onAccepted: Qt.inputMethod.hide()
        }
        TabBar {
            id: filters
            visible: !root.preview
            Layout.fillWidth: true
            TabButton { text: qsTranslate("Pairing", "Nearby") }
            TabButton { text: qsTranslate("Pairing", "Unpaired") }
            TabButton { text: qsTranslate("Pairing", "All") }
        }
        GridView {
            id: grid
            objectName: "reviewCandidates"
            onHeightChanged: Qt.callLater(root.revealStart)
            onVisibleChanged: Qt.callLater(root.revealStart)
            visible: !root.preview
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredHeight: 320
            Layout.minimumHeight: 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            cellWidth: Math.floor(width / Math.max(2,Math.floor(width / 113)))
            cellHeight: Math.max(110,cellWidth * 1.36)
            ScrollBar.vertical: ScrollBar {}
            model: root.visible ? root.draft.candidates(root.original,root.around,filters.currentIndex,query.text) : []
            onModelChanged: if (model.indexOf(root.choice) < 0) root.choice = -1
            delegate: PairPageTile {
                id: tile
                required property int modelData
                objectName: "reviewCandidate" + modelData
                width: grid.cellWidth
                height: grid.cellHeight
                draft: root.draft
                original: root.original
                page: modelData
                highlighted: root.choice === modelData
                background: Rectangle {
                    color: tile.highlighted ? Qt.alpha(root.accent,0.12) : "transparent"
                    border.color: tile.highlighted ? root.accent : "transparent"
                    radius: 5
                }
                onClicked: {
                    Qt.inputMethod.hide()
                    root.choice = modelData
                }
            }
            Label { anchors.centerIn: parent; visible: !grid.count; text: qsTranslate("Pairing","No matches") }
        }
        RowLayout {
            visible: root.preview
            Layout.fillWidth: true
            Label { text: qsTranslate("Pairing","Pairs: "); Layout.fillWidth: true; elide: Text.ElideRight }
            SpinBox {
                id: quantity
                objectName: "reviewQuantity"
                from: 1
                to: Math.max(1,root.plan.count)
                editable: true
                Layout.preferredWidth: Math.min(210,root.availableWidth * 0.70)
            }
        }
        ListView {
            id: previewRows
            objectName: "pairSequenceRows"
            visible: root.preview
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredHeight: 320
            Layout.minimumHeight: 0
            clip: true
            ScrollBar.vertical: ScrollBar {}
            model: root.preview ? quantity.value : 0
            delegate: RowLayout {
                id: line
                required property int index
                height: 42
                width: ListView.view.width
                component Name: Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.minimumWidth: 0
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                }
                Name { text: root.draft.name(true,root.a+line.index) }
                IconButton { iconName: "arrow-right"; icon.color: root.accent; enabled: false; implicitHeight: 32 }
                Name { text: root.draft.name(false,root.b+line.index) }
            }
        }
    }
    footer: ColumnLayout {
        spacing: 0
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            color: root.warning
            wrapMode: Text.Wrap
            visible: text.length > 0
            text: root.choice < 0 ? "" : root.plan.blockedBy >= 0 && (!root.plan.count || (root.preview && quantity.value === root.plan.count))
                  ? qsTranslate("Pairing","Stopped at pinned page %1.").arg(root.plan.blockedBy+1)
                  : root.conflict ? qsTranslate("Pairing","This result is paired with original %1.").arg(root.occupied+1)
                  + " " + qsTranslate("Pairing","Replacing leaves original %1 without a result.").arg(root.occupied+1) : ""
        }
        RowLayout {
            Layout.margins: 6
            Button {
                flat: true
                text: !root.valid || !root.exchange ? qsTranslate("ReviewIssuePanel","Cancel") : qsTranslate("Pairing","Swap results")
                Layout.maximumWidth: root.width * 0.45
                onClicked: root.valid && root.exchange ? root.submit(true) : root.reject()
            }
            PrimaryButton {
                objectName: "pairStage"
                Layout.fillWidth: true
                enabled: root.valid
                text: root.batch && !root.preview ? qsTranslate("Pairing","Pair in order") :
                      root.conflict ? qsTranslate("Pairing","Replace only") : qsTranslate("Pairing","Add to preview")
                onClicked: root.submit(false)
            }
        }
    }
    property ScrollDialog zoomDialog: ScrollDialog {
        id: zoom
        modal: true
        width: Math.min(safeWidth,760)
        height: safeHeight
        standardButtons: Dialog.Close
        contentItem: Image {
            id: large
            asynchronous: true
            fillMode: Image.PreserveAspectFit
            sourceSize: Qt.size(1200,1800)
            TapHandler { onTapped: zoom.close() }
        }
        onClosed: large.source = ""
    }
}
