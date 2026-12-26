import QtQuick

// The box as it runs: drawn from heyKiviModel, and asking it for what the person does.
AnswerBox {
    objectName: "answerBox"
    box: heyKiviModel.box
    onCopyRequested: text => heyKiviModel.copy(text)
    onEventSelected: event => heyKiviModel.select(event)
    onExpandToggled: heyKiviModel.toggleExpanded()
    onFollowUpRequested: heyKiviModel.followUp()
    onAnswerSubmitted: text => heyKiviModel.answer(text)
    onCancelRequested: heyKiviModel.cancel()
    onUndoRequested: heyKiviModel.undo()
    onCopyOriginalRequested: heyKiviModel.copyOriginal()
    onTextCommitted: text => heyKiviModel.commitText(text)
    onEditRequested: instruction => heyKiviModel.edit(instruction)
    onCloseRequested: heyKiviModel.close()
    onPointerChanged: hovered => heyKiviModel.setHovered(hovered)
}
