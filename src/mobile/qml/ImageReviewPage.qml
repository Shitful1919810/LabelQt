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
    readonly property var pair: review.pair
    readonly property bool tablet: availableWidth >= 840 && availableHeight >= 480
    readonly property bool wide: tablet && !singlePane
    readonly property bool landscape: availableWidth >= 640 && availableHeight < 480
    property bool singlePane: false
    readonly property bool hasResult: session.hasResult
    property bool pinned: false
    property bool peek: false
    readonly property bool showOriginal: wide || !hasResult || (session.hasOriginal && (pinned || peek))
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
        sources.close();
        pairing.close();
        pages.close();
        filter.close();
        singlePane = false;
        pinned = peek = false;
        review.clear();
    }
    onWideChanged: peek = false
    onShowOriginalChanged: if (!showOriginal)
        pair.select("")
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
            if (state !== Qt.ApplicationActive)
                root.peek = false;
        }
    }

    Connections {
        target: root.session
        function onCurrentChanged() {
            root.pinned = root.peek = false
            Qt.callLater(root.updateSizes)
        }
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
            root.close();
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
                    objectName: "reviewSplit"
                    visible: root.tablet
                    iconName: "columns-2"
                    text: qsTranslate("ImageReviewWindow", "Side by side")
                    checked: root.wide
                    icon.color: checked ? palette.highlight : palette.buttonText
                    onClicked: root.singlePane = !root.singlePane
                }
                IconButton {
                    objectName: "reviewSync"
                    iconName: checked ? "link-2" : "unlink-2"
                    text: qsTr("Sync pan and zoom")
                    display: root.availableWidth >= 350 && !root.landscape ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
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
                    enabled: root.session.index > 0
                    onClicked: root.session.navigate(root.session.index - 1)
                }
                ToolButton {
                    objectName: "reviewResultPage"
                    Layout.fillWidth: true
                    Layout.maximumWidth: 156
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 110
                    Layout.minimumHeight: 48
                    text: (root.session.index + 1) + " / " + root.session.pageCount
                    font.bold: true
                    icon.source: "qrc:/icons/list.svg"
                    display: root.availableWidth < 308 || root.session.pageCount >= 1000 ? AbstractButton.TextOnly : AbstractButton.TextBesideIcon
                    icon.width: 17
                    icon.height: 17
                    enabled: root.session.pageCount > 0
                    onClicked: pages.open()
                }
                IconButton {
                    iconName: "chevron-right"
                    text: qsTr("Next pair")
                    enabled: root.session.index + 1 < root.session.pageCount
                    onClicked: root.session.navigate(root.session.index + 1)
                }
                Item { Layout.fillWidth: true }
                IconButton {
                    objectName: "reviewPairButton"
                    iconName: root.session.loading ? "x" : "ellipsis"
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
        Item {
            id: panes
            enabled: !filter.visible && !sources.visible && !pairing.visible && !pages.visible
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 1
            Layout.minimumHeight: 0
            readonly property real paneWidth: root.wide ? (width - 1) / 2 : width
            component Caption: ToolButton {
                id: caption
                required property bool original
                readonly property string fileName: original ? root.session.originalName : root.session.resultName
                readonly property bool canSwitch: !root.wide && root.session.hasOriginal && root.hasResult
                width: parent.width
                height: canSwitch ? 48 : 36
                objectName: original ? "reviewOriginalCaption" : "reviewResultCaption"
                enabled: canSwitch
                opacity: 1
                leftPadding: 10
                rightPadding: 12
                text: original ? qsTr("Show result") : qsTr("Show original")
                onClicked: root.pinned = !root.pinned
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
                        visible: caption.canSwitch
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
                ProjectCanvas {
                    id: original
                    y: captionA.height
                    objectName: "reviewOriginal"
                    width: parent.width
                    height: Math.max(0, parent.height - y)
                    visible: root.session.hasOriginal
                    sharedView: root.pair.original
                    imageSource: root.session.originalSource
                    labelModel: root.review.labels
                    selectedLabel: root.pair.selectedKey
                    onLabelTapped: key => root.pair.select(key)
                    onDecodedSizeChanged: Qt.callLater(root.updateSizes)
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
                ProjectCanvas {
                    id: result
                    y: captionB.height
                    objectName: "reviewResult"
                    width: parent.width
                    height: Math.max(0, parent.height - y)
                    sharedView: root.pair.result
                    visible: root.hasResult
                    imageSource: root.session.resultSource
                    onDecodedSizeChanged: Qt.callLater(root.updateSizes)
                }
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
            pinned: root.pinned
            visible: canSwitch || hasLabels || choosing || root.session.pageCount > 1 || !root.session.hasBoth
            originalViewport: Qt.size(original.width, original.height)
            originalReady: original.decodedSize.width > 0
            Layout.fillWidth: true
            Layout.maximumWidth: 660
            Layout.alignment: Qt.AlignHCenter
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            Layout.fillHeight: false
            Layout.preferredHeight: root.landscape ? 48 : 64
            onPin: original => root.pinned = original
            onHold: pressed => root.peek = pressed
            onSourcesRequested: sources.open()
            onFilterRequested: filter.open()
        }
    }
    ScrollDialog {
        id: filter
        objectName: "reviewFilter"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTranslate("Main", "Groups")
        width: Math.min(root.availableWidth - 32, 400)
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
