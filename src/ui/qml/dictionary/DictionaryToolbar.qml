import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import ".."

Item {
    id: toolbar
    objectName: "dictionaryToolbar"
    implicitHeight: content.implicitHeight
    implicitWidth: content.implicitWidth

    property string query: ""
    property string order: "recent"
    property int allCount: 0
    property bool metadataAvailable: true
    property var categoryCounts: ({})
    property var selectedCategories: []
    property bool categoriesOpen: false
    property var orders: [
        { id: "recent", title: "Recently added" },
        { id: "alphabetical", title: "A–Z" },
        { id: "frequent", title: "Frequently used" },
        { id: "taught", title: "Taught by you" },
        { id: "learned", title: "Learned by Kivi" }
    ]
    readonly property var sortOptions: {
        const out = []
        for (let i = 0; i < orders.length; ++i) {
            const id = orders[i].id
            const needsMetadata = id === "frequent" || id === "taught" || id === "learned"
            out.push({
                id: id,
                title: orders[i].title,
                enabled: !needsMetadata || metadataAvailable
            })
        }
        return out
    }
    readonly property var categoryInfo: [
        { wire: "people", label: "People", about: "Names of people, fictional characters, bots, and AI assistants." },
        { wire: "entities", label: "Entities", about: "Organizations, products, projects, and named works such as documents and courses." },
        { wire: "slang_and_acronyms", label: "Shorthand & phrases", about: "Expressions, greetings, conversational shorthand, and preferred Roman spellings." },
        { wire: "technical_terms", label: "Specialist terms", about: "Specialist vocabulary from your work, studies, or interests." },
        { wire: "places", label: "Places", about: "Cities, neighborhoods, landmarks, and other locations." },
        { wire: "contact_details", label: "Contact details", about: "Emails, phone numbers, usernames, handles, URLs, and postal addresses." },
        { wire: "other", label: "Other", about: "Terms that don’t fit in any particular category." }
    ]

    function orderTitle(id) {
        for (let i = 0; i < toolbar.orders.length; ++i) {
            if (toolbar.orders[i].id === id)
                return toolbar.orders[i].title;
        }
        return "Recently added";
    }

    function categoryColor(wire) {
        switch (wire) {
        case "people": return theme.colors.blue || theme.accent;
        case "entities": return theme.colors.magenta || theme.accent;
        case "slang_and_acronyms": return theme.colors.yellow || theme.accent;
        case "technical_terms": return theme.colors.cyan || theme.accent;
        case "places": return theme.colors.green || theme.accent;
        case "contact_details": return theme.colors.orange || theme.accent;
        default: return theme.colors.muted || theme.foreground;
        }
    }

    signal queryEdited(string query)
    signal orderSelected(string order)
    signal allWordsRequested()
    signal categoryToggled(string wire)

    ColumnLayout {
        id: content
        anchors.fill: parent
        width: parent.width
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Item {
                Layout.preferredWidth: 340
                Layout.minimumWidth: 180
                Layout.preferredHeight: 40

                TextField {
                    id: searchField
                    objectName: "dictionarySearch"
                    anchors.fill: parent
                    placeholderText: text.length > 0 ? "" : "Search words"
                    placeholderTextColor: theme.colors.inkTertiary || theme.colors.muted || theme.foreground
                    Accessible.name: "Search dictionary"
                    text: toolbar.query
                    selectByMouse: true
                    Material.roundedScale: theme.radius
                    font.pixelSize: 14
                    leftPadding: 12
                    rightPadding: clearSearch.visible ? 36 : 12
                    onTextEdited: toolbar.queryEdited(text)
                }

                Button {
                    id: clearSearch
                    objectName: "dictionarySearchClear"
                    z: 2
                    visible: toolbar.query.length > 0
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.rightMargin: 6
                    width: 24
                    height: 24
                    padding: 0
                    leftPadding: 0
                    rightPadding: 0
                    topPadding: 0
                    bottomPadding: 0
                    leftInset: 0
                    rightInset: 0
                    topInset: 0
                    bottomInset: 0
                    flat: true
                    focusPolicy: Qt.NoFocus
                    font.pixelSize: 16
                    text: "×"
                    Accessible.name: "Clear search"
                    onClicked: toolbar.queryEdited("")
                }
            }

            Item { Layout.fillWidth: true }

            Button {
                id: sortPill
                objectName: "dictionarySortPill"
                implicitHeight: 40
                flat: true
                text: toolbar.orderTitle(toolbar.order) + " ▾"
                Accessible.name: "Sort words"
                Accessible.description: toolbar.orderTitle(toolbar.order)
                Material.roundedScale: theme.radius
                onClicked: sortPopup.opened ? sortPopup.close() : sortPopup.open()
            }

            Button {
                id: allWordsButton
                objectName: "dictionaryAllWords"
                implicitHeight: 40
                flat: true
                text: "All words  " + toolbar.allCount
                highlighted: toolbar.selectedCategories.length === 0
                Material.roundedScale: theme.radius
                Accessible.name: "All words"
                onClicked: toolbar.allWordsRequested()
            }

            Button {
                id: categoriesToggle
                objectName: "dictionaryCategoriesToggle"
                implicitHeight: 40
                flat: true
                text: toolbar.categoriesOpen ? "Hide categories" : "View categories"
                Accessible.name: text
                Material.roundedScale: theme.radius
                onClicked: toolbar.categoriesOpen = !toolbar.categoriesOpen
            }
        }

        Flow {
            objectName: "dictionaryCategoryPills"
            Layout.fillWidth: true
            visible: toolbar.categoriesOpen
            spacing: 8

            Repeater {
                model: toolbar.categoryInfo
                delegate: Rectangle {
                    id: pill
                    readonly property bool active: toolbar.selectedCategories.indexOf(modelData.wire) >= 0
                    readonly property int count: toolbar.categoryCounts && toolbar.categoryCounts[modelData.wire]
                                                  ? toolbar.categoryCounts[modelData.wire] : 0
                    objectName: "dictionaryCategoryPill_" + modelData.wire
                    implicitWidth: pillLabel.implicitWidth + 24
                    implicitHeight: 32
                    radius: 16
                    color: active ? Qt.rgba(toolbar.categoryColor(modelData.wire).r,
                                            toolbar.categoryColor(modelData.wire).g,
                                            toolbar.categoryColor(modelData.wire).b, 0.20)
                                  : (theme.colors.surface2 || theme.colors.surface1 || theme.background)
                    border.width: 1
                    border.color: active ? toolbar.categoryColor(modelData.wire)
                                         : (theme.colors.border1 || theme.colors.hairline || theme.colors.selection)

                    Label {
                        id: pillLabel
                        anchors.centerIn: parent
                        text: modelData.label + "  " + pill.count
                        color: active ? theme.foreground : (theme.colors.inkSecondary || theme.colors.muted || theme.foreground)
                        font.pixelSize: 12
                        font.weight: active ? Font.Medium : Font.Normal
                    }
                    ToolTip.text: modelData.about
                    ToolTip.visible: hover.hovered
                    ToolTip.delay: 400
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.label
                    Accessible.description: modelData.about
                    Accessible.checkable: true
                    Accessible.checked: active

                    HoverHandler { id: hover }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: toolbar.categoryToggled(modelData.wire)
                    }
                }
            }
        }
    }

    Popup {
        id: sortPopup
        objectName: "dictionarySortMenu"
        x: sortPill.x - width + sortPill.width
        y: sortPill.y + sortPill.height + 6
        width: 220
        padding: 4
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Rectangle {
            color: theme.colors.surface1 || theme.background
            border.color: theme.colors.border1 || theme.colors.hairline || theme.colors.selection
            radius: Math.min(10, Math.max(0, theme.radius))
        }
        contentItem: ColumnLayout {
            spacing: 2
            Repeater {
                model: toolbar.sortOptions
                delegate: Button {
                    objectName: "dictionarySortOption_" + modelData.id
                    Layout.fillWidth: true
                    implicitHeight: 34
                    flat: true
                    enabled: modelData.enabled
                    text: (toolbar.order === modelData.id ? "✓  " : "    ") + modelData.title
                    Accessible.name: modelData.title
                    Accessible.checkable: true
                    Accessible.checked: toolbar.order === modelData.id
                    Material.roundedScale: theme.radius
                    onClicked: {
                        toolbar.orderSelected(modelData.id);
                        sortPopup.close();
                    }
                }
            }
        }
    }
}
