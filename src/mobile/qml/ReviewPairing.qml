pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ScrollDialog {
    id: root
    required property var session
    readonly property bool landscape: safeWidth >= 600 && safeHeight < 560
    readonly property int candidate: choices.currentIndex - 1
    readonly property string prompt: session.choosingOriginal ? qsTranslate("ImageReviewWindow", "Choose original")
                                                             : qsTranslate("ImageReviewWindow", "Choose result")
    readonly property bool canUnpair: session.hasOriginal && session.hasResult
    readonly property int limit: sequence.checked && sequence.enabled ? quantity.value : 1
    readonly property var preview: visible && choices.currentIndex >= 0
                                   ? session.pairingPreview(candidate, limit) : null
    readonly property bool canApply: !!preview && preview.rows.length > 0 && !session.loading
    readonly property color accent: Material.accentColor
    readonly property color warning: Material.theme === Material.Dark ? "#ffd18a" : "#875400"

    modal: true
    focus: true
    padding: 12
    topPadding: 4
    bottomPadding: 4
    width: Math.max(0, Math.min(landscape ? 920 : 500, safeWidth - (safeWidth < 500 ? 0 : 24)))
    height: Math.max(0, Math.min(landscape || session.pageCount <= 2 ? 520 : 790,
                               safeHeight - (safeHeight < 800 ? 0 : 24)))
    background: Rectangle { radius: 8; color: root.Material.dialogColor }
    title: qsTranslate("labelqt::services::ImageReviewSession", "Pair pages")
    signal submitRequested()
    onAboutToShow: {
        sequence.checked = false
        choices.model = [canUnpair ? qsTranslate("ImageReviewWindow", "Unpair") : prompt].concat(session.candidates.slice())
        choices.currentIndex = session.candidate + 1
        quantity.value = quantity.to
        settings.contentItem.contentY = 0
    }
    onClosed: {
        choices.model = []
        details.close()
    }
    onSubmitRequested: {
        Qt.inputMethod.commit()
        Qt.inputMethod.hide()
        if (canApply && session.assign(candidate, limit)) accept()
    }

    header: RowLayout {
        spacing: 0
        visible: root.safeHeight >= 240
        IconButton {
            iconName: "x"
            text: qsTranslate("ReviewIssuePanel", "Close")
            onClicked: root.reject()
        }
        Label {
            text: root.title
            Layout.fillWidth: true
            elide: Text.ElideRight
            font.pixelSize: 20
            font.bold: true
        }
        IconButton {
            iconName: "undo-2"
            text: qsTranslate("ImageReviewWindow", "Undo review edit")
            enabled: root.session.canUndo
            onClicked: { root.session.undo(); root.close() }
        }
        IconButton {
            iconName: "redo-2"
            text: qsTranslate("ImageReviewWindow", "Redo review edit")
            enabled: root.session.canRedo
            onClicked: { root.session.redo(); root.close() }
        }
    }

    contentItem: GridLayout {
        id: body
        columns: root.landscape ? 2 : 1
        columnSpacing: 14
        rowSpacing: 8

        ScrollView {
            id: settings
            Layout.fillWidth: true
            Layout.preferredWidth: root.landscape ? 300 : 1
            Layout.maximumWidth: root.landscape ? root.availableWidth * 0.46 : Infinity
            Layout.fillHeight: root.landscape
            Layout.preferredHeight: Math.min(form.implicitHeight, body.height * 0.55)
            Layout.minimumHeight: 0
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                id: form
                width: settings.availableWidth
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    id: thumbnails
                    readonly property real imageHeight: (root.landscape ? body.height : body.height * 0.55) - 128
                    visible: root.visible && imageHeight >= 50
                    Repeater {
                        model: 2
                        delegate: Rectangle {
                            id: thumb
                            required property int index
                            Layout.preferredWidth: 1
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.max(0, Math.min(160, thumbnails.imageHeight))
                            radius: 5
                            color: Qt.alpha(root.Material.foreground, 0.045)
                            Image {
                                id: picture
                                anchors.fill: parent
                                source: root.visible ? root.session.previewSource(thumb.index === 0, root.candidate) : ""
                                asynchronous: true
                                autoTransform: true
                                cache: false
                                fillMode: Image.PreserveAspectFit
                                sourceSize: Qt.size(384, 384)
                            }
                            Label {
                                anchors.centerIn: parent
                                width: parent.width - 8
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                visible: picture.status === Image.Null || picture.status === Image.Error
                                text: root.candidate < 0 && (thumb.index === 0) === root.session.choosingOriginal
                                      ? (thumb.index === 0 ? qsTr("Missing original") : qsTr("Missing result"))
                                      : qsTr("Unreadable")
                                color: root.warning
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    layoutDirection: root.session.choosingOriginal ? Qt.RightToLeft : Qt.LeftToRight
                    spacing: 10
                    Label {
                        id: fixedName
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        horizontalAlignment: Text.AlignHCenter
                        text: root.session.choosingOriginal ? root.session.resultName : root.session.originalName
                        textFormat: Text.PlainText
                        font.bold: true
                        elide: Text.ElideMiddle
                        TapHandler { onLongPressed: root.showNames(fixedName.text) }
                    }
                    ComboBox {
                        id: choices
                        objectName: "reviewCandidates"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 48
                        Accessible.name: root.prompt
                        leftPadding: 4
                        rightPadding: 26
                        contentItem: Label {
                            text: choices.displayText
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            color: root.accent
                            font.bold: true
                            verticalAlignment: Text.AlignVCenter
                            horizontalAlignment: Text.AlignHCenter
                        }
                        background: Rectangle {
                            color: Qt.alpha(root.accent, choices.down ? 0.14 : 0.06)
                            radius: 6
                        }
                        popup.width: settings.availableWidth
                        popup.x: -choices.x
                        delegate: ItemDelegate {
                            id: option
                            required property int index
                            required property string modelData
                            objectName: "reviewCandidate" + index
                            width: ListView.view.width
                            enabled: index > 0 || root.canUnpair
                            highlighted: choices.currentIndex === index
                            contentItem: Label {
                                text: option.modelData
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    visible: quantity.to > 1
                    CheckBox {
                        id: sequence
                        objectName: "reviewSequence"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        enabled: quantity.to > 1
                        text: qsTr("Pair in order")
                        contentItem: Label {
                            text: sequence.text
                            leftPadding: sequence.indicator.width + sequence.spacing
                            font.bold: true
                            wrapMode: Text.Wrap
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    SpinBox {
                        id: quantity
                        objectName: "reviewQuantity"
                        visible: sequence.enabled && sequence.checked
                        Layout.preferredHeight: 48
                        Layout.preferredWidth: Math.min(158, settings.availableWidth * 0.51)
                        from: 1
                        to: root.visible ? root.session.maximumCount(root.candidate) : 1
                        onToChanged: value = to
                        editable: true
                        live: true
                    }
                }
                Label {
                    visible: sequence.checked && sequence.enabled
                    Layout.fillWidth: true
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    opacity: 0.78
                    text: qsTr("Stop at the next manual pair.")
                }
            }
        }

        ReviewPairPreview {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            Layout.preferredHeight: 1
            preview: root.preview
            warning: root.warning
            onDetailsRequested: names => root.showNames(names)
        }
    }

    function showNames(names) {
        details.text = names
        details.open()
    }
    property ToolTip details: ToolTip {
        parent: root.contentItem
        objectName: "reviewPairDetails"
        x: 0
        y: Math.max(0, (parent.height - height) / 2)
        width: root.availableWidth
        timeout: 3500
        contentItem: Label {
            text: root.details.text
            textFormat: Text.PlainText
            color: root.details.Material.foreground
            wrapMode: Text.Wrap
        }
    }

    footer: ColumnLayout {
        spacing: 0
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.session.error
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: root.warning
            padding: 8
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 8
            Button {
                flat: true
                Layout.preferredWidth: Math.min(104, root.availableWidth * 0.36)
                text: qsTranslate("ReviewIssuePanel", "Cancel")
                onClicked: root.reject()
            }
            PrimaryButton {
                objectName: "submitDialogButton"
                Layout.fillWidth: true
                enabled: root.canApply
                text: root.canUnpair && root.candidate < 0 ? qsTranslate("ImageReviewWindow", "Unpair") : qsTr("Confirm pairing")
                onClicked: root.submitRequested()
            }
        }
    }
}
