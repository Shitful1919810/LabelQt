import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: window
    width: 460
    height: 820
    visible: true
    title: "LabelQt"
    Material.theme: Material.System
    Material.accent: Material.theme === Material.Dark ? "#6ec4ff" : "#006eb3"
    readonly property bool wide: contentItem.width >= 840 && contentItem.height >= 410
    readonly property bool shortScreen: contentItem.height < 450
    readonly property bool hasSelection: mobileDocument.selectedLabel.length > 0
    property int panel: 0
    property int canvasTool: 0
    readonly property bool editingText: editorPanel.editing && hasSelection && panel < 2
    // Focus can outlive the Android keyboard. Compact only while it is visible or space is constrained.
    readonly property bool compactEditor: editingText && (Qt.inputMethod.visible || contentItem.height < 480)

    readonly property bool showDock: mobileDocument.opened && !compactEditor
    readonly property bool showPageNav: showDock && (wide || panel < 2) && !(shortScreen && hasSelection && panel < 2)
    readonly property bool canAdd: mobileDocument.visibleGroups.length > 0
    onCanAddChanged: if (!canAdd && canvasTool === 1) canvasTool = 0

    function selectAdjacent(offset) {
        const key = mobileDocument.labels.keyAt(mobileDocument.selectedRow + offset)
        if (!key || !finishEditing()) return
        mobileDocument.selectLabel(key)
        if (wide || panel === 0) canvas.revealSelected()
    }

    readonly property var pageNames: mobileDocument.pageNames
    function goToPage(index) {
        if (index >= 0 && index < window.pageNames.length && finishEditing())
            mobileDocument.setPage(index)
    }

    function changePanel(destination) {
        if (!finishEditing()) return
        window.contentItem.forceActiveFocus()
        Qt.inputMethod.hide()
        if (destination !== 0) canvasTool = 0
        panel = destination
    }

    function selectCanvasTool(tool) {
        if (!finishEditing()) return
        canvas.forceActiveFocus()
        Qt.inputMethod.hide()
        canvasTool = tool
    }

    function finishEditing() {
        Qt.inputMethod.commit()
        return mobileDocument.commitText()
    }
    function importProject() {
        if (Qt.platform.os === "android") androidFiles.chooseFile()
        else localFile.open()
    }
    function renameProject(key, title) {
        workspaceController.clearMessage()
        renameProjectDialog.projectKey = key
        projectName.text = title
        renameProjectDialog.open()
    }
    function deleteProject(key, title) {
        workspaceController.clearMessage()
        deleteProjectDialog.projectKey = key
        deleteProjectDialog.projectTitle = title
        deleteProjectDialog.open()
    }
    function changeReviewState() {
        if (!finishEditing()) return
        mobileReview.clearError()
        newRoundDialog.token = mobileReview.editToken()
        if (mobileReview.roundState === "active" || mobileReview.roundState === "completed") {
            newRoundDialog.completing = mobileReview.roundState === "active"
            newRoundDialog.open()
        }
        else mobileReview.startRound()
    }

    Action {
        id: reviewCommand
        text: qsTranslate("ImageReviewWindow", "Image review")
        enabled: !workspaceController.busy && (!mobileDocument.opened || mobileDocument.pageIndex >= 0)
        onTriggered: {
            if (mobileDocument.opened && !window.finishEditing()) return
            Qt.inputMethod.hide()
            if (mobileImageReview.begin()) imageReview.open()
        }
    }
    Action {
        id: zipCommand
        text: qsTr("Share ZIP")
        enabled: mobileDocument.opened && !workspaceController.busy
        onTriggered: {
            if (!window.finishEditing()) return
            workspaceController.clearMessage()
            shareName.text = workspaceController.suggestedShareName
            shareDialog.open()
        }
    }
    Action {
        id: pdfCommand
        text: qsTr("Share proofreading PDF")
        enabled: mobileDocument.opened && !workspaceController.busy
            && (mobileReview.roundState === "active" || mobileReview.roundState === "completed")
        onTriggered: {
            if (!window.finishEditing()) return
            workspaceController.clearMessage()
            reportName.text = workspaceController.suggestedReportName
            reportScope.currentIndex = 0
            reportDialog.open()
        }
    }
    Action {
        id: previousExportCommand
        text: qsTr("Share last export")
        enabled: workspaceController.lastExport.length > 0 && !workspaceController.lastExportIsReview && !workspaceController.busy
        onTriggered: workspaceController.shareLastExport()
    }

    RowLayout {
        id: pageNav
        objectName: "pageNavigation"
        parent: window.wide ? tabletPages : phonePages
        anchors.fill: parent
        IconButton { iconName: "chevron-left"; text: qsTr("Previous page"); enabled: mobileDocument.pageIndex > 0; onClicked: window.goToPage(mobileDocument.pageIndex - 1) }
        ToolButton {
            id: pagePicker
            objectName: "projectPagePicker"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: Math.max(114, implicitWidth)
            Layout.preferredHeight: 48
            enabled: window.pageNames.length > 0
            text: (mobileDocument.pageIndex + 1) + " / " + window.pageNames.length
            icon.source: "qrc:/icons/list.svg"
            icon.width: 17
            icon.height: 17
            display: AbstractButton.TextBesideIcon
            font.bold: true
            Accessible.name: qsTranslate("ReviewPageSidebar", "All pages") + " " + text
            onClicked: {
                Qt.inputMethod.hide();
                projectPages.open();
            }
        }
        Label {
            visible: !window.wide && pageNav.width >= Math.max(300, pagePicker.implicitWidth + 180)
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 128
            elide: Text.ElideMiddle
            textFormat: Text.PlainText
            text: window.pageNames[mobileDocument.pageIndex] || ""
            TapHandler { onTapped: pagePicker.click() }
        }
        IconButton { iconName: "chevron-right"; text: qsTr("Next page"); enabled: mobileDocument.pageIndex + 1 < window.pageNames.length; onClicked: window.goToPage(mobileDocument.pageIndex + 1) }
    }
    PageListDialog {
        id: projectPages
        objectName: "projectPages"
        currentPage: mobileDocument.pageIndex
        pageModel: window.pageNames
        pageDelegate: ItemDelegate {
            id: pageRow
            required property int index
            required property string modelData
            objectName: "projectRow" + index
            width: ListView.view.width
            height: Math.max(projectPages.rowHeight, implicitHeight)
            highlighted: ListView.isCurrentItem
            Accessible.name: (index + 1) + "  " + modelData
            contentItem: RowLayout {
                spacing: 14
                Label {
                    text: pageRow.index + 1
                    color: pageRow.highlighted ? palette.highlight : palette.placeholderText
                    font.bold: true
                    horizontalAlignment: Text.AlignRight
                    Layout.minimumWidth: 32
                }
                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: pageRow.modelData
                    textFormat: Text.PlainText
                    font.bold: pageRow.highlighted
                    elide: Text.ElideMiddle
                }
            }
            onClicked: {
                if (index !== mobileDocument.pageIndex) window.goToPage(index);
                projectPages.close();
            }
        }
    }
    WorkspaceNavigation {
        id: dock
        objectName: "mainTabs"
        parent: window.wide ? tabletTabs : phoneTabs
        anchors.fill: parent
        current: window.wide && window.panel === 0 ? 1 : window.panel
        wide: window.wide
        compact: window.shortScreen
        onNavigate: destination => window.changePanel(destination)
    }

    header: ToolBar {
        Material.background: window.palette.window
        Material.foreground: window.palette.windowText
        enabled: !imageReview.visible
        background: Rectangle { color: window.palette.window }
        RowLayout {
            anchors.fill: parent
            spacing: 0
            IconButton {
                objectName: "openProjectsButton"
                visible: mobileDocument.opened
                iconName: "menu"
                text: qsTr("Projects")
                onClicked: projects.open()
            }
            Label {
                objectName: "projectTitle"
                Layout.leftMargin: mobileDocument.opened ? 0 : 16
                font.bold: true
                font.pixelSize: 17
                color: window.palette.windowText
                text: mobileDocument.opened ? mobileDocument.title + (mobileDocument.dirty ? " *" : "") : "LabelQt"
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                Layout.fillWidth: !tabletPages.visible
                Layout.preferredWidth: tabletPages.visible ? (parent.width - tabletPages.implicitWidth) / 2 - 48 : 1
                Layout.minimumWidth: 0
            }
            IconButton {
                objectName: "homeImageReview"
                visible: !mobileDocument.opened
                iconName: "columns-2"
                text: reviewCommand.text
                display: AbstractButton.TextBesideIcon
                implicitWidth: Math.min(150, implicitContentWidth + 24)
                enabled: reviewCommand.enabled
                onClicked: reviewCommand.trigger()
            }
            Item {
                id: tabletPages
                visible: window.wide && window.showPageNav
                implicitWidth: 250
                implicitHeight: pageNav.implicitHeight
            }
            Item {
                visible: tabletPages.visible
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            }
            IconButton {
                iconName: "undo-2"
                visible: mobileDocument.opened
                text: qsTr("Undo")
                enabled: mobileDocument.canUndo || mobileDocument.dirty
                onClicked: if (window.finishEditing()) mobileDocument.undo()
            }
            IconButton {
                iconName: "redo-2"
                visible: mobileDocument.opened
                text: qsTr("Redo")
                enabled: mobileDocument.canRedo
                onClicked: if (window.finishEditing()) mobileDocument.redo()
            }
            IconButton {
                iconName: "keyboard"
                text: qsTr("Finish editing")
                visible: window.editingText
                onClicked: {
                    if (window.finishEditing()) {
                        canvas.forceActiveFocus()
                        Qt.inputMethod.hide()
                    }
                }
            }
            IconButton {
                iconName: "share-2"
                visible: mobileDocument.opened && !window.editingText
                text: qsTr("Share")
                enabled: !workspaceController.busy
                objectName: "openShare"
                onClicked: shareSheet.open()
            }
            IconButton {
                iconName: "ellipsis"
                text: qsTr("Project actions")
                onClicked: actions.open()
                Menu {
                    id: actions
                    objectName: "projectActionsMenu"
                    MenuItem { text: qsTr("Save"); visible: mobileDocument.opened; height: visible ? implicitHeight : 0; enabled: mobileDocument.opened; onTriggered: if (window.finishEditing()) mobileDocument.save() }
                    MenuItem {
                        objectName: "imageReviewAction"
                        text: reviewCommand.text
                        visible: mobileDocument.opened
                        enabled: visible && reviewCommand.enabled
                        height: visible ? implicitHeight : 0
                        onTriggered: reviewCommand.trigger()
                    }
                    MenuItem {
                        objectName: "shareLastExportAction"
                        action: previousExportCommand
                        visible: workspaceController.lastExport.length > 0 && !workspaceController.lastExportIsReview
                        height: visible ? implicitHeight : 0
                    }
                    MenuItem { objectName: "aboutAction"; text: qsTr("About"); onTriggered: aboutDialog.open() }
                }
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        enabled: !imageReview.visible
        spacing: 0
        ProgressBar { Layout.fillWidth: true; visible: workspaceController.busy; indeterminate: true }
        RowLayout {
            visible: workspaceController.reportExporting
            Layout.fillWidth: true
            Label { text: qsTr("Preparing PDF report..."); Layout.fillWidth: true; wrapMode: Text.Wrap }
            IconButton { iconName: "x"; text: qsTr("Cancel export"); onClicked: workspaceController.cancelReportExport() }
        }
        Frame {
            Layout.fillWidth: true
            visible: errorText.text.length > 0
            RowLayout {
                anchors.fill: parent
                Label {
                    id: errorText
                    text: mobileDocument.error || mobileReview.error || workspaceController.message
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    font.pixelSize: 13
                }
                IconButton {
                    iconName: "x"
                    text: qsTr("Dismiss")
                    onClicked: { mobileDocument.clearError(); mobileReview.clearError(); workspaceController.clearMessage() }
                }
            }
        }
        Item {
            id: phonePages
            visible: window.showPageNav && !window.wide
            Layout.fillWidth: true
            Layout.preferredHeight: pageNav.implicitHeight
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !mobileDocument.opened
            WorkspaceBrowser {
                objectName: "homeProjects"
                anchors.fill: parent
                anchors.margins: 16
                workspaceModel: workspaceController.homeProjects
                onFilterRequested: (query, byName) => workspaceController.filterHome(query, byName)
                busy: workspaceController.busy
                onImportRequested: window.importProject()
                onOpenRequested: key => { if (window.finishEditing()) workspaceController.openWorkspace(key) }
                onRenameRequested: (key, title) => window.renameProject(key, title)
                onDeleteRequested: (key, title) => window.deleteProject(key, title)
            }
        }
        GridLayout {
            columns: window.wide ? 2 : 1
            visible: mobileDocument.opened
            Layout.fillWidth: true
            Layout.fillHeight: true
            columnSpacing: 1
            rowSpacing: 0
            ColumnLayout {
                spacing: 0
                Layout.minimumHeight: 0
                visible: window.wide || window.panel === 0 || window.compactEditor
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: window.width * 0.65
                ProjectCanvas {
                    id: canvas
                    objectName: "projectCanvas"
                    enabled: !projectPages.visible
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 0
                    imageSource: mobileDocument.imageSource
                    pageIndex: mobileDocument.pageIndex
                    pageCount: window.pageNames.length
                    swipeEnabled: !window.compactEditor && !workspaceController.busy
                    onPageRequested: index => window.goToPage(index)
                    labelModel: mobileDocument.labels
                    selectedLabel: mobileDocument.selectedLabel
                    toolMode: window.panel >= 2 ? 0 : window.canvasTool
                    onLabelTapped: key => {
                        if (!window.finishEditing()) return
                        if (window.wide && window.panel >= 2) window.changePanel(1)
                        mobileDocument.selectLabel(key)
                    }
                    onLabelAdded: (x, y) => { if (window.finishEditing()) mobileDocument.addLabel(x, y) }
                    onLabelMoved: (key, x, y) => mobileDocument.moveLabel(key, x, y)
                }
                RowLayout {
                    objectName: "canvasTools"
                    visible: window.panel < 2 && (!window.compactEditor || window.canvasTool !== 0)
                    Layout.fillWidth: true
                    spacing: 0
                    component ModeButton: ToolButton {
                        required property int mode
                        Layout.fillWidth: true
                        Layout.minimumWidth: 48
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 48
                        Layout.maximumWidth: 104
                        checked: window.canvasTool === mode
                        focusPolicy: Qt.NoFocus
                        icon.width: 18
                        icon.height: 18
                        icon.color: checked ? palette.highlight : palette.buttonText
                        padding: 3
                        display: width >= 82 ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
                        Accessible.name: text
                        ToolTip.text: text
                        ToolTip.visible: hovered && display === AbstractButton.IconOnly
                        onClicked: window.selectCanvasTool(mode)
                    }
                    ModeButton { objectName: "browseTool"; text: qsTr("Browse"); mode: 0; icon.source: "qrc:/icons/hand.svg" }
                    ModeButton { enabled: window.canAdd; text: qsTr("Add"); mode: 1; icon.source: "qrc:/icons/plus.svg" }
                    ModeButton { text: qsTr("Move"); mode: 2; icon.source: "qrc:/icons/move.svg" }
                    Label {
                        visible: window.wide
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        color: palette.placeholderText
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideMiddle
                        textFormat: Text.PlainText
                        text: window.pageNames[mobileDocument.pageIndex] || ""
                    }
                    IconButton { iconName: "maximize"; text: qsTr("Fit image"); onClicked: canvas.resetView() }
                }
            }
            ColumnLayout {
                visible: window.wide || window.panel !== 0 || window.hasSelection
                Layout.fillWidth: true
                Layout.fillHeight: window.wide || window.panel >= 2 || (window.panel === 1 && !window.compactEditor)
                Layout.preferredWidth: Math.max(330, window.width * 0.35)
                Layout.minimumWidth: 0
                spacing: 0
                Item {
                    id: tabletTabs
                    visible: window.showDock && window.wide
                    Layout.fillWidth: true
                    Layout.preferredHeight: dock.implicitHeight
                }
                LabelList {
                    id: labelList
                    visible: window.panel < 2 && (window.wide || (window.panel === 1 && !window.compactEditor))
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    compact: window.shortScreen
                    document: mobileDocument
                    onSelected: key => {
                        if (!window.finishEditing()) return
                        mobileDocument.selectLabel(key)
                        if (window.wide) canvas.revealSelected()
                    }
                    onGroupsRequested: groupsDialog.open()
                    onAddGroupRequested: {
                        groupsDialog.open()
                        newGroup.forceActiveFocus()
                    }
                }
                InspectionPanel {
                    visible: mobileDocument.opened && window.panel >= 2
                    reviewing: window.panel === 3
                    imageReviewEnabled: reviewCommand.enabled
                    onImageReviewRequested: reviewCommand.trigger()
                    canExport: pdfCommand.enabled
                    onPdfRequested: pdfCommand.trigger()
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    document: mobileDocument
                    search: mobileSearch
                    review: mobileReview
                    finishEditing: window.finishEditing
                    onRoundRequested: window.changeReviewState()
                    onNoteRequested: noteDialog.createNote()
                    onEditNoteRequested: note => noteDialog.showNote(note)
                    onTargetRequested: (pageKey, labelKey) => {
                        if (window.finishEditing() && mobileDocument.navigateToLabel(pageKey, labelKey)) {
                            window.panel = 0
                            Qt.inputMethod.hide()
                            if (labelKey.length > 0) canvas.revealSelected()
                        }
                    }
                    onMatchRequested: row => {
                        if (!window.finishEditing()) return
                        const match = mobileSearch.results[row]
                        if (mobileSearch.navigate(row)) {
                            window.panel = 1
                            Qt.inputMethod.hide()
                            if (window.wide) canvas.revealSelected()
                            Qt.callLater(() => {
                                if (window.panel === 1 && mobileDocument.selectedLabel === match.labelKey)
                                    editorPanel.select(match.start, match.start + match.length)
                            })
                        }
                    }
                }
                LabelEditor {
                    id: editorPanel
                    visible: window.hasSelection && window.panel < 2
                    Layout.fillWidth: true
                    document: mobileDocument
                    count: labelList.count
                    shortScreen: window.shortScreen
                    showActions: !window.shortScreen || (window.compactEditor && window.contentItem.height >= 380)
                    preferredEditorHeight: shortScreen ? Math.max(52, Math.min(88, window.contentItem.height * 0.23))
                                                       : Math.min(150, window.height * 0.14)
                    onLocateRequested: {
                        if (!window.finishEditing()) return
                        window.panel = 0
                        canvas.forceActiveFocus()
                        Qt.inputMethod.hide()
                        canvas.revealSelected()
                    }
                    onAdjacentRequested: offset => window.selectAdjacent(offset)
                    onGroupRequested: group => {
                        if (window.finishEditing()) mobileDocument.setGroup(group)
                    }
                    onDeleteRequested: deleteDialog.open()
                }
            }
        }
        Item {
            id: phoneTabs
            visible: window.showDock && !window.wide
            Layout.fillWidth: true
            Layout.preferredHeight: dock.implicitHeight
        }
    }

    ScrollDialog {
        id: shareSheet
        objectName: "shareSheet"
        standardButtons: Dialog.Close
        parent: Overlay.overlay
        sheet: true
        title: qsTr("Share")
        modal: true
        focus: true
        component ShareOption: ItemDelegate {
            required property Action command
            Layout.fillWidth: true
            text: command.text
            enabled: command.enabled
            onClicked: {
                shareSheet.close()
                command.trigger()
            }
        }
        ShareOption { objectName: "shareZipAction"; command: zipCommand; icon.source: "qrc:/icons/files.svg" }
        ShareOption { objectName: "sharePdfAction"; command: pdfCommand; icon.source: "qrc:/icons/file-text.svg" }
        ShareOption { command: previousExportCommand; visible: command.enabled; icon.source: "qrc:/icons/history.svg" }
    }
    Drawer {
        id: projects
        interactive: !imageReview.visible
        objectName: "projectsDrawer"
        width: Math.max(0, Math.min(window.width - 48, 420))
        height: window.height
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnReleaseOutside
        ColumnLayout {
            focus: true
            Keys.onBackPressed: event => { projects.close(); event.accepted = true }
            anchors.fill: parent
            anchors.margins: 16
            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: qsTr("Local projects")
                    font.pixelSize: 22
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
                IconButton {
                    objectName: "closeProjectsButton"
                    iconName: "x"
                    text: qsTr("Close project list")
                    onClicked: projects.close()
                }
            }
            WorkspaceBrowser {
                Layout.fillWidth: true
                Layout.fillHeight: true
                showHeading: false
                workspaceModel: workspaceController.workspaces
                busy: workspaceController.busy
                onImportRequested: window.importProject()
                onOpenRequested: key => { if (window.finishEditing() && workspaceController.openWorkspace(key)) projects.close() }
                onRenameRequested: (key, title) => window.renameProject(key, title)
                onDeleteRequested: (key, title) => window.deleteProject(key, title)
            }
            Label { text: qsTr("Edits are saved to a local copy. Export a ZIP to send your changes."); Layout.fillWidth: true; wrapMode: Text.Wrap; font.pixelSize: 12 }
        }
    }
    FileDialog { id: localFile; nameFilters: [qsTr("Project files (*.zip *.7z *.rar *.tar *.tar.gz *.tgz *.txt)")]; onAccepted: workspaceController.offerLocal(selectedFile) }
    SubmitDialog {
        id: shareDialog
        objectName: "shareZipDialog"
        modal: true
        parent: Overlay.overlay
        sheet: true
        title: qsTr("Share ZIP")
        onSubmitRequested: if (window.finishEditing() && workspaceController.exportProject(shareName.text)) accept()
        ColumnLayout {
            width: parent.width
            Label { text: qsTr("ZIP file name"); Layout.fillWidth: true }
            TextField { id: shareName; objectName: "shareZipName"; Layout.fillWidth: true; selectByMouse: true }
            Label { text: qsTr("The ZIP includes comments, proofreading records and their referenced images. LabelQt on PC or Android can continue the review."); Layout.fillWidth: true; wrapMode: Text.Wrap }
            Label { text: mobileDocument.error || workspaceController.message; textFormat: Text.PlainText; visible: text.length > 0; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
    }
    SubmitDialog {
        id: reportDialog
        objectName: "sharePdfDialog"
        modal: true
        parent: Overlay.overlay
        sheet: true
        title: qsTr("Share proofreading PDF")
        onSubmitRequested: if (window.finishEditing() && workspaceController.exportProofreadingPdf(reportName.text, reportScope.currentIndex === 1)) accept()
        ColumnLayout {
            Layout.fillWidth: true
            Label { text: qsTr("PDF file name"); Layout.fillWidth: true }
            TextField { id: reportName; objectName: "reportFileName"; Layout.fillWidth: true; selectByMouse: true }
            ComboBox { id: reportScope; Layout.fillWidth: true; model: [qsTr("All pages in this round"), qsTr("Current page only")] }
            Label {
                text: qsTr("The PDF includes text differences, images and comments. It does not replace the editable project ZIP.")
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Label { text: mobileDocument.error || workspaceController.message; visible: text.length > 0; textFormat: Text.PlainText; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
    }
    SubmitDialog {
        id: renameProjectDialog
        objectName: "renameProjectDialog"
        property string projectKey
        modal: true
        width: Math.min(safeWidth - 32, 440)
        title: qsTr("Rename project")
        onSubmitRequested: if (workspaceController.renameWorkspace(projectKey, projectName.text)) accept()
        ColumnLayout {
            width: parent.width
            TextField { id: projectName; Layout.fillWidth: true; maximumLength: 200; selectByMouse: true }
            Label { text: workspaceController.message; textFormat: Text.PlainText; visible: text.length > 0; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
    }
    SubmitDialog {
        id: deleteProjectDialog
        objectName: "deleteProjectDialog"
        property string projectKey
        property string projectTitle
        modal: true
        width: Math.min(safeWidth - 32, 440)
        title: qsTr("Delete project")
        onSubmitRequested: if (window.finishEditing() && workspaceController.deleteWorkspace(projectKey)) accept()
        ColumnLayout {
            width: parent.width
            Label {
                text: qsTr("Delete the local copy of \"%1\" and its images? This cannot be undone. The original imported file and shared ZIPs will be kept.").arg(deleteProjectDialog.projectTitle)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Label { text: mobileDocument.error || workspaceController.message; textFormat: Text.PlainText; visible: text.length > 0; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
    }
    SubmitDialog {
        id: newRoundDialog
        objectName: "reviewRoundDialog"
        property bool completing: false
        property string token
        modal: true
        width: Math.min(safeWidth - 32, 440)
        title: completing ? qsTr("Finish this review?") : qsTr("Start a new review?")
        onSubmitRequested: {
            if (!window.finishEditing()) return
            const success = completing ? mobileReview.completeRound(token) : mobileReview.startRound(true, token)
            if (success) accept()
        }
        ColumnLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: newRoundDialog.completing
                    ? qsTr("Freeze the reviewed text and comment bodies? You can still resolve comments and change their linked labels.")
                    : qsTr("The previous round and its notes will be replaced. Share a ZIP first to keep a copy.")
            }
            Label { text: mobileReview.error; visible: text.length > 0; textFormat: Text.PlainText; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
    }
    ScrollDialog {
        id: deleteDialog
        modal: true
        width: Math.min(safeWidth - 32, 440)
        title: qsTr("Delete selected label?")
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAccepted: if (window.finishEditing()) mobileDocument.deleteSelected()
    }
    ReviewNoteDialog {
        id: noteDialog
        parent: Overlay.overlay
        document: mobileDocument
        review: mobileReview
        finishEditing: window.finishEditing
        width: Math.min(safeWidth - 32, 440)
    }
    ScrollDialog {
        id: groupsDialog
        objectName: "groupsDialog"
        modal: true
        width: Math.min(safeWidth - 32, 400)
        height: Math.max(0, Math.min(safeHeight - (lowHeight ? 8 : 24), 480))
        title: qsTr("Groups")
        standardButtons: Dialog.Close
        contentItem: ColumnLayout {
            id: groupContent
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0
                Layout.preferredHeight: 1
                visible: !newGroup.activeFocus || groupContent.height >= newGroup.implicitHeight + 54
                clip: true
                ScrollBar.vertical: ScrollBar {}
                model: mobileDocument.groups
                delegate: CheckDelegate {
                    required property string modelData
                    width: ListView.view.width
                    text: modelData
                    checked: mobileDocument.visibleGroups.indexOf(modelData) >= 0
                    onClicked: {
                        let visible = mobileDocument.visibleGroups.slice()
                        if (checked) visible.push(modelData)
                        else visible.splice(visible.indexOf(modelData), 1)
                        if (window.finishEditing()) mobileDocument.setVisibleGroups(visible)
                    }
                }
            }
            RowLayout {
                visible: !newGroup.activeFocus || groupContent.height >= newGroup.implicitHeight + 108
                Button { flat: true; text: qsTranslate("GroupFilterComboBox", "Select All"); onClicked: if (window.finishEditing()) mobileDocument.setVisibleGroups(mobileDocument.groups) }
                Button { flat: true; text: qsTranslate("GroupFilterComboBox", "Clear"); onClicked: if (window.finishEditing()) mobileDocument.setVisibleGroups([]) }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.minimumHeight: implicitHeight
                TextField {
                    id: newGroup
                    objectName: "newGroup"
                    Layout.minimumWidth: 0
                    Layout.fillWidth: true
                    placeholderText: qsTr("New group")
                }
                Button { text: qsTr("Add"); onClicked: { if (window.finishEditing() && mobileDocument.addGroup(newGroup.text)) newGroup.clear() } }
            }
            Label { text: mobileDocument.error; textFormat: Text.PlainText; visible: text.length > 0; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
    }
    IncomingFileDialog { controller: workspaceController }
    ImageReviewPage {
        id: imageReview
        review: mobileImageReview
        controller: workspaceController
        onImportRequested: window.importProject()
        workspaces: workspaceController.workspaces
    }
    AboutDialog { id: aboutDialog }
}
