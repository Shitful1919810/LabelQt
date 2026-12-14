pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SubmitDialog {
    id: root
    required property var review
    required property var controller
    readonly property var report: review.session.report
    readonly property bool busy: report.busy || controller.reportExporting
    property bool sending: false
    property bool confirmGaps: false
    property int categories: -1
    parent: Overlay.overlay
    sheet: true
    modal: true
    focus: true
    readonly property bool compact: safeHeight < 420
    width: Math.min(compact ? 660 : 480, safeWidth - (bottomAligned ? 0 : 24))
    // Do not move the filters under the finger when the last matching issue disappears.
    height: Math.max(0, Math.min(840, safeHeight - (compact ? 12 : 32)))
    topInset: 0
    bottomInset: 0
    topPadding: compact ? 4 : 12
    bottomPadding: compact ? 0 : 8
    title: compact ? "" : qsTr("Share review PDF")

    function start() {
        controller.clearMessage();
        report.reset();
        subject.model = [];
        categories = -1;
        scope.currentIndex = 0;
        range.clear();
        unresolved.checked = true;
        resolved.checked = true;
        layoutChoice.currentIndex = report.preferAnnotated() ? 0 : 1;
        overview.checked = false;
        original.checked = false;
        name.text = "image-review.pdf";
        confirmGaps = false;
        sending = false;
        applyFilter();
        open();
    }

    function applyFilter() {
        confirmGaps = false;
        report.filter(scope.currentIndex, range.text, categories,
                      Number(unresolved.checked) + 2 * Number(resolved.checked),
                      overview.checked, original.checked, layoutChoice.currentIndex === 0);
        const previous = subject.currentText;
        subject.model = report.subjects;
        subject.currentIndex = subject.count ? Math.max(0, subject.find(previous, Qt.MatchExactly)) : -1;
        loadLabels();
    }

    function loadLabels() {
        label.model = report.translations(subject.currentIndex);
        label.currentIndex = report.selection(subject.currentIndex);
        preview.text = report.preview(subject.currentIndex);
    }

    function send() {
        sending = review.shareReport(name.text, confirmGaps);
        confirmGaps = false;
    }

    onSubmitRequested: {
        Qt.inputMethod.commit();
        Qt.inputMethod.hide();
        if (busy) return;
        if (confirmGaps) send();
        else report.prepare();
    }
    onAboutToHide: {
        report.cancel();
        if (sending) controller.cancelReportExport();
    }
    onClosed: {
        sending = false;
        report.discard();
    }
    Connections {
        target: root.report
        function onInvalidated() { root.close() }
        function onReady() {
            if (!root.visible) return;
            if (root.report.warnings.length) root.confirmGaps = true;
            else root.send();
        }
    }
    Connections {
        target: root.controller
        function onChanged() {
            if (root.sending && !root.controller.reportExporting) {
                root.sending = false;
                if (root.controller.lastExportIsReview) root.accept();
            }
        }
    }
    component Heading: Label {
        Layout.fillWidth: true
        Layout.topMargin: 6
        font.bold: true
        wrapMode: Text.Wrap
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: !root.confirmGaps
        enabled: !root.busy
        spacing: 4
        GridLayout {
            Layout.fillWidth: true
            columns: root.compact && width > 460 ? 2 : 1
            TextField {
                id: name
                objectName: "reviewPdfName"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                selectByMouse: true
                Accessible.name: qsTr("Share review PDF")
            }
            ComboBox {
                id: layoutChoice
                objectName: "reviewReportLayout"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Accessible.name: qsTranslate("ReviewReportDialog", "Report layout")
                model: [qsTranslate("ReviewReportDialog", "Annotated pages"),
                        qsTranslate("ReviewReportDialog", "Issue details")]
                onActivated: root.applyFilter()
            }
            ComboBox {
                id: scope
                objectName: "reportScope"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                model: [qsTranslate("labelqt::services::ReviewReport","All pages"),
                        qsTranslate("ReviewReportDialog","Current page"),
                        qsTranslate("ReviewReportDialog","Page range")]
                onActivated: root.applyFilter()
            }
        }
        TextField {
            id: range
            Layout.fillWidth: true
            visible: scope.currentIndex === 2
            placeholderText: "1, 3-5, 8"
            maximumLength: 256
            onTextEdited: root.applyFilter()
        }
        RowLayout {
            Layout.fillWidth: true
            CheckBox {
                id: unresolved
                objectName: "reportUnresolved"
                Layout.fillWidth: true
                text: qsTranslate("labelqt::services::ReviewFeedback","Open")
                onToggled: root.applyFilter()
            }
            CheckBox {
                id: resolved
                Layout.fillWidth: true
                text: qsTranslate("labelqt::services::ReviewFeedback","Resolved")
                onToggled: root.applyFilter()
            }
        }
        Heading { text: qsTranslate("ReviewReportDialog","Categories") }
        GridLayout {
            Layout.fillWidth: true
            columns: width > 570 ? 3 : width >= 300 ? 2 : 1
            columnSpacing: 0
            rowSpacing: 0
            Repeater {
                model: root.review.session.feedback.categories
                delegate: CheckBox {
                    required property int index
                    required property string modelData
                    Layout.fillWidth: true
                    text: modelData
                    checked: (root.categories & (1 << index)) !== 0
                    onToggled: {
                        root.categories ^= 1 << index;
                        root.applyFilter();
                    }
                }
            }
        }
        Heading { text: qsTranslate("ReviewReportDialog","Attachments") }
        CheckBox {
            id: overview
            visible: layoutChoice.currentIndex === 1
            text: qsTranslate("ReviewReportDialog","Page overview")
            onToggled: root.applyFilter()
        }
        CheckBox {
            id: original
            Layout.fillWidth: true
            text: qsTranslate("ReviewReportDialog","Original images (A)")
            onToggled: root.applyFilter()
        }
        ColumnLayout {
            visible: subject.count > 0
            Layout.fillWidth: true
            Heading { text: qsTranslate("ReviewReportDialog","Translations (%1)").arg(root.report.attached) }
            ComboBox {
                id: subject
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                objectName: "reportSubject"
                onActivated: root.loadLabels()
            }
            ComboBox {
                id: label
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                enabled: count > 1
                objectName: "reportTranslation"
                onActivated: {
                    root.report.select(subject.currentIndex, currentIndex);
                    preview.text = root.report.preview(subject.currentIndex);
                }
            }
            Label {
                Layout.fillWidth: true
                visible: label.currentIndex > 0
                textFormat: Text.PlainText
                id: preview
                wrapMode: Text.Wrap
            }
        }
    }
    Heading {
        visible: root.confirmGaps
        text: qsTranslate("ReviewReportDialog","Some evidence is unavailable. Use placeholders?")
    }
    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(contentHeight, root.safeHeight * 0.38)
        visible: root.confirmGaps
        clip: true
        spacing: 6
        model: root.confirmGaps ? root.report.warnings : []
        ScrollBar.vertical: ScrollBar {}
        delegate: Label {
            required property string modelData
            width: ListView.view.width
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: modelData
        }
    }

    footer: ColumnLayout {
        Label {
            Layout.fillWidth: true
            maximumLineCount: 3
            elide: Text.ElideRight
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            font.bold: true
            text: root.busy ? qsTranslate("ReviewReportDialog","Preparing report...")
                 : root.report.error || root.controller.message || root.report.summary
        }
        DialogButtonBox {
            Layout.fillWidth: true
            Button {
                text: root.confirmGaps ? qsTranslate("ReviewIssuePanel","Back") : qsTranslate("ReviewIssuePanel","Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    if (root.confirmGaps) root.confirmGaps = false;
                    else root.reject();
                }
            }
            PrimaryButton {
                objectName: "shareReviewReport"
                text: root.confirmGaps ? qsTr("Continue") : qsTr("Share PDF")
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                enabled: !root.busy && !root.controller.busy && root.report.count > 0 && name.text.trim().length > 0
                onClicked: root.submitRequested()
            }
        }
    }
}
