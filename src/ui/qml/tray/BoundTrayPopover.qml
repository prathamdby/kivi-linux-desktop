import QtQuick

// The popover wired to a Kivi::Tray::TrayPopoverModel.
TrayPopover {
    id: popover

    required property var source

    signedIn: source.signedIn
    talkKey: source.talkKey
    narrationText: source.narrationText
    narrationTone: source.narrationTone
    clipboardLabel: source.clipboardLabel
    clipboardTooltip: source.clipboardTooltip
    searchQuery: source.searchQuery
    searching: source.activeQuery.length > 0
    emptyText: source.emptyText
    refreshFailed: source.refreshFailed
    recentRows: source.recentRows
    failedVisible: source.failedVisible
    failedTitle: source.failedTitle
    failedRows: source.failedRows
    retryBusy: source.retryBusy
    retryAllVisible: source.retryAllVisible
    retryAllTooltip: source.retryAllTooltip
    retryAllName: source.retryAllName
    recoveryStatus: source.recoveryStatus
    recoveryDone: source.recoveryDone
    showMoreVisible: source.showMoreVisible
    copyAcks: source.copyAcks

    onOpenClicked: source.open()
    onHistoryClicked: source.openHistory()
    onSettingsClicked: source.openSettings()
    onQuitClicked: source.quit()
    onDismissClicked: source.dismiss()
    onClipboardToggleClicked: source.toggleClipboard()
    onSearchEdited: query => source.searchQuery = query
    onRefreshClicked: source.refresh()
    onRowClicked: key => source.copyRow(key)
    onRetryClicked: key => source.retry(key)
    onRetryAllClicked: source.retryAll()
    onDismissFailedClicked: key => source.dismissFailed(key)
    onShowMoreClicked: source.showMoreFailed()
    onRowFocusChanged: key => source.setFocusedKey(key)

    Connections {
        target: popover.source
        function onFocusRequested(key) { popover.focusRow(key) }
    }
}
