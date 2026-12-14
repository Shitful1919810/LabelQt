import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollDialog {
    id: root
    required property int currentPage
    required property var pageModel
    required property Component pageDelegate
    property Component tools
    property string listName: "projectPageList"
    property int rowHeight: 52

    modal: true
    focus: true
    width: Math.min(480, safeWidth - 24)
    height: Math.max(0, Math.min(640, safeHeight - 24, 180 + extra.implicitHeight + pages.count * rowHeight))
    title: qsTranslate("ReviewPageSidebar", "All pages")
    standardButtons: Dialog.Close
    onOpened: pages.centerCurrent()
    onCurrentPageChanged: if (opened) Qt.callLater(pages.centerCurrent)
    contentItem: ColumnLayout {
        Loader {
            id: extra
            Layout.fillWidth: true
            visible: active
            active: !!root.tools
            sourceComponent: root.tools
        }
        ListView {
            id: pages
            objectName: root.listName
            Layout.fillHeight: true
            Layout.preferredHeight: 1
            Layout.fillWidth: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar {}
            model: root.visible ? root.pageModel : null
            delegate: root.pageDelegate
            function centerCurrent() {
                if (!root.opened || root.currentPage < 0 || root.currentPage >= count) return;
                currentIndex = root.currentPage;
                positionViewAtIndex(root.currentPage, ListView.Center);
            }
            onHeightChanged: if (root.opened) Qt.callLater(centerCurrent)
            onCountChanged: if (root.opened) Qt.callLater(centerCurrent)
        }
    }
}
