import QtQuick

// "You’re in.", the splash after sign-in.
Item {
    width: 1180
    height: 760

    Column {
        anchors.centerIn: parent
        spacing: 20

        Bird {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 150
            height: 164
        }
        StageText {
            objectName: "signedInHeading"
            width: 600
            heading: true
            text: "You’re in."
        }
        StageText {
            width: 600
            text: "Let’s get Kivi ready."
        }
    }
}
