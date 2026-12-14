pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

RowLayout {
    id: bar
    required property var session
    required property var pair
    required property bool wide
    required property bool canSwitch
    required property size originalViewport
    required property bool originalReady
    signal pin(bool original)
    signal hold(bool pressed)
    signal filterRequested()
    readonly property var feedback: session.feedback
    readonly property bool pinned: pair.originalPinned
    readonly property bool hasLabels: session.hasOriginal && pair.groups.length > 0
    readonly property bool choosing: session.hasOriginal && session.labelSources.length > 1
    readonly property bool reading: !feedback.marking && hasLabels && pair.showLabels && (wide || pinned || !canSwitch)
    readonly property bool compact: (reading && width < 540) || (choosing && !hasLabels && width < 350)
    spacing: 0

    component Command: ToolButton {
        id: command
        required property string iconName
        property bool accent: false
        Layout.fillWidth: true
        Layout.preferredWidth: 80
        Layout.minimumWidth: 48
        Layout.minimumHeight: 48
        Layout.fillHeight: true
        required property string actionText
        property string shortText: actionText
        TextMetrics {
            id: full
            text: command.actionText
            font: command.font
        }
        TextMetrics {
            id: brief
            text: command.shortText
            font: command.font
        }
        // Keep the command name available to accessibility services even if only its icon fits.
        text: full.advanceWidth + 4 <= availableWidth ? actionText : shortText
        display: height < 54 || availableWidth < Math.min(full.advanceWidth, brief.advanceWidth) + 4
                 ? AbstractButton.IconOnly : AbstractButton.TextUnderIcon
        icon.source: "qrc:/icons/" + iconName + ".svg"
        icon.width: 21
        icon.height: 21
        icon.color: (checked || accent) && enabled ? palette.highlight : palette.buttonText
        Accessible.name: actionText
        ToolTip.text: actionText
        ToolTip.visible: hovered && !pressed && (display === AbstractButton.IconOnly || text !== actionText)
        font.pixelSize: 13
        padding: 4
        spacing: 3
        background: Rectangle {
            radius: 5
            anchors.fill: parent
            anchors.margins: command.height > 54 ? 4 : 0
            color: command.down || command.checked ? command.palette.highlight : "transparent"
            opacity: command.down ? 0.22 : command.checked ? 0.13 : command.enabled ? 1 : 0.4
            border.width: command.accent ? 1 : 0
            border.color: command.palette.highlight
        }
    }

    Command {
        objectName: "reviewShowLabels"
        visible: bar.hasLabels && !bar.feedback.marking
        iconName: "tags"
        shortText: qsTranslate("Main","Labels")
        actionText: qsTranslate("ImageReviewWindow", "Show labels")
        enabled: bar.originalReady
        checked: bar.pair.showLabels
        onClicked: {
            bar.pair.showLabels = !bar.pair.showLabels;
            if (bar.pair.showLabels && !bar.wide)
                bar.pin(true);
        }
    }
    ComboBox {
        id: selector
        objectName: "reviewLabelSource"
        Layout.fillWidth: true
        Layout.minimumWidth: 48
        Layout.preferredWidth: bar.hasLabels ? 48 : 128
        Layout.maximumWidth: bar.hasLabels ? (bar.compact ? 54 : 124) : 200
        Layout.minimumHeight: 48
        Layout.maximumHeight: 48
        leftPadding: 2
        rightPadding: 2
        indicator: Item {}
        background: Rectangle {
            radius: 5
            color: bar.palette.alternateBase
            border.color: bar.palette.mid
        }
        model: bar.session.labelSources
        visible: bar.choosing && !bar.feedback.marking && (!bar.hasLabels || bar.wide || bar.pinned || !bar.canSwitch)
        currentIndex: bar.session.labelSource
        flat: true
        Accessible.name: qsTranslate("ImageReviewWindow", "Choose label TXT")
        displayText: currentIndex < 0 ? Accessible.name : currentText
        popup.width: Math.min(400, bar.width)
        popup.x: -selector.mapToItem(bar, 0, 0).x + (bar.width - popup.width) / 2
        contentItem: Label {
            textFormat: Text.PlainText
            text: selector.width > 115 ? selector.displayText : "TXT"
            font.bold: true
            font.pixelSize: 13
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
        }
        onActivated: index => {
            bar.session.selectLabelSource(index);
            bar.pin(!bar.wide);
        }
    }
    IconButton {
        objectName: "reviewGroups"
        visible: bar.reading
        iconName: "filter"
        text: qsTranslate("Main","Groups")
        onClicked: bar.filterRequested()
    }
    IconButton {
        visible: bar.reading
        iconName: "chevron-left"
        text: qsTranslate("ImageReviewWindow", "Previous label")
        enabled: bar.pair.row > 0
        onClicked: bar.pair.locate(bar.pair.row - 1, bar.originalViewport)
    }
    Label {
        visible: bar.reading && bar.width >= 48 * (Number(bar.choosing) + Number(bar.canSwitch) + 4) + implicitWidth
        Layout.minimumWidth: 0
        horizontalAlignment: Text.AlignHCenter
        text: (bar.pair.row + 1) + "/" + bar.pair.count
        elide: Text.ElideRight
    }
    IconButton {
        objectName: "reviewNextLabel"
        visible: bar.reading
        iconName: "chevron-right"
        text: qsTranslate("ImageReviewWindow", "Next label")
        enabled: bar.pair.row + 1 < bar.pair.count
        onClicked: bar.pair.locate(bar.pair.row + 1, bar.originalViewport)
    }
    Command {
        objectName: "reviewMark"
        visible: !bar.reading && bar.session.hasBoth
        iconName: bar.feedback.marking ? "x" : "square-dashed-mouse-pointer"
        shortText: bar.feedback.marking ? qsTranslate("ReviewIssuePanel", "Cancel") : bar.session.hasResult ? qsTr("Mark") : actionText
        actionText: bar.feedback.marking ? qsTranslate("ImageReviewWindow","Cancel mark")
             : bar.session.hasResult ? qsTranslate("ImageReviewWindow","Mark issue")
             : qsTranslate("labelqt::services::ReviewFeedback","Missing result")
        checked: bar.feedback.marking
        enabled: checked || bar.feedback.canMark
        onClicked: bar.feedback.mark()
    }
    Command {
        objectName: "reviewPass"
        visible: !bar.reading && bar.session.hasBoth && !bar.feedback.marking
        iconName: bar.feedback.passed ? "undo-2" : "check"
        shortText: bar.feedback.passed ? qsTranslate("Main","Undo") : qsTranslate("ImageReviewWindow","Pass")
        actionText: bar.feedback.passed ? qsTranslate("ImageReviewWindow","Revoke pass")
             : bar.session.nextIndex >= 0 ? qsTranslate("ImageReviewWindow","Pass and next")
             : qsTranslate("ImageReviewWindow","Pass")
        accent: true
        enabled: bar.feedback.canPass
        onClicked: bar.feedback.togglePass()
    }
    Command {
        objectName: "reviewNextPage"
        visible: !bar.reading && !bar.feedback.marking && bar.session.pageCount > 1
        iconName: "arrow-right"
        shortText: qsTr("Next")
        actionText: qsTranslate("ImageReviewPage","Next pair")
        accent: !bar.session.hasBoth
        enabled: bar.session.nextIndex >= 0
        onClicked: bar.session.navigate(bar.session.nextIndex)
    }
    Command {
        objectName: "reviewHold"
        visible: bar.canSwitch && !bar.feedback.marking
        enabled: bar.pair.ready
        Layout.preferredWidth: 116
        shortText: bar.pinned ? qsTr("Hold B") : qsTr("Hold A")
        iconName: "eye"
        actionText: bar.pinned ? qsTranslate("ImageReviewPage", "Hold for result")
                         : qsTranslate("ImageReviewPage", "Hold for original")
        onPressedChanged: bar.hold(pressed)
        onCanceled: bar.hold(false)
    }
}
