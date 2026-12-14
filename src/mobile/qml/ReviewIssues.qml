pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

ScrollDialog {
    id: root
    required property var session
    required property var review
    required property var controller
    readonly property var feedback: session.feedback
    signal reportRequested()
    // Reserve the initial rows while undo/redo changes the model beneath the toolbar.
    property int listRows: 1
    property int number: -1
    property bool missing: false
    property bool previewing: false
    readonly property bool editing: number >= 0 && !previewing
    parent: Overlay.overlay
    sheet: true
    modal: true
    focus: true
    title: number < 0 ? qsTranslate("ReviewIssuePanel", "Issues (%1)").arg(feedback.issues.length)
         : previewing ? qsTranslate("ReviewIssuePanel", "Preview feedback")
         : number ? "#" + number : qsTranslate("ReviewIssuePanel", "New issue")
    function showList() {
        feedback.cancel();
        number = -1;
        listRows = Math.max(1, feedback.issues.length);
        previewing = false;
        open();
    }
    function submit(save) {
        Qt.inputMethod.commit();
        Qt.inputMethod.hide();
        return save ? feedback.save(category.currentIndex, note.text, resolved.checked)
                    : feedback.render(category.currentIndex, note.text, resolved.checked, reference.visible && reference.checked);
    }
    onAboutToHide: if (note.activeFocus) Qt.inputMethod.hide()
    onClosed: {
        const wasEditing = number >= 0;
        number = -1;
        if (wasEditing) feedback.cancel();
    }
    Connections {
        target: root.feedback
        function onEditRequested(id, type, text, done) {
            root.number = id;
            root.previewing = false;
            root.missing = type === root.feedback.missingCategory;
            category.currentIndex = type;
            note.text = text;
            resolved.checked = done;
            reference.checked = false;
            root.open();
        }
        function onRedrawing() {
            root.number = -1;
            root.close();
        }
        function onDismissed() {
            if (root.number >= 0) root.close();
        }
        function onPreviewChanged() {
            root.previewing = root.feedback.preview.toString().length > 0;
        }
    }

    RowLayout {
        visible: root.number < 0
        Layout.fillWidth: true
        Label {
            text: root.session.summary
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
        IconButton {
            objectName: "undoReviewEdit"
            iconName: "undo-2"
            text: qsTranslate("ImageReviewWindow", "Undo review edit")
            enabled: root.session.canUndo
            onClicked: root.session.undo()
        }
        IconButton {
            objectName: "redoReviewEdit"
            iconName: "redo-2"
            text: qsTranslate("ImageReviewWindow", "Redo review edit")
            enabled: root.session.canRedo
            onClicked: root.session.redo()
        }
    }
    Button {
        objectName: "openReviewReport"
        visible: root.number < 0
        Layout.fillWidth: true
        text: qsTranslate("ReviewReportSheet", "Share review PDF")
        icon.source: "qrc:/icons/file-text.svg"
        enabled: root.feedback.issues.length > 0 && !root.controller.busy && !root.session.loading
        onClicked: root.reportRequested()
    }
    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(350, root.safeHeight * 0.45, root.listRows * 68)
        visible: root.number < 0
        ScrollBar.vertical: ScrollBar {}
        Label {
            anchors.centerIn: parent
            visible: parent.count === 0
            text: qsTranslate("ReviewIssuePanel", "No issues yet")
        }
        model: root.number < 0 ? root.feedback.issues : []
        clip: true
        delegate: ItemDelegate {
            id: entry
            required property var modelData
            width: ListView.view.width
            height: 68
            contentItem: Column {
                Label {
                    width: parent.width
                    text: entry.modelData.caption
                    elide: Text.ElideRight
                    font.bold: true
                }
                Label {
                    width: parent.width
                    maximumLineCount: 2
                    text: entry.modelData.name + "  " + entry.modelData.note
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: root.palette.placeholderText
                }
            }
            onClicked: root.feedback.open(modelData.number)
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        visible: root.editing
        enabled: !root.feedback.busy
        RowLayout {
            Layout.fillWidth: true
            ComboBox {
                id: category
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                Layout.fillWidth: true
                model: root.feedback.categories.slice(0, root.feedback.missingCategory + Number(root.missing))
                enabled: !root.missing
            }
            IconButton {
                visible: !root.missing
                text: qsTranslate("ReviewIssuePanel","Redraw")
                iconName: "square-dashed-mouse-pointer"
                onClicked: {
                    Qt.inputMethod.commit();
                    Qt.inputMethod.hide();
                    root.feedback.redraw(category.currentIndex, note.text, resolved.checked);
                }
            }
            IconButton {
                visible: root.number > 0
                text: qsTranslate("ReviewIssuePanel", "Delete issue")
                iconName: "trash-2"
                onClicked: root.feedback.remove()
            }
        }
        TextArea {
            id: note
            objectName: "reviewNote"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.minimumHeight: 76
            placeholderText: qsTranslate("ReviewIssuePanel", "Note (optional, 240 characters)")
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
        }
        CheckBox {
            id: resolved
            visible: root.number > 0
            text: qsTranslate("labelqt::services::ReviewFeedback","Resolved")
        }
        CheckBox {
            id: reference
            visible: !root.missing && root.review.pair.ready && root.review.pair.similarAspect
            text: qsTranslate("ReviewIssuePanel", "Include original crop")
        }
        Button {
            Layout.fillWidth: true
            objectName: "reviewRender"
            text: qsTranslate("ReviewIssuePanel", "Preview feedback")
            onClicked: root.submit(false)
        }
    }
    Image {
        visible: root.previewing
        source: root.feedback.preview
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.preferredHeight: Math.min(root.safeHeight * 0.42, 360)
        fillMode: Image.PreserveAspectFit
        cache: false
    }
    Button {
        visible: root.previewing
        enabled: !root.controller.busy
        Layout.fillWidth: true
        objectName: "reviewRecordAndShare"
        text: qsTr("Save issue and share")
        onClicked: {
            const saved = root.feedback.recordPreview();
            if (saved > 0) {
                root.number = saved;
                root.review.shareFeedback();
            }
        }
    }
    Label {
        Layout.fillWidth: true
        text: root.session.error || (root.previewing ? root.controller.message : "")
        textFormat: Text.PlainText
        visible: text.length > 0
        wrapMode: Text.Wrap
    }
    footer: DialogButtonBox {
        Button {
            objectName: "reviewPreviewBack"
            text: root.previewing ? qsTranslate("ReviewIssuePanel","Back") : qsTranslate("ReviewIssuePanel","Close")
            onClicked: {
                if (root.previewing) root.feedback.discardPreview();
                else root.close();
            }
        }
        Button {
            objectName: "reviewSaveIssue"
            visible: root.number >= 0
            enabled: !root.feedback.busy && !root.controller.busy
            text: root.previewing ? qsTr("Share image") : qsTranslate("ReviewIssuePanel","Save issue")
            onClicked: {
                if (root.previewing) root.review.shareFeedback();
                else root.submit(true);
            }
        }
    }
}
