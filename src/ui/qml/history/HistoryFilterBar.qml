import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: root
    objectName: "historyFilterBar"
    implicitHeight: 72
    implicitWidth: 860

    property string query: ""
    property bool filterActive: false
    property int matchCount: -1
    property string appPillLabel: "All apps"
    property string typePillLabel: "All types"
    property string datePillLabel: "Any time"
    property var appOptions: []
    property var kindOptions: []
    property var timePresetTitles: ["Any time", "Today", "Yesterday", "Last 7 days", "Last 30 days", "Last 90 days"]
    property string appSearch: ""
    property string customStart: ""
    property string customEnd: ""

    signal queryEdited(string text)
    signal appToggled(string key)
    signal kindToggled(string key)
    signal timePresetSelected(string title)
    signal customRangeApplied(string start, string end)
    signal clearFiltersRequested()

    function filteredAppOptions() {
        const term = root.appSearch.trim().toLowerCase();
        if (term.length === 0)
            return root.appOptions || [];
        const out = [];
        for (let i = 0; i < root.appOptions.length; ++i) {
            const option = root.appOptions[i];
            if (String(option.label || "").toLowerCase().indexOf(term) >= 0)
                out.push(option);
        }
        return out;
    }

    RowLayout {
        anchors.fill: parent
        anchors.topMargin: 10
        anchors.bottomMargin: 8
        spacing: 8

        TextField {
            id: searchField
            objectName: "historySearch"
            Layout.preferredWidth: 340
            Layout.minimumWidth: 220
            Layout.fillWidth: false
            Layout.alignment: Qt.AlignVCenter
            implicitHeight: 42
            placeholderText: "Search takes"
            placeholderTextColor: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
            text: root.query
            selectByMouse: true
            Accessible.name: "Search takes"
            Material.roundedScale: theme.radius
            onTextEdited: root.queryEdited(text)
            leftPadding: 16
            rightPadding: 16
            font.pixelSize: 14
        }

        Button {
            id: appsPill
            objectName: "historyAppsPill"
            implicitHeight: 36
            flat: true
            text: root.appPillLabel
            Accessible.name: "Filter by app"
            Accessible.description: root.appPillLabel
            Material.roundedScale: theme.radius
            background: Rectangle {
                radius: 18
                color: root.appPillLabel !== "All apps" ? (theme.colors.accentWash || theme.colors.surface2)
                                                       : (theme.colors.surface1 || theme.background)
                border.width: 1
                border.color: root.appPillLabel !== "All apps" ? theme.accent
                                                               : (theme.colors.hairline || theme.colors.border1 || theme.colors.selection)
            }
            onClicked: {
                if (appsPopup.opened)
                    appsPopup.close();
                else
                    appsPopup.open();
            }
            Popup {
                id: appsPopup
                objectName: "historyAppsPopup"
                y: appsPill.height + 4
                width: 280
                padding: 10
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle {
                    color: theme.colors.surface1 || theme.background
                    border.width: 1
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, Math.max(0, theme.radius))
                }
                contentItem: ColumnLayout {
                    spacing: 6
                    TextField {
                        objectName: "historyAppsSearch"
                        Layout.fillWidth: true
                        implicitHeight: 36
                        placeholderText: "Find an app"
                        text: root.appSearch
                        Accessible.name: "Find an app"
                        onTextEdited: root.appSearch = text
                    }
                    Label {
                        objectName: "historyAppsNoMatch"
                        visible: root.filteredAppOptions().length === 0 && root.appSearch.trim().length > 0
                        text: "No apps match"
                        color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                        font.pixelSize: 12
                    }
                    Repeater {
                        model: root.filteredAppOptions()
                        delegate: Button {
                            Layout.fillWidth: true
                            implicitHeight: 34
                            flat: true
                            text: (modelData.selected ? "✓  " : "    ") + modelData.label + "  " + modelData.count
                            Accessible.name: modelData.label
                            Accessible.checkable: true
                            Accessible.checked: modelData.selected === true
                            Material.roundedScale: theme.radius
                            onClicked: root.appToggled(modelData.key)
                        }
                    }
                }
            }
        }

        Button {
            id: typesPill
            objectName: "historyTypesPill"
            implicitHeight: 36
            flat: true
            text: root.typePillLabel
            Accessible.name: "Filter by type"
            Accessible.description: root.typePillLabel
            Material.roundedScale: theme.radius
            background: Rectangle {
                radius: 18
                color: root.typePillLabel !== "All types" ? (theme.colors.accentWash || theme.colors.surface2)
                                                         : (theme.colors.surface1 || theme.background)
                border.width: 1
                border.color: root.typePillLabel !== "All types" ? theme.accent
                                                                 : (theme.colors.hairline || theme.colors.border1 || theme.colors.selection)
            }
            onClicked: {
                if (typesPopup.opened)
                    typesPopup.close();
                else
                    typesPopup.open();
            }
            Popup {
                id: typesPopup
                objectName: "historyTypesPopup"
                y: typesPill.height + 4
                width: 240
                padding: 10
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle {
                    color: theme.colors.surface1 || theme.background
                    border.width: 1
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, Math.max(0, theme.radius))
                }
                contentItem: ColumnLayout {
                    spacing: 4
                    Repeater {
                        model: root.kindOptions
                        delegate: Button {
                            Layout.fillWidth: true
                            implicitHeight: 34
                            flat: true
                            text: (modelData.selected ? "✓  " : "    ") + modelData.label + "  " + modelData.count
                            Accessible.name: modelData.label
                            Accessible.checkable: true
                            Accessible.checked: modelData.selected === true
                            Material.roundedScale: theme.radius
                            onClicked: root.kindToggled(modelData.key)
                        }
                    }
                }
            }
        }

        Button {
            id: datePill
            objectName: "historyDatePill"
            implicitHeight: 36
            flat: true
            text: root.datePillLabel
            Accessible.name: "Filter by date"
            Accessible.description: root.datePillLabel
            Material.roundedScale: theme.radius
            background: Rectangle {
                radius: 18
                color: root.datePillLabel !== "Any time" ? (theme.colors.accentWash || theme.colors.surface2)
                                                        : (theme.colors.surface1 || theme.background)
                border.width: 1
                border.color: root.datePillLabel !== "Any time" ? theme.accent
                                                                : (theme.colors.hairline || theme.colors.border1 || theme.colors.selection)
            }
            onClicked: {
                if (datesPopup.opened)
                    datesPopup.close();
                else
                    datesPopup.open();
            }
            Popup {
                id: datesPopup
                objectName: "historyDatesPopup"
                y: datePill.height + 4
                width: 260
                padding: 10
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                background: Rectangle {
                    color: theme.colors.surface1 || theme.background
                    border.width: 1
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, Math.max(0, theme.radius))
                }
                contentItem: ColumnLayout {
                    spacing: 4
                    Repeater {
                        model: root.timePresetTitles
                        delegate: Button {
                            Layout.fillWidth: true
                            implicitHeight: 32
                            flat: true
                            text: (modelData === root.datePillLabel ? "✓  " : "    ") + modelData
                            Accessible.name: modelData
                            Material.roundedScale: theme.radius
                            onClicked: {
                                root.timePresetSelected(modelData);
                                datesPopup.close();
                            }
                        }
                    }
                    Label {
                        text: "Custom range"
                        color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                        font.pixelSize: 12
                    }
                    RowLayout {
                        spacing: 6
                        TextField {
                            objectName: "historyCustomStart"
                            Layout.fillWidth: true
                            implicitHeight: 34
                            placeholderText: "yyyy-MM-dd"
                            text: root.customStart
                            Accessible.name: "From date"
                            onTextEdited: root.customStart = text
                        }
                        TextField {
                            objectName: "historyCustomEnd"
                            Layout.fillWidth: true
                            implicitHeight: 34
                            placeholderText: "yyyy-MM-dd"
                            text: root.customEnd
                            Accessible.name: "To date"
                            onTextEdited: root.customEnd = text
                        }
                    }
                    Button {
                        objectName: "historyCustomApply"
                        Layout.fillWidth: true
                        implicitHeight: 32
                        text: "Apply"
                        Accessible.name: "Apply custom range"
                        Material.roundedScale: theme.radius
                        onClicked: {
                            root.customRangeApplied(root.customStart, root.customEnd);
                            datesPopup.close();
                        }
                    }
                }
            }
        }

        Button {
            objectName: "historyClearFilters"
            visible: root.filterActive
            implicitHeight: 36
            flat: true
            text: "Clear"
            Accessible.name: "Clear filters"
            Material.roundedScale: theme.radius
            onClicked: root.clearFiltersRequested()
        }

        Item { Layout.fillWidth: true }

        Label {
            objectName: "historyMatchCount"
            visible: root.matchCount >= 0 && root.filterActive
            text: root.matchCount + (root.matchCount === 1 ? " take" : " takes")
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            Accessible.name: text
        }
    }
}
