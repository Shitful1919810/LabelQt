pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var preview
    required property color warning
    signal detailsRequested(string names)
    readonly property int paired: preview ? preview.paired : 0
    readonly property int unpaired: preview ? preview.unpaired : 0
    readonly property string originalTitle: qsTranslate("ReviewSources", "A  Original")
    readonly property string resultTitle: qsTranslate("ReviewSources", "B  Result")
    readonly property bool compact: height < 170
    readonly property color ink: Material.foreground
    readonly property color accent: Material.accentColor
    spacing: 4

    component StatusIcon: ToolButton {
        padding: 0
        implicitWidth: 24
        implicitHeight: 20
        icon.width: 17
        icon.height: 17
        hoverEnabled: false
        focusPolicy: Qt.NoFocus
        Accessible.ignored: true
        background: null
    }

    RowLayout {
        Layout.fillWidth: true
        visible: !root.compact
        Label {
            text: qsTr("Pairing preview")
            font.bold: true
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
        Label {
            visible: root.paired > 0
            text: qsTr("Manual pairs: %1").arg(root.paired)
            font.pixelSize: 13
            opacity: 0.8
        }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: notice.implicitHeight + 10
        visible: root.unpaired > 0
        color: Qt.alpha(root.warning, 0.1)
        radius: 5
        RowLayout {
            id: notice
            anchors.centerIn: parent
            width: parent.width - 12
            StatusIcon {
                icon.source: "qrc:/icons/triangle-alert.svg"
                icon.color: root.warning
            }
            Label {
                Layout.fillWidth: true
                color: root.warning
                text: qsTr("Newly unpaired pages: %1").arg(root.unpaired)
                wrapMode: Text.Wrap
                font.pixelSize: 13
            }
        }
    }

    component FileName: Label {
        required property bool heading
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        font.pixelSize: heading ? 13 : 14
        font.bold: heading
    }

    component PairLine: RowLayout {
        id: line
        required property string original
        required property string result
        property bool heading: false
        property bool badOriginal: false
        property bool badResult: false
        readonly property bool missing: !original || !result
        readonly property string leftText: !original ? qsTranslate("ReviewPairing", "Missing original")
                                           : badOriginal ? qsTr("Unreadable: %1").arg(original) : original
        readonly property string rightText: !result ? qsTranslate("ReviewPairing", "Missing result")
                                            : badResult ? qsTr("Unreadable: %1").arg(result) : result
        spacing: 6
        FileName {
            heading: line.heading
            text: line.leftText
            color: line.heading ? root.accent : (!line.original || line.badOriginal) ? root.warning : root.ink
        }
        StatusIcon {
            opacity: line.heading ? 0 : 0.85
            icon.source: line.missing ? "qrc:/icons/unlink-2.svg"
                         : line.badOriginal || line.badResult ? "qrc:/icons/triangle-alert.svg" : "qrc:/icons/link-2.svg"
            icon.color: line.missing || line.badOriginal || line.badResult ? root.warning : root.accent
        }
        FileName {
            heading: line.heading
            text: line.rightText
            color: line.heading ? root.accent : (!line.result || line.badResult) ? root.warning : root.ink
        }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: columns.implicitHeight + 10
        color: Qt.alpha(root.accent, 0.09)
        radius: 4
        PairLine {
            id: columns
            anchors.centerIn: parent
            width: parent.width - 16
            heading: true
            original: root.originalTitle
            result: root.resultTitle
        }
    }

    ListView {
        id: list
        objectName: "reviewPairRows"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 0
        Layout.preferredHeight: 1
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        model: root.preview ? root.preview.rows : null
        onModelChanged: positionViewAtBeginning()
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            objectName: "reviewPairRow" + index
            width: ListView.view.width
            height: Math.max(38, files.implicitHeight + 14)
            color: files.missing ? Qt.alpha(root.warning, 0.08) : "transparent"
            Accessible.role: Accessible.ListItem
            Accessible.name: root.originalTitle + ": " + files.leftText + "\n" + root.resultTitle + ": " + files.rightText
            PairLine {
                id: files
                anchors.centerIn: parent
                width: parent.width - 16
                original: row.modelData.original
                result: row.modelData.result
                badOriginal: row.modelData.originalUnreadable
                badResult: row.modelData.resultUnreadable
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Qt.alpha(root.ink, 0.1)
            }
            TapHandler { onLongPressed: root.detailsRequested(row.Accessible.name) }
        }
        Label {
            anchors.centerIn: parent
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: list.count === 0
            opacity: 0.75
            text: qsTr("No changes")
        }
    }
}
