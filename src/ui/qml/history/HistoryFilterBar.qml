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
    property string todayIso: ""
    property bool showingCalendar: false
    property int calYear: 2026
    property int calMonth: 12
    property string anchorIso: ""
    property string calendarStatus: "Pick a start day"
    property bool calendarCanForward: false
    property var calendarCells: []
    property var weekdayLabels: []
    readonly property string resolvedToday: todayIso.length > 0 ? todayIso : Qt.formatDate(new Date(), "yyyy-MM-dd")

    readonly property string customRangeLabel: {
        if (customStart.length < 10 || customEnd.length < 10)
            return "";
        const titles = timePresetTitles || [];
        for (let i = 0; i < titles.length; ++i) {
            if (titles[i] === datePillLabel)
                return "";
        }
        return datePillLabel || "";
    }

    signal queryEdited(string text)
    signal appToggled(string key)
    signal kindToggled(string key)
    signal timePresetSelected(string title)
    signal customRangeApplied(string start, string end)
    signal clearFiltersRequested()
    signal searchMoveRequested()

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

    function dayFirstLocale() {
        const pattern = Qt.locale().dateFormat(Locale.ShortFormat);
        const day = pattern.indexOf("d");
        const month = pattern.indexOf("M");
        return day >= 0 && month >= 0 && day < month;
    }

    function monthName(month) {
        return Qt.formatDate(new Date(2026, month - 1, 1), "MMM");
    }

    function monthDay(iso, withYear) {
        const year = Number(iso.substring(0, 4));
        const month = Number(iso.substring(5, 7));
        const day = Number(iso.substring(8, 10));
        const name = monthName(month);
        if (dayFirstLocale())
            return withYear ? day + " " + name + " " + year : day + " " + name;
        return withYear ? name + " " + day + ", " + year : name + " " + day;
    }

    function rangeTitle(start, end) {
        const startYear = Number(start.substring(0, 4));
        const endYear = Number(end.substring(0, 4));
        const todayYear = Number(resolvedToday.substring(0, 4));
        const includeYear = startYear !== todayYear || endYear !== todayYear;
        if (start === end)
            return monthDay(start, includeYear);
        const startMonth = Number(start.substring(5, 7));
        const endMonth = Number(end.substring(5, 7));
        if (!includeYear && startYear === endYear && startMonth === endMonth) {
            const startDay = Number(start.substring(8, 10));
            const endDay = Number(end.substring(8, 10));
            if (dayFirstLocale())
                return startDay + " – " + endDay + " " + monthName(endMonth);
            return monthName(startMonth) + " " + startDay + " – " + endDay;
        }
        return monthDay(start, includeYear) + " – " + monthDay(end, includeYear);
    }

    function openCalendar() {
        const seed = customEnd.length >= 10 ? customEnd : resolvedToday;
        calYear = Number(seed.substring(0, 4));
        calMonth = Number(seed.substring(5, 7));
        anchorIso = "";
        showingCalendar = true;
        rebuildCalendar();
    }

    function rebuildCalendar() {
        const today = resolvedToday;
        const todayYear = Number(today.substring(0, 4));
        const todayMonth = Number(today.substring(5, 7));
        calendarCanForward = calYear < todayYear || (calYear === todayYear && calMonth < todayMonth);
        const first = new Date(calYear, calMonth - 1, 1);
        const localeFirst = Qt.locale().firstDayOfWeek === 7 ? 0 : Qt.locale().firstDayOfWeek;
        const lead = (first.getDay() - localeFirst + 7) % 7;
        const labels = [];
        for (let i = 0; i < 7; ++i) {
            const dow = ((Qt.locale().firstDayOfWeek - 1 + i) % 7) + 1;
            labels.push(Qt.locale().dayName(dow, Locale.NarrowFormat));
        }
        weekdayLabels = labels;
        const days = new Date(calYear, calMonth, 0).getDate();
        const cells = [];
        for (let i = 0; i < lead; ++i)
            cells.push({ day: 0, iso: "", future: true });
        for (let day = 1; day <= days; ++day) {
            const iso = Qt.formatDate(new Date(calYear, calMonth - 1, day), "yyyy-MM-dd");
            cells.push({ day: day, iso: iso, future: iso > today });
        }
        calendarCells = cells;
        refreshCalendarStatus();
    }

    function refreshCalendarStatus() {
        if (anchorIso.length > 0)
            calendarStatus = monthDay(anchorIso) + " – pick an end day";
        else if (customStart.length >= 10 && customEnd.length >= 10)
            calendarStatus = rangeTitle(customStart, customEnd) + " · pick a new start day";
        else
            calendarStatus = "Pick a start day";
    }

    function shiftCalendar(months) {
        if (months > 0 && !calendarCanForward)
            return;
        const date = new Date(calYear, calMonth - 1 + months, 1);
        calYear = date.getFullYear();
        calMonth = date.getMonth() + 1;
        rebuildCalendar();
    }

    function showCalendarToday() {
        calYear = Number(resolvedToday.substring(0, 4));
        calMonth = Number(resolvedToday.substring(5, 7));
        rebuildCalendar();
    }

    function pickCalendarDay(iso) {
        if (!iso || iso > resolvedToday || rangeCommit.running)
            return;
        if (anchorIso.length === 0) {
            anchorIso = iso;
            refreshCalendarStatus();
            return;
        }
        let start = anchorIso;
        let end = iso;
        if (end < start) {
            const swap = start;
            start = end;
            end = swap;
        }
        anchorIso = "";
        calendarStatus = monthDay(start) + " – " + monthDay(end);
        rangeCommit.startIso = start;
        rangeCommit.endIso = end;
        rangeCommit.restart();
    }

    function forgetDateMenu() {
        showingCalendar = false;
        anchorIso = "";
    }

    Item {
        objectName: "historyFilterMenuState"
        property bool open: appsPopup.opened || typesPopup.opened || datesPopup.opened
        visible: false
        width: 0
        height: 0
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
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Down && event.modifiers === Qt.NoModifier) {
                    root.searchMoveRequested();
                    event.accepted = true;
                }
            }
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
                else {
                    root.forgetDateMenu();
                    datesPopup.open();
                }
            }
            Popup {
                id: datesPopup
                objectName: "historyDatesPopup"
                y: datePill.height + 4
                width: 300
                padding: 10
                focus: true
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                onAboutToHide: root.forgetDateMenu()
                onOpened: datesContent.forceActiveFocus()
                background: Rectangle {
                    color: theme.colors.surface1 || theme.background
                    border.width: 1
                    border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
                    radius: Math.min(12, Math.max(0, theme.radius))
                }
                contentItem: ColumnLayout {
                    id: datesContent
                    spacing: 4
                    focus: true
                    Keys.onShortcutOverride: function(event) {
                        if (event.key === Qt.Key_Escape)
                            event.accepted = true;
                    }
                    Keys.onEscapePressed: datesPopup.close()
                    Repeater {
                        model: root.showingCalendar ? [] : root.timePresetTitles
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
                    Rectangle {
                        visible: !root.showingCalendar
                        Layout.fillWidth: true
                        implicitHeight: 1
                        color: theme.colors.hairline || theme.colors.selection
                    }
                    Button {
                        id: customRange
                        objectName: "historyDateCustom"
                        visible: !root.showingCalendar
                        Layout.fillWidth: true
                        implicitHeight: 32
                        flat: true
                        text: "Custom range"
                        Accessible.name: "Custom range"
                        Material.roundedScale: theme.radius
                        onClicked: root.openCalendar()
                        contentItem: RowLayout {
                            spacing: 0
                            Label {
                                text: customRange.text
                                color: theme.foreground
                                font: customRange.font
                                elide: Text.ElideRight
                                verticalAlignment: Text.AlignVCenter
                                Layout.fillWidth: true
                            }
                            Row {
                                spacing: customCaption.visible ? 8 : 0
                                Layout.alignment: Qt.AlignVCenter
                                Label {
                                    id: customCaption
                                    objectName: "historyDateCustomCaption"
                                    visible: root.customRangeLabel.length > 0
                                    text: root.customRangeLabel
                                    color: theme.colors.accentText || theme.accent
                                    font.pixelSize: 13
                                    verticalAlignment: Text.AlignVCenter
                                }
                                Label {
                                    objectName: "historyDateCustomChevron"
                                    text: "›"
                                    font.pixelSize: 14
                                    color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                        }
                    }
                    ColumnLayout {
                        id: calendar
                        objectName: "historyCalendar"
                        visible: root.showingCalendar
                        Layout.fillWidth: true
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            Button {
                                objectName: "historyCalendarPrev"
                                implicitWidth: 28
                                implicitHeight: 28
                                flat: true
                                text: "‹"
                                Accessible.name: "Previous month"
                                onClicked: root.shiftCalendar(-1)
                            }
                            Label {
                                objectName: "historyCalendarTitle"
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: Qt.formatDate(new Date(root.calYear, root.calMonth - 1, 1), "MMMM yyyy")
                                color: theme.foreground
                                font.pixelSize: 15
                            }
                            Button {
                                objectName: "historyCalendarNext"
                                implicitWidth: 28
                                implicitHeight: 28
                                flat: true
                                enabled: root.calendarCanForward
                                text: "›"
                                Accessible.name: "Next month"
                                onClicked: root.shiftCalendar(1)
                            }
                        }
                        Label {
                            objectName: "historyCalendarStatus"
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: root.calendarStatus
                            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
                            font.pixelSize: 13
                            elide: Text.ElideRight
                        }
                        Row {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: 0
                            Repeater {
                                model: root.weekdayLabels
                                delegate: Label {
                                    width: 40
                                    height: 24
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    text: modelData
                                    color: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                                    font.pixelSize: 13
                                }
                            }
                        }
                        Grid {
                            Layout.alignment: Qt.AlignHCenter
                            columns: 7
                            Repeater {
                                model: root.calendarCells
                                delegate: Button {
                                    id: dayButton
                                    objectName: modelData.day > 0 ? "historyCalendarDay" : "historyCalendarBlank"
                                    property string dayIso: modelData.iso || ""
                                    width: 40
                                    height: 34
                                    enabled: modelData.day > 0 && !modelData.future
                                    flat: true
                                    padding: 0
                                    leftPadding: 0
                                    rightPadding: 0
                                    topPadding: 0
                                    bottomPadding: 0
                                    leftInset: 0
                                    rightInset: 0
                                    text: modelData.day > 0 ? String(modelData.day) : ""
                                    Accessible.name: modelData.iso || ""
                                    font.pixelSize: 15
                                    contentItem: Text {
                                        text: dayButton.text
                                        font: dayButton.font
                                        color: dayButton.enabled
                                               ? theme.foreground
                                               : (theme.colors.inkTertiary || theme.colors.muted || theme.foreground)
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                        elide: Text.ElideNone
                                    }
                                    onClicked: root.pickCalendarDay(dayIso)
                                }
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Button {
                                objectName: "historyCalendarBack"
                                flat: true
                                text: "Presets"
                                Accessible.name: "Back to presets"
                                onClicked: root.showingCalendar = false
                            }
                            Item { Layout.fillWidth: true }
                            Button {
                                objectName: "historyCalendarToday"
                                flat: true
                                text: "Today"
                                Accessible.name: "Today"
                                onClicked: root.showCalendarToday()
                            }
                        }
                    }
                    Timer {
                        id: rangeCommit
                        interval: 150
                        property string startIso: ""
                        property string endIso: ""
                        onTriggered: {
                            root.customStart = startIso;
                            root.customEnd = endIso;
                            root.customRangeApplied(startIso, endIso);
                            datesPopup.close();
                            root.showingCalendar = false;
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
            visible: root.matchCount >= 0 && (root.filterActive || root.query.trim().length > 0)
            text: root.matchCount + (root.matchCount === 1 ? " take" : " takes")
            color: theme.colors.inkSecondary || theme.colors.muted || theme.foreground
            font.pixelSize: 13
            Accessible.name: text
        }
    }
}
