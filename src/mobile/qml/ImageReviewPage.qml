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
    readonly property bool wide: availableWidth >= 840 && availableHeight >= 480
    readonly property bool landscape: availableWidth >= 640 && availableHeight < 480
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
        if (!session.loading && session.rows.length === 0) sources.open();
        updateSizes();
    }
    onClosed: {
        sources.close();
        pairing.close();
        filter.close();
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
    contentItem: ColumnLayout {
        spacing: 0
        Keys.onBackPressed: event => {
            root.close();
            event.accepted = true;
        }
        GridLayout {
            columns: root.landscape ? 2 : 1
            rowSpacing: 0
            Layout.fillWidth: true
            RowLayout {
                id: tools
                spacing: 0
                Layout.fillWidth: true
                IconButton {
                    id: back
                    objectName: "reviewBack"
                    iconName: "chevron-left"
                    text: qsTr("Back")
                    onClicked: root.close()
                }
                Label {
                    id: heading
                    text: qsTranslate("ImageReviewWindow", "Image review")
                    visible: !root.landscape && tools.width >= back.implicitWidth + implicitWidth + sync.implicitWidth + fit.implicitWidth
                    font.bold: true
                    Layout.fillWidth: true
                }
                CheckBox {
                    id: sync
                    objectName: "reviewSync"
                    Layout.fillWidth: !heading.visible
                    Layout.minimumWidth: 0
                    text: qsTr("Sync pan and zoom")
                    checked: root.pair.linked
                    enabled: root.pair.ready
                    onClicked: root.pair.setLinkedFrom(checked, root.activeView)
                }
                IconButton {
                    id: fit
                    objectName: "reviewFit"
                    iconName: "maximize"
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
                Layout.preferredWidth: root.landscape ? root.availableWidth * 0.6 : -1
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                spacing: 0
                IconButton {
                    objectName: "reviewSourcesButton"
                    text: qsTranslate("ReviewSources", "Image sources")
                    iconName: "menu"
                    onClicked: sources.open()
                }
                IconButton {
                    iconName: "chevron-left"
                    text: qsTr("Previous pair")
                    enabled: root.session.index > 0
                    onClicked: root.session.navigate(root.session.index - 1)
                }
                ComboBox {
                    id: page
                    objectName: "reviewResultPage"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.minimumWidth: 0
                    model: root.session.rows
                    currentIndex: root.session.index
                    displayText: count ? (currentIndex + 1) + "/" + count : "-"
                    popup.width: root.availableWidth - 16
                    popup.x: -page.mapToItem(root.contentItem,0,0).x + 8
                    onActivated: root.session.navigate(currentIndex)
                }
                IconButton {
                    iconName: "chevron-right"
                    text: qsTr("Next pair")
                    enabled: root.session.index + 1 < page.count
                    onClicked: root.session.navigate(root.session.index + 1)
                }
                IconButton {
                    iconName: root.session.loading ? "x" : "ellipsis"
                    text: root.session.loading ? qsTranslate("ImageReviewWindow","Cancel scan") : qsTranslate("ImageReviewWindow","Pairing")
                    enabled: root.session.loading || root.session.hasBoth
                    onClicked: root.session.loading ? root.session.cancel() : pairing.open()
                }
            }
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
            enabled: !filter.visible && !sources.visible && !pairing.visible && !page.popup.visible
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            readonly property real paneWidth: root.wide ? (width - 1) / 2 : width
            component Caption: RowLayout {
                id: caption
                required property bool original
                readonly property string fileName: original ? root.session.originalName : root.session.resultName
                width: parent.width
                spacing: 8
                Label {
                    Layout.leftMargin: 12
                    text: caption.original ? qsTranslate("ReviewSources", "A  Original") : qsTranslate("ReviewSources", "B  Result")
                    font.bold: true
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: caption.fileName || "-"
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    horizontalAlignment: Text.AlignHCenter
                }
                Label {
                    Layout.rightMargin: 12
                    visible: caption.fileName.length > 0
                    text: Math.round(100 * (caption.original ? root.pair.original.zoom : root.pair.result.zoom)) + "%"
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
        ComboBox {
            objectName: "reviewLabelSource"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            model: root.session.labelSources
            visible: count > 1
            currentIndex: root.session.labelSource
            displayText: currentIndex < 0 ? qsTranslate("ImageReviewWindow", "Choose label TXT") : currentText
            onActivated: index => {
                root.session.selectLabelSource(index);
                root.pinned = !root.wide && root.session.hasOriginal;
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: root.landscape ? 2 : 1
            rowSpacing: 0
            RowLayout {
                visible: !root.wide && root.hasResult && root.session.hasOriginal
                Layout.fillWidth: true
                Button {
                    objectName: "reviewSwitch"
                    text: root.pinned ? qsTr("Show result") : qsTr("Show original")
                    Layout.fillWidth: true
                    onClicked: root.pinned = !root.pinned
                }
                Button {
                    objectName: "reviewHold"
                    text: qsTr("Hold for original")
                    enabled: !root.pinned
                    Layout.fillWidth: true
                    onPressedChanged: root.peek = pressed
                }
            }
            RowLayout {
                spacing: 0
                Layout.fillWidth: true
                visible: root.session.hasOriginal && root.pair.groups.length > 0
                CheckBox {
                    objectName: "reviewShowLabels"
                    text: qsTranslate("ImageReviewWindow", "Show labels")
                    checked: root.pair.showLabels
                    enabled: root.pair.groups.length > 0 && original.decodedSize.width > 0
                    onClicked: {
                        root.pair.showLabels = checked;
                        if (checked && !root.wide)
                            root.pinned = true;
                    }
                }
                Button {
                    objectName: "reviewGroups"
                    visible: root.pair.showLabels
                    text: qsTranslate("Main", "Groups")
                    flat: true
                    onClicked: filter.open()
                }
                Item {
                    Layout.fillWidth: true
                }
                IconButton {
                    visible: root.pair.showLabels
                    iconName: "chevron-left"
                    text: qsTranslate("ImageReviewWindow", "Previous label")
                    enabled: root.pair.row > 0
                    onClicked: root.pair.locate(root.pair.row - 1)
                }
                Label {
                    visible: root.pair.showLabels
                    text: (root.pair.row + 1) + "/" + root.pair.count
                }
                IconButton {
                    objectName: "reviewNextLabel"
                    visible: root.pair.showLabels
                    iconName: "chevron-right"
                    text: qsTranslate("ImageReviewWindow", "Next label")
                    enabled: root.pair.row + 1 < root.pair.count
                    onClicked: {
                        root.pinned = !root.wide;
                        root.pair.locate(root.pair.row + 1);
                    }
                }
            }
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
