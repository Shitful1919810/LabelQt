import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: root
    objectName: "imageReviewPage"
    required property var review
    required property var workspaces
    required property var controller
    signal importRequested()
    readonly property var session: review.session
    readonly property var feedback: session.feedback
    readonly property var pair: review.pair
    readonly property bool tablet: availableWidth >= 720 && availableHeight >= 410
    readonly property bool wide: tablet && session.sideBySide
    readonly property bool landscape: availableWidth >= 640 && availableHeight < 480
    readonly property bool needsSource: !session.loading && !session.hasBoth
    readonly property bool missingResult: session.hasOriginal && needsSource
    readonly property bool hasResult: session.hasResult
    readonly property bool canSwitch: !wide && session.hasOriginal && hasResult
    readonly property bool showOriginal: wide || !hasResult || (session.hasOriginal && pair.originalOnTop)
    readonly property bool showResult: wide || !showOriginal
    readonly property QtObject activeView: showOriginal ? pair.original : pair.result
    parent: Overlay.overlay
    width: parent.width
    height: parent.height
    // The overlay covers the entire window, outside ApplicationWindow's padded content.
    topPadding: parent.SafeArea.margins.top
    bottomPadding: parent.SafeArea.margins.bottom
    leftPadding: parent.SafeArea.margins.left
    rightPadding: parent.SafeArea.margins.right
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    onOpened: {
        contentItem.forceActiveFocus();
        if (!session.loading && session.pageCount === 0) sources.open();
        updateSizes();
    }
    onClosed: {
        intake.close();
        reportSheet.close();
        issues.close();
        sources.close();
        pairing.close();
        pages.close();
        filter.close();
        review.clear();
    }
    onWidthChanged: if (feedback && feedback.marking) feedback.cancel()
    onWideChanged: {
        pair.setPeeking(false);
        if (feedback && feedback.marking) feedback.cancel();
    }
    background: Rectangle {
        color: root.palette.window
    }

    function updateSizes() {
        if (visible)
            pair.setImageSizes(original.decodedSize, result.decodedSize, Qt.size(original.width, original.height));
    }
    Connections {
        target: Qt.application
        function onStateChanged(state) {
            if (state !== Qt.ApplicationActive) {
                root.pair.setPeeking(false);
                if (root.feedback.marking) root.feedback.cancel();
            }
        }
    }

    Connections {
        target: root.session
        function onCurrentChanged() {
            Qt.callLater(root.updateSizes)
        }
    }
    component ChooseSource: PrimaryButton {
        objectName: "reviewChooseSource"
        text: root.session.pageCount === 0 ? qsTranslate("ReviewSources", "Image sources")
            : root.missingResult ? qsTr("Add result images") : qsTr("Add original images")
        icon.source: "qrc:/icons/folder-open.svg"
        onClicked: sources.chooseMissing()
    }

    component ReviewCanvas: ProjectCanvas {
        width: parent.width
        height: Math.max(0, parent.height - y)
        pageIndex: root.session.index
        pageCount: root.session.pageCount
        previousPage: root.session.previousIndex
        nextPage: root.session.nextIndex
        swipeEnabled: !root.feedback.marking && !root.session.loading && root.pair.originalPinned === root.pair.originalOnTop
        onPageRequested: index => root.session.navigate(index)
        onDecodedSizeChanged: Qt.callLater(root.updateSizes)
    }

    ReviewIntakeSheet {
        id: intake
        objectName: "reviewRevision"
        intake: root.session.intake
    }
    ReviewReportSheet {
        id: reportSheet
        objectName: "reviewReportSheet"
        review: root.review
        controller: root.controller
    }
    ReviewIssues {
        onReportRequested: reportSheet.start()
        id: issues
        objectName: "reviewIssuesPanel"
        session: root.session
        review: root.review
        controller: root.controller
    }
    ReviewSources {
        id: sources
        objectName: "reviewSources"
        review: root.review
        workspaces: root.workspaces
        controller: root.controller
        onImportRequested: root.importRequested()
    }
    ReviewPairing {
        id: pairing
        objectName: "reviewPairing"
        session: root.session
    }
    ReviewPageList {
        id: pages
        objectName: "reviewPages"
        session: root.session
    }
    contentItem: ColumnLayout {
        spacing: 0
        Keys.onBackPressed: event => {
            if (root.feedback.marking) root.feedback.cancel();
            else root.close();
            event.accepted = true;
        }
        GridLayout {
            columns: root.landscape || root.tablet ? 2 : 1
            rowSpacing: 0
            columnSpacing: 0
            Layout.fillWidth: true
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 300
                spacing: 0
                IconButton {
                    objectName: "reviewBack"
                    iconName: "chevron-left"
                    text: qsTr("Back")
                    onClicked: root.close()
                }
                Label {
                    text: qsTranslate("ImageReviewWindow", "Image review")
                    font.bold: true
                    font.pixelSize: 18
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
                IconButton {
                    objectName: "reviewIssues"
                    iconName: "messages-square"
                    visible: root.session.hasBoth
                    text: qsTranslate("ReviewIssuePanel","Issues (%1)").arg(root.feedback.issues.length)
                    onClicked: issues.showList()
                }
                IconButton {
                    objectName: "reviewSplit"
                    visible: root.tablet
                    iconName: "columns-2"
                    text: qsTranslate("ImageReviewWindow", "Side by side")
                    checked: root.wide
                    icon.color: checked ? palette.highlight : palette.buttonText
                    onClicked: root.session.sideBySide = !root.session.sideBySide
                }
                IconButton {
                    objectName: "reviewSync"
                    iconName: checked ? "link-2" : "unlink-2"
                    text: qsTr("Sync pan and zoom")
                    display: root.availableWidth >= 460 && !root.landscape && (!root.tablet || root.availableWidth >= 960) ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
                    Layout.preferredWidth: display === AbstractButton.IconOnly ? 48 : Math.min(196, contentItem.implicitWidth + 26)
                    checked: root.pair.linked
                    enabled: root.pair.ready
                    icon.color: checked ? palette.highlight : palette.buttonText
                    ToolTip.visible: hovered || pressed
                    onClicked: root.pair.setLinkedFrom(!checked, root.activeView)
                }
                IconButton {
                    objectName: "reviewFit"
                    iconName: "chevrons-left-right"
                    text: qsTranslate("ImageReviewWindow", "Fit width")
                    onClicked: {
                        const size = Qt.size(original.width, original.height);
                        if (root.wide)
                            root.pair.fitWidth(size);
                        else
                            root.pair.fitView(root.activeView, size);
                    }
                }
            }
            RowLayout {
                id: navigation
                Layout.fillWidth: true
                Layout.preferredWidth: 320
                spacing: 0
                IconButton {
                    objectName: "reviewSourcesButton"
                    text: qsTranslate("ReviewSources", "Image sources")
                    iconName: "folder-open"
                    onClicked: sources.open()
                }
                Item { Layout.fillWidth: true }
                IconButton {
                    iconName: "chevron-left"
                    text: qsTr("Previous pair")
                    enabled: root.session.previousIndex >= 0
                    onClicked: root.session.navigate(root.session.previousIndex)
                }
                ToolButton {
                    objectName: "reviewResultPage"
                    Layout.fillWidth: true
                    Layout.maximumWidth: 200
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 110
                    Layout.minimumHeight: 48
                    text: root.session.recheckOnly ? qsTranslate("ReviewPageSidebar", "Recheck (%1)").arg(root.session.recheckCount)
                                                   : (root.session.index + 1) + " / " + root.session.pageCount
                    font.bold: true
                    icon.source: "qrc:/icons/list.svg"
                    display: root.session.recheckOnly || root.availableWidth < 308 || root.session.pageCount >= 1000 ? AbstractButton.TextOnly : AbstractButton.TextBesideIcon
                    icon.width: 17
                    icon.height: 17
                    enabled: root.session.pageCount > 0
                    onClicked: pages.open()
                }
                IconButton {
                    iconName: "chevron-right"
                    text: qsTr("Next pair")
                    enabled: root.session.nextIndex >= 0
                    onClicked: root.session.navigate(root.session.nextIndex)
                }
                Item { Layout.fillWidth: true }
                IconButton {
                    objectName: "reviewPairButton"
                    iconName: root.session.loading ? "x" : "files"
                    display: root.session.loading ? AbstractButton.IconOnly
                             : navigation.width >= 360 ? AbstractButton.TextBesideIcon : AbstractButton.TextOnly
                    Layout.preferredWidth: root.session.loading ? 48 : Math.max(48, contentItem.implicitWidth + 16)
                    font.bold: true
                    ToolTip.visible: hovered || pressed
                    text: root.session.loading ? qsTranslate("ImageReviewWindow","Cancel scan") : qsTranslate("ImageReviewWindow","Pairing")
                    enabled: root.session.loading || root.session.hasBoth
                    onClicked: root.session.loading ? root.session.cancel() : pairing.open()
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            color: root.palette.mid
            opacity: 0.55
            implicitHeight: 1
        }
        ProgressBar {
            Layout.fillWidth: true
            indeterminate: true
            visible: root.session.loading || root.controller.busy
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            visible: text.length > 0
            maximumLineCount: 3
            elide: Text.ElideRight
            text: root.session.error || (root.pair.ready && !root.pair.similarAspect ? qsTranslate("ImageReviewWindow", "Different aspect ratios") : "")
            wrapMode: Text.Wrap
        }
        ChooseSource {
            visible: !root.wide && root.needsSource
            Layout.fillWidth: true
            Layout.maximumWidth: 420
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.alignment: Qt.AlignHCenter
        }
        Item {
            id: panes
            enabled: !filter.visible && !sources.visible && !pairing.visible && !pages.visible
                     && !issues.visible && !intake.visible && !reportSheet.visible
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 1
            Layout.minimumHeight: 0
            readonly property real paneWidth: root.wide ? (width - 1) / 2 : width
            component Caption: ToolButton {
                id: caption
                required property bool original
                readonly property string fileName: original ? root.session.originalName : root.session.resultName
                width: parent.width
                height: root.canSwitch ? 48 : 36
                objectName: original ? "reviewOriginalCaption" : "reviewResultCaption"
                enabled: root.canSwitch
                opacity: 1
                leftPadding: 10
                rightPadding: 12
                text: original ? qsTr("Show result") : qsTr("Show original")
                onClicked: root.pair.originalPinned = !original
                background: Rectangle {
                    color: caption.down ? root.palette.mid : root.palette.alternateBase
                }
                contentItem: RowLayout {
                    spacing: 9
                    Label {
                        text: caption.original ? qsTranslate("ReviewSources", "A  Original") : qsTranslate("ReviewSources", "B  Result")
                        font.bold: true
                        color: root.palette.windowText
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: caption.fileName || "-"
                        textFormat: Text.PlainText
                        color: root.palette.windowText
                        elide: Text.ElideMiddle
                    }
                    Label {
                        visible: caption.fileName.length > 0
                        color: root.palette.windowText
                        opacity: 0.75
                        text: Math.round(100 * (caption.original ? root.pair.original.zoom : root.pair.result.zoom)) + "%"
                    }
                    ToolButton {
                        objectName: caption.original ? "reviewSwitch" : "reviewSwitchToOriginal"
                        visible: root.canSwitch
                        Accessible.name: caption.text
                        Layout.maximumHeight: caption.height
                        padding: 0
                        text: caption.original ? "B" : "A"
                        icon.source: "qrc:/icons/arrow-left-right.svg"
                        icon.width: 16
                        icon.height: 16
                        icon.color: root.palette.highlight
                        font.bold: true
                        onClicked: caption.click()
                    }
                }
            }
            Item {
                visible: root.showOriginal
                width: panes.paneWidth
                height: panes.height
                Caption {
                    id: captionA
                    original: true
                }
                ReviewCanvas {
                    id: original
                    y: captionA.height
                    objectName: "reviewOriginal"
                    visible: root.session.hasOriginal
                    sharedView: root.pair.original
                    imageSource: root.session.originalSource
                    labelModel: root.review.labels
                    selectedLabel: root.pair.selectedKey
                    onLabelTapped: key => root.pair.select(key)
                }
            }
            Item {
                x: root.wide ? width + 1 : 0
                visible: root.showResult
                width: panes.paneWidth
                height: panes.height
                Caption {
                    id: captionB
                    original: false
                }
                ReviewCanvas {
                    id: result
                    y: captionB.height
                    objectName: "reviewResult"
                    sharedView: root.pair.result
                    visible: root.hasResult
                    imageSource: root.session.resultSource
                    regionMode: root.feedback.marking
                    onRegionChosen: region => root.feedback.select(region)
                    Repeater {
                        model: root.feedback.markers
                        delegate: Rectangle {
                            required property var modelData
                            readonly property rect area: modelData.region
                            readonly property bool point: area.width === 0
                            x: result.picture.x + area.x * result.picture.width - (point ? 10 : 0)
                            y: result.picture.y + area.y * result.picture.height - (point ? 10 : 0)
                            width: point ? 20 : area.width * result.picture.width
                            height: point ? 20 : area.height * result.picture.height
                            color: "transparent"
                            radius: point ? 10 : 0
                            border.color: "#d9520c"
                            border.width: 2
                            Label {
                                visible: parent.x < result.width && parent.x + parent.width > 0
                                         && parent.y < result.height && parent.y + parent.height > 0
                                x: Math.max(-parent.x, Math.min(0, result.width - parent.x - width))
                                y: parent.y < 26 ? Math.min(parent.height, result.height - parent.y - height) : -26
                                text: parent.modelData.number
                                color: "white"
                                horizontalAlignment: Text.AlignHCenter
                                width: Math.max(26, implicitWidth + 8)
                                height: 26
                                verticalAlignment: Text.AlignVCenter
                                background: Rectangle { color: "#c64609"; radius: 3 }
                                TapHandler {
                                    enabled: !result.regionMode
                                    margin: 10
                                    onTapped: root.feedback.open(parent.parent.modelData.number)
                                }
                            }
                        }
                    }
                }
            }
            ChooseSource {
                objectName: "reviewChooseSourceWide"
                visible: root.wide && root.needsSource
                anchors.verticalCenter: parent.verticalCenter
                x: (root.missingResult ? panes.paneWidth + 1 : 0) + (panes.paneWidth - width) / 2
            }
            Frame {
                anchors.bottom: panes.bottom
                x: (panes.paneWidth - width) / 2
                width: Math.min(440, panes.paneWidth - 16)
                height: Math.min(panes.height * 0.4, translation.implicitHeight + topPadding + bottomPadding)
                visible: root.showOriginal && root.pair.row >= 0
                background: Rectangle {
                    color: root.palette.window
                    opacity: 0.95
                    radius: 4
                }
                contentItem: ScrollView {
                    id: scroll
                    contentWidth: availableWidth
                    clip: true
                    Label {
                        id: translation
                        width: scroll.availableWidth
                        text: "#" + (root.pair.row + 1) + "  " + root.pair.selectedText
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            visible: actions.visible
            color: root.palette.mid
            opacity: 0.55
            implicitHeight: 1
        }
        ReviewActionBar {
            id: actions
            objectName: "reviewActionBar"
            session: root.session
            pair: root.pair
            wide: root.wide
            canSwitch: root.canSwitch
            visible: root.session.hasBoth || canSwitch || hasLabels || choosing || root.session.pageCount > 1
            originalViewport: Qt.size(original.width, original.height)
            originalReady: original.decodedSize.width > 0
            Layout.fillWidth: true
            Layout.maximumWidth: 660
            Layout.alignment: Qt.AlignHCenter
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            Layout.fillHeight: false
            Layout.preferredHeight: root.landscape ? 48 : 64
            onPin: original => root.pair.originalPinned = original
            onHold: pressed => root.pair.setPeeking(pressed)
            onFilterRequested: filter.open()
        }
    }
    ScrollDialog {
        id: filter
        objectName: "reviewFilter"
        parent: Overlay.overlay
        modal: true
        title: qsTranslate("Main", "Groups")
        width: Math.min(safeWidth - 32, 400)
        standardButtons: Dialog.Close
        Repeater {
            model: root.pair.groups
            delegate: CheckDelegate {
                required property int index
                required property string modelData
                objectName: "reviewGroup" + index
                text: modelData
                Layout.fillWidth: true
                checked: root.pair.visibleGroups.includes(modelData)
                onClicked: {
                    const selected = root.pair.visibleGroups.slice();
                    if (checked)
                        selected.push(modelData);
                    else
                        selected.splice(selected.indexOf(modelData), 1);
                    root.pair.setFilter(selected);
                }
            }
        }
    }
}
