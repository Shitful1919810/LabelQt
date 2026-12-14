import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var document
    required property var search
    required property var review
    required property var finishEditing
    signal roundRequested
    signal noteRequested
    signal editNoteRequested(var note)
    signal targetRequested(string pageKey, string labelKey)
    signal matchRequested(int row)
    property bool reviewing: false
    property bool canExport: false
    signal pdfRequested()
    property bool imageReviewEnabled: false
    signal imageReviewRequested()
    readonly property bool hasRound: review.roundState === "active" || review.roundState === "completed"
    function refreshChanges() {
        if (visible && reviewing && hasRound && resultsTab.currentIndex === 0 && !review.busy && finishEditing())
            review.calculateChanges()
    }
    onReviewingChanged: Qt.callLater(refreshChanges)
    onHasRoundChanged: if (initialized) Qt.callLater(refreshChanges)
    property bool initialized: false
    property var knownGroups: []
    Component.onCompleted: {
        syncGroups();
        initialized = true;
        updateQuery();
    }
    function syncGroups() {
        const names = document.groups;
        if (JSON.stringify(names) !== JSON.stringify(knownGroups))
            knownGroups = names;
    }
    Connections {
        target: root.document
        function onChanged() {
            root.syncGroups();
            Qt.callLater(root.updateQuery);
        }
    }

    function updateQuery() {
        if (!initialized)
            return;
        search.configure(query.text, matchCase.checked, scope.currentIndex, first.value - 1, last.value - 1, group.currentIndex <= 0, group.currentIndex > 0 ? [group.currentText] : []);
    }
    ScrollView {
        id: headerScroll
        padding: 8
        Layout.fillWidth: true
        Layout.preferredHeight: searchHeader.implicitHeight + topPadding + bottomPadding
        Layout.maximumHeight: Layout.preferredHeight
        Layout.fillHeight: true
        Layout.minimumHeight: 0
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            id: searchHeader
            width: headerScroll.availableWidth
            ColumnLayout {
                visible: !root.reviewing
                Layout.fillWidth: true
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    TextField {
                        id: query
                        objectName: "labelSearchInput"
                        Layout.fillWidth: true
                        placeholderText: qsTranslate("ProjectSearchPanel", "Find text")
                        selectByMouse: true
                        onTextChanged: if (!inputMethodComposing)
                            root.updateQuery()
                        onInputMethodComposingChanged: if (!inputMethodComposing)
                            root.updateQuery()
                    }
                    IconButton {
                        iconName: "x"
                        text: qsTr("Clear search")
                        enabled: query.text.length > 0
                        onClicked: query.clear()
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    ComboBox {
                        id: scope
                        objectName: "searchPageScope"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        model: [qsTranslate("ProjectSearchPanel", "Whole project"), qsTranslate("ProjectSearchPanel", "Current page"), qsTranslate("ProjectSearchPanel", "Page range")]
                        onActivated: root.updateQuery()
                    }
                    ComboBox {
                        id: group
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        model: [qsTranslate("ProjectSearchPanel", "All groups")].concat(root.knownGroups)
                        onActivated: root.updateQuery()
                        onModelChanged: {
                            currentIndex = 0;
                            if (query)
                                root.updateQuery();
                        }
                    }
                }
                RowLayout {
                    visible: scope.currentIndex === 2
                    Layout.fillWidth: true
                    SpinBox {
                        id: first
                        objectName: "searchFirstPage"
                        from: 1
                        to: Math.max(1, root.document.pageNames.length)
                        value: 1
                        Layout.fillWidth: true
                        onValueChanged: if (root.initialized) Qt.callLater(root.updateQuery)
                    }
                    Label {
                        text: "-"
                    }
                    SpinBox {
                        id: last
                        objectName: "searchLastPage"
                        from: first.value
                        to: first.to
                        value: to
                        Layout.fillWidth: true
                        onValueChanged: if (root.initialized) Qt.callLater(root.updateQuery)
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    CheckBox {
                        id: matchCase
                        text: qsTranslate("ProjectSearchPanel", "Match case")
                        onToggled: root.updateQuery()
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    IconButton {
                        iconName: "chevron-left"
                        text: qsTranslate("ProjectSearchPanel", "Previous match")
                        enabled: !root.search.busy && root.search.results.length > 0
                        onClicked: root.matchRequested(root.search.current < 0 ? root.search.results.length - 1 : (root.search.current - 1 + root.search.results.length) % root.search.results.length)
                    }
                    IconButton {
                        iconName: "chevron-right"
                        text: qsTranslate("ProjectSearchPanel", "Next match")
                        enabled: !root.search.busy && root.search.results.length > 0
                        onClicked: root.matchRequested((root.search.current + 1) % root.search.results.length)
                    }
                }
            }
            GridLayout {
                id: reviewActions
                visible: root.reviewing
                Layout.fillWidth: true
                readonly property bool compact: width < roundButton.implicitWidth + noteButton.implicitWidth
                    + reviewButton.implicitWidth + (root.hasRound ? 48 : 0) + 3 * columnSpacing
                columns: compact ? 2 : 4
                rowSpacing: 0
                Button {
                    id: roundButton
                    Layout.minimumWidth: 0
                    text: root.review.roundState === "active" ? qsTranslate("Main", "Finish review") : qsTranslate("Main", "Start review")
                    Layout.fillWidth: true
                    enabled: !root.review.busy && root.review.roundState !== "invalid"
                    onClicked: root.roundRequested()
                }
                Button {
                    id: noteButton
                    Layout.fillWidth: reviewActions.compact
                    Layout.minimumWidth: 0
                    text: qsTr("Add note")
                    enabled: root.review.roundState === "active"
                    onClicked: root.noteRequested()
                }
                Button {
                    id: reviewButton
                    objectName: "inspectionImageReview"
                    Layout.fillWidth: reviewActions.compact
                    Layout.minimumWidth: 0
                    Layout.columnSpan: reviewActions.compact && !root.hasRound ? 2 : 1
                    text: qsTranslate("ImageReviewWindow", "Image review")
                    icon.source: "qrc:/icons/columns-2.svg"
                    icon.width: 18
                    icon.height: 18
                    enabled: root.imageReviewEnabled
                    onClicked: root.imageReviewRequested()
                }
                IconButton {
                    Layout.alignment: Qt.AlignHCenter
                    visible: root.hasRound
                    enabled: root.canExport
                    text: qsTranslate("Main", "Share proofreading PDF")
                    iconName: "share-2"
                    onClicked: root.pdfRequested()
                }
            }
            Label {
                text: root.review.roundState === "active" ? qsTr("Review in progress") : root.review.roundState === "completed" ? qsTr("Completed review") : ""
                visible: root.reviewing && text.length > 0 && root.height >= 320
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
        }
    }
    TabBar {
        id: resultsTab
        objectName: "inspectionTabs"
        Layout.fillWidth: true
        visible: root.reviewing && root.hasRound
        TabButton {
            text: qsTranslate("Main", "Changes")
            enabled: !root.review.busy && root.review.roundState !== "none" && root.review.roundState !== "invalid"
            onClicked: root.refreshChanges()
        }
        TabButton {
            text: qsTr("Notes")
        }
    }
    Label {
        visible: root.reviewing && !root.hasRound
        Layout.fillHeight: true
        Layout.fillWidth: true
        padding: 18
        wrapMode: Text.Wrap
        text: root.review.roundState === "invalid" ? root.review.error : qsTr("No active review")
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    ProgressBar {
        visible: root.search.busy || root.review.busy
        indeterminate: true
        Layout.fillWidth: true
    }
    Label {
        visible: !root.reviewing
        text: root.search.error || (root.search.truncated ? qsTr("First %1 matches; narrow the search.").arg(root.search.results.length) : qsTranslate("ProjectSearchPanel", "Matches: %1").arg(root.search.results.length))
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    ListView {
        objectName: "searchResults"
        visible: !root.reviewing
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 48
        clip: true
        model: root.search.results
        ScrollBar.vertical: ScrollBar {}
        delegate: ItemDelegate {
            required property var modelData
            required property int index
            width: ListView.view.width
            highlighted: index === root.search.current
            onClicked: root.matchRequested(index)
            contentItem: ColumnLayout {
                Label {
                    text: modelData.pageName + "  #" + modelData.number + "  " + modelData.group
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    font.pixelSize: 12
                }
                Label {
                    text: modelData.snippet
                    textFormat: Text.RichText
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }
    }
    ListView {
        visible: root.reviewing && root.hasRound && resultsTab.currentIndex === 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: root.review.changes
        Label {
            anchors.centerIn: parent
            visible: !root.review.busy && !root.review.error && root.review.changes.length === 0
            text: qsTranslate("ProofreadChangesDialog", "No changes")
        }
        ScrollBar.vertical: ScrollBar {}
        delegate: ItemDelegate {
            required property var modelData
            width: ListView.view.width
            contentItem: ColumnLayout {
                Label {
                    text: modelData.pageName + (modelData.number > 0 ? "  #" + modelData.number : "")
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                }
                Label {
                    text: modelData.html
                    textFormat: Text.RichText
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Label {
                    text: modelData.noteText
                    visible: text.length > 0
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    Layout.fillWidth: true
                }
            }
        }
    }
    ReviewNotesPanel {
        visible: root.reviewing && root.hasRound && resultsTab.currentIndex === 1
        Layout.fillWidth: true
        Layout.fillHeight: true
        document: root.document
        review: root.review
        finishEditing: root.finishEditing
        onEditRequested: note => root.editNoteRequested(note)
        onJumpRequested: (pageKey, labelKey) => root.targetRequested(pageKey, labelKey)
    }
}
