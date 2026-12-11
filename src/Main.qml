import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMultimedia

ApplicationWindow {
    id: win
    width: 1180
    height: 820
    minimumWidth: 820
    minimumHeight: 560
    visible: true
    title: backend.fileName + " — Ixel"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color chrome: theme.light ? "#f3f5f7" : "#171a20"
    readonly property color chromeBorder: theme.light ? "#19000000" : "#30ffffff"
    readonly property color paper: "#fcfbf7"
    readonly property color paperInk: "#18212f"
    readonly property color muted: theme.colors.muted || theme.foreground
    readonly property int pageWidth: Math.min(focusedMode ? 780 : 880, Math.max(560, editorFlick.width - 96))
    property bool focusedMode: false
    property bool findVisible: false
    property bool replaceMode: false
    property bool findNoMatch: false

    function showFind(replace) {
        replaceMode = replace
        findVisible = true
        findField.forceActiveFocus()
        findField.selectAll()
    }

    function closeRequest() {
        close()
    }

    onClosing: function(close) {
        if (backend.dirty) {
            close.accepted = false
            discardDialog.open()
        }
    }

    Shortcut { sequence: "Ctrl+N"; onActivated: newDialog.open() }
    Shortcut { sequence: "Ctrl+O"; onActivated: openDialog.open() }
    Shortcut { sequence: "Ctrl+S"; onActivated: backend.filePath ? backend.saveDocument() : saveDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+S"; onActivated: saveDialog.open() }
    Shortcut { sequence: "Ctrl+P"; onActivated: backend.printDocument() }
    Shortcut { sequence: "Ctrl+Shift+P"; onActivated: pdfDialog.open() }
    Shortcut { sequence: "Ctrl+Z"; onActivated: backend.undo() }
    Shortcut { sequence: "Ctrl+Shift+Z"; onActivated: backend.redo() }
    Shortcut { sequence: "Ctrl+Y"; onActivated: backend.redo() }
    Shortcut { sequence: "Ctrl+B"; onActivated: backend.toggleBold() }
    Shortcut { sequence: "Ctrl+I"; onActivated: backend.toggleItalic() }
    Shortcut { sequence: "Ctrl+U"; onActivated: backend.toggleUnderline() }
    Shortcut { sequence: "Ctrl+E"; onActivated: backend.setAlignment(backend.alignment === 1 ? 0 : 1) }
    Shortcut { sequence: "Ctrl+L"; onActivated: backend.setAlignment(0) }
    Shortcut { sequence: "Ctrl+R"; onActivated: backend.setAlignment(2) }
    Shortcut { sequence: "Ctrl+J"; onActivated: backend.setAlignment(3) }
    Shortcut { sequence: "Ctrl+Shift+I"; onActivated: imageDialog.open() }
    Shortcut { sequence: "Ctrl+Shift+M"; onActivated: videoDialog.open() }
    Shortcut {
        sequence: "Ctrl+Shift+F"
        onActivated: {
            win.focusedMode = !win.focusedMode
            if (win.focusedMode)
                win.findVisible = false
        }
    }
    Shortcut { sequence: "Ctrl+F"; onActivated: win.showFind(false) }
    Shortcut { sequence: "Ctrl+H"; onActivated: win.showFind(true) }
    Shortcut { sequence: "Ctrl+K"; onActivated: linkDialog.open() }
    Shortcut { sequence: "Ctrl+Return"; onActivated: backend.insertPageBreak() }
    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }

    Connections {
        target: backend
        function onCursorSelectionRequested(start, end) {
            if (start === end)
                editor.cursorPosition = end
            else
                editor.select(start, end)
            editor.forceActiveFocus()
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // The top chrome separates file intent from text intent: document
            // actions live in the header, while typographic actions live below.
            Rectangle {
                visible: !win.focusedMode
                Layout.fillWidth: true
                Layout.preferredHeight: 58
                color: win.chrome

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    spacing: 12

                    Image {
                        Layout.preferredWidth: 30
                        Layout.preferredHeight: 30
                        source: "qrc:/ixel.svg"
                        sourceSize.width: 30
                        sourceSize.height: 30
                        fillMode: Image.PreserveAspectFit
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Label {
                            objectName: "documentTitle"
                            Layout.fillWidth: true
                            text: backend.fileName
                            elide: Text.ElideMiddle
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            color: theme.foreground
                        }
                        Label {
                            Layout.fillWidth: true
                            text: backend.dirty ? qsTr("Unsaved changes") : backend.filePath ? backend.filePath : qsTr("A clean sheet")
                            elide: Text.ElideMiddle
                            font.pixelSize: 11
                            color: backend.dirty ? theme.colors.orange : win.muted
                        }
                    }

                    BusyIndicator {
                        visible: backend.busy
                        running: backend.busy
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                    }

                    FormatButton {
                        objectName: "undoButton"
                        symbol: "↶"
                        hint: qsTr("Undo — Ctrl+Z")
                        enabled: backend.canUndo
                        opacity: enabled ? 1 : 0.38
                        onClicked: backend.undo()
                    }
                    FormatButton {
                        objectName: "redoButton"
                        symbol: "↷"
                        hint: qsTr("Redo — Ctrl+Shift+Z")
                        enabled: backend.canRedo
                        opacity: enabled ? 1 : 0.38
                        onClicked: backend.redo()
                    }
                    ToolButton {
                        objectName: "newButton"
                        text: qsTr("New")
                        onClicked: newDialog.open()
                    }
                    ToolButton {
                        objectName: "openButton"
                        text: qsTr("Open")
                        onClicked: openDialog.open()
                    }
                    Button {
                        id: saveButton
                        objectName: "saveButton"
                        text: qsTr("Save")
                        highlighted: true
                        Material.roundedScale: theme.radius
                        onClicked: backend.filePath ? backend.saveDocument() : saveDialog.open()
                        contentItem: Label {
                            text: saveButton.text
                            font: saveButton.font
                            color: theme.accentForeground
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    ToolButton {
                        objectName: "pdfButton"
                        text: qsTr("PDF")
                        onClicked: pdfDialog.open()
                    }
                    ToolButton {
                        objectName: "insertMenuButton"
                        text: qsTr("Insert")
                        onClicked: insertMenu.popup()
                    }
                    ToolButton {
                        objectName: "formatMenuButton"
                        text: qsTr("Format")
                        onClicked: formatMenu.popup()
                    }
                    ToolButton {
                        objectName: "reviewMenuButton"
                        text: qsTr("Review")
                        onClicked: reviewMenu.popup()
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: win.chromeBorder
                }
            }

            // One calm toolbar, grouped by meaning. Controls that describe the
            // current selection are selection-aware; commands are instantaneous.
            Rectangle {
                visible: !win.focusedMode
                Layout.fillWidth: true
                Layout.preferredHeight: toolbarFlow.childrenRect.height + 18
                color: theme.light ? "#fafafa" : "#1d2027"

                Flow {
                    id: toolbarFlow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 5

                    ComboBox {
                        id: styleCombo
                        objectName: "styleCombo"
                        implicitWidth: 120
                        implicitHeight: 34
                        model: [qsTr("Body"), qsTr("Heading 1"), qsTr("Heading 2"), qsTr("Heading 3")]
                        currentIndex: backend.blockStyle
                        onActivated: backend.applyStyle(index)
                    }

                    ComboBox {
                        id: fontCombo
                        objectName: "fontCombo"
                        implicitWidth: 145
                        implicitHeight: 34
                        editable: true
                        model: Qt.fontFamilies()
                        currentIndex: model.indexOf(backend.fontFamily)
                        onActivated: backend.setFontFamily(currentText)
                        onAccepted: backend.setFontFamily(editText)
                    }

                    SpinBox {
                        id: sizeBox
                        objectName: "sizeBox"
                        implicitWidth: 88
                        implicitHeight: 34
                        from: 6
                        to: 72
                        editable: true
                        value: Math.round(backend.fontSize)
                        onValueModified: backend.setFontPointSize(value)
                    }

                    ToolbarSeparator {}

                    FormatButton {
                        objectName: "boldButton"
                        symbol: "B"
                        hint: qsTr("Bold — Ctrl+B")
                        emphasize: true
                        active: backend.bold
                        onClicked: backend.toggleBold()
                    }
                    FormatButton {
                        objectName: "italicButton"
                        symbol: "I"
                        hint: qsTr("Italic — Ctrl+I")
                        active: backend.italic
                        font.italic: true
                        onClicked: backend.toggleItalic()
                    }
                    FormatButton {
                        objectName: "underlineButton"
                        symbol: "U"
                        hint: qsTr("Underline — Ctrl+U")
                        active: backend.underline
                        onClicked: backend.toggleUnderline()
                    }
                    FormatButton {
                        objectName: "strikeButton"
                        symbol: "S"
                        hint: qsTr("Strikethrough")
                        active: backend.strikeOut
                        onClicked: backend.toggleStrikeOut()
                    }
                    FormatButton {
                        objectName: "textColorButton"
                        symbol: "A"
                        hint: qsTr("Text color")
                        emphasize: true
                        onClicked: textColorDialog.open()
                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: 7
                            height: 3
                            radius: 2
                            color: theme.accent
                        }
                    }
                    FormatButton {
                        objectName: "highlightButton"
                        symbol: "◆"
                        hint: qsTr("Highlight color")
                        onClicked: highlightDialog.open()
                    }

                    ToolbarSeparator {}

                    FormatButton {
                        objectName: "alignLeftButton"
                        iconKind: "align-left"
                        hint: qsTr("Align left — Ctrl+L")
                        active: backend.alignment === 0
                        onClicked: backend.setAlignment(0)
                    }
                    FormatButton {
                        objectName: "alignCenterButton"
                        iconKind: "align-center"
                        hint: qsTr("Center — Ctrl+E")
                        active: backend.alignment === 1
                        onClicked: backend.setAlignment(1)
                    }
                    FormatButton {
                        objectName: "alignRightButton"
                        iconKind: "align-right"
                        hint: qsTr("Align right — Ctrl+R")
                        active: backend.alignment === 2
                        onClicked: backend.setAlignment(2)
                    }
                    FormatButton {
                        objectName: "justifyButton"
                        iconKind: "align-justify"
                        hint: qsTr("Justify — Ctrl+J")
                        active: backend.alignment === 3
                        onClicked: backend.setAlignment(3)
                    }

                    ToolbarSeparator {}

                    FormatButton {
                        objectName: "bulletsButton"
                        iconKind: "bullets"
                        hint: qsTr("Bulleted list")
                        emphasize: true
                        active: backend.bulletList
                        onClicked: backend.toggleList(false)
                    }
                    FormatButton {
                        objectName: "numberingButton"
                        iconKind: "numbering"
                        hint: qsTr("Numbered list")
                        active: backend.orderedList
                        onClicked: backend.toggleList(true)
                    }
                    FormatButton {
                        objectName: "outdentButton"
                        symbol: "⇤"
                        hint: qsTr("Decrease indent")
                        onClicked: backend.indent(false)
                    }
                    FormatButton {
                        objectName: "indentButton"
                        symbol: "⇥"
                        hint: qsTr("Increase indent")
                        onClicked: backend.indent(true)
                    }

                    ToolbarSeparator {}

                    FormatButton {
                        objectName: "imageButton"
                        iconKind: "image"
                        hint: qsTr("Insert image — Ctrl+Shift+I")
                        onClicked: imageDialog.open()
                    }
                    FormatButton {
                        objectName: "videoButton"
                        symbol: "▶"
                        hint: qsTr("Insert video — Ctrl+Shift+M")
                        onClicked: videoDialog.open()
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: win.chromeBorder
                }
            }

            Rectangle {
                id: findBar
                visible: win.findVisible && !win.focusedMode
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                color: theme.light ? "#f2f4f7" : "#20242c"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 8

                    TextField {
                        id: findField
                        objectName: "findField"
                        Layout.preferredWidth: 230
                        placeholderText: qsTr("Find")
                        onTextChanged: win.findNoMatch = false
                        onAccepted: win.findNoMatch = !backend.findNext(text, caseBox.checked)
                        Keys.onEscapePressed: win.findVisible = false
                    }
                    Label {
                        objectName: "findStatus"
                        text: qsTr("No match")
                        color: theme.colors.orange
                        visible: findField.text.length > 0 && win.findNoMatch
                    }
                    ToolButton {
                        text: qsTr("Previous")
                        enabled: findField.text.length > 0
                        onClicked: win.findNoMatch = !backend.findPrevious(findField.text, caseBox.checked)
                    }
                    ToolButton {
                        objectName: "findNextButton"
                        text: qsTr("Next")
                        enabled: findField.text.length > 0
                        onClicked: win.findNoMatch = !backend.findNext(findField.text, caseBox.checked)
                    }
                    CheckBox {
                        id: caseBox
                        text: qsTr("Match case")
                    }
                    TextField {
                        id: replaceField
                        visible: win.replaceMode
                        Layout.preferredWidth: 210
                        placeholderText: qsTr("Replace with")
                        Keys.onEscapePressed: win.findVisible = false
                    }
                    ToolButton {
                        visible: win.replaceMode
                        text: qsTr("Replace")
                        enabled: findField.text.length > 0
                        onClicked: backend.replaceCurrent(findField.text, replaceField.text, caseBox.checked)
                    }
                    ToolButton {
                        visible: win.replaceMode
                        text: qsTr("Replace all")
                        enabled: findField.text.length > 0
                        onClicked: backend.replaceAll(findField.text, replaceField.text, caseBox.checked)
                    }
                    Item { Layout.fillWidth: true }
                    ToolButton {
                        text: qsTr("Close")
                        onClicked: win.findVisible = false
                    }
                }
            }

            // The canvas is deliberately quiet. Contrast goes to the paper and
            // the user's words; controls retreat when they are not being used.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                Flickable {
                    id: editorFlick
                    objectName: "editorFlick"
                    anchors.fill: parent
                    contentWidth: width
                    contentHeight: pageHolder.height + 64
                    flickableDirection: Flickable.VerticalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    clip: true

                    Item {
                        id: pageHolder
                        width: editorFlick.width
                        height: page.height

                        Rectangle {
                            x: page.x + 2
                            y: page.y + 7
                            width: page.width
                            height: page.height
                            radius: 2
                            color: "#16000000"
                        }

                        Rectangle {
                            id: page
                            objectName: "page"
                            x: Math.max(24, (parent.width - win.pageWidth) / 2)
                            y: 32
                            width: win.pageWidth
                            height: Math.max(editorFlick.height - 64, editor.implicitHeight + 116)
                            color: win.paper
                            radius: 2
                            border.color: theme.light ? "#11000000" : "#2effffff"

                            Rectangle {
                                visible: win.focusedMode
                                x: editor.x - 18
                                y: editor.y + editor.cursorRectangle.y - 5
                                width: editor.width + 36
                                height: Math.max(30, editor.cursorRectangle.height + 10)
                                radius: 8
                                color: theme.light ? "#142563eb" : "#1a7aa2f7"

                                Behavior on y {
                                    NumberAnimation { duration: 110; easing.type: Easing.OutCubic }
                                }
                                Behavior on height {
                                    NumberAnimation { duration: 110; easing.type: Easing.OutCubic }
                                }
                            }

                            TextArea {
                                id: editor
                                objectName: "editor"
                                x: 64
                                y: 56
                                width: page.width - 128
                                height: implicitHeight
                                padding: 0
                                textFormat: TextEdit.RichText
                                wrapMode: TextEdit.Wrap
                                selectByMouse: true
                                persistentSelection: true
                                font.family: "Sans Serif"
                                font.pointSize: 11.5
                                color: win.paperInk
                                selectionColor: theme.accent
                                selectedTextColor: theme.accentForeground
                                placeholderText: editor.length === 0 ? qsTr("Start writing. Paste images or video directly onto the page.") : ""
                                placeholderTextColor: "#9aa3af"
                                background: Item {}
                                Component.onCompleted: {
                                    backend.attachDocument(textDocument)
                                    backend.updateCursor(cursorPosition, selectionStart, selectionEnd)
                                    forceActiveFocus()
                                }
                                onCursorPositionChanged: backend.updateCursor(cursorPosition, selectionStart, selectionEnd)
                                onSelectionStartChanged: backend.updateCursor(cursorPosition, selectionStart, selectionEnd)
                                onSelectionEndChanged: backend.updateCursor(cursorPosition, selectionStart, selectionEnd)
                                Keys.onPressed: function(event) {
                                    if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_V && backend.clipboardHasMedia()) {
                                        if (backend.pasteClipboard())
                                            event.accepted = true
                                    }
                                }
                            }
                        }
                    }
                }

                DropArea {
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: function(drop) {
                        for (const url of drop.urls) {
                            const lower = url.toLowerCase()
                            if (lower.match(/\.(png|jpe?g|webp|gif|bmp|svg)$/))
                                backend.insertImage(url)
                            else if (lower.match(/\.(mp4|mov|mkv|webm|avi|m4v)$/))
                                backend.insertVideo(url)
                            else if (lower.match(/\.(docx?|odt|rtf|html?|txt|md)$/))
                                backend.openDocument(url)
                        }
                        drop.accept()
                    }
                }

                Rectangle {
                    visible: win.focusedMode
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 18
                    width: focusHint.implicitWidth + 28
                    height: 30
                    radius: 15
                    color: theme.light ? "#d9ffffff" : "#d9171a20"
                    border.color: win.chromeBorder

                    Label {
                        id: focusHint
                        anchors.centerIn: parent
                        text: qsTr("Focused mode — Ctrl+Shift+F to leave")
                        font.pixelSize: 11
                        color: theme.foreground
                    }
                }

                Rectangle {
                    id: statusToast
                    objectName: "statusToast"
                    visible: backend.statusMessage.length > 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 20
                    width: Math.min(parent.width - 32, toastText.implicitWidth + 34)
                    height: 38
                    radius: 19
                    color: backend.errorIsVisible ? theme.colors.red : (theme.light ? "#20242b" : "#e8ebef")
                    opacity: visible ? 0.96 : 0

                    Label {
                        id: toastText
                        anchors.centerIn: parent
                        text: backend.statusMessage
                        color: backend.errorIsVisible ? "white" : (theme.light ? "white" : "#15181d")
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        width: Math.min(implicitWidth, win.width - 96)
                    }

                    Timer {
                        running: statusToast.visible
                        interval: 2600
                        onTriggered: backend.clearStatus()
                    }
                }

                Rectangle {
                    id: videoCard
                    visible: !win.focusedMode && backend.currentVideoPath.length > 0
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.rightMargin: 22
                    anchors.bottomMargin: 22
                    width: 318
                    height: visible ? 238 : 0
                    radius: 14
                    color: theme.light ? "#ffffff" : "#1a1d24"
                    border.color: win.chromeBorder

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: backend.currentVideoTitle.length ? backend.currentVideoTitle : qsTr("Embedded video")
                            elide: Text.ElideMiddle
                            font.weight: Font.DemiBold
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 9
                            color: "#080b11"
                            clip: true

                            Loader {
                                id: videoLoader
                                anchors.fill: parent
                                active: videoCard.visible
                                sourceComponent: Component {
                                    Item {
                                        VideoOutput {
                                            id: previewOutput
                                            anchors.fill: parent
                                            fillMode: VideoOutput.PreserveAspectFit
                                        }
                                        AudioOutput { id: previewAudio }
                                        MediaPlayer {
                                            id: previewPlayer
                                            source: backend.currentVideoPath
                                            videoOutput: previewOutput
                                            audioOutput: previewAudio
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            onClicked: previewPlayer.playbackState === MediaPlayer.PlayingState ? previewPlayer.pause() : previewPlayer.play()
                                        }
                                    }
                                }
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Tap the preview to play or pause")
                            font.pixelSize: 11
                            color: win.muted
                        }
                    }
                }
            }

            Rectangle {
                visible: !win.focusedMode
                Layout.fillWidth: true
                Layout.preferredHeight: 30
                color: win.chrome

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    spacing: 18

                    Label {
                        objectName: "wordCount"
                        text: qsTr("%Ln words", "", backend.wordCount)
                        font.pixelSize: 11
                        color: win.muted
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: statisticsDialog.open()
                        }
                    }
                    Label {
                        text: qsTr("%Ln characters", "", backend.characterCount)
                        font.pixelSize: 11
                        color: win.muted
                    }
                    Item { Layout.fillWidth: true }
                    Label {
                        objectName: "trackingState"
                        visible: backend.trackChanges
                        text: qsTr("Tracking changes")
                        font.pixelSize: 11
                        color: theme.accent
                    }
                    Label {
                        text: qsTr("A4 print layout")
                        font.pixelSize: 11
                        color: win.muted
                    }
                    Label {
                        objectName: "saveState"
                        text: backend.dirty ? qsTr("Edited") : qsTr("Saved")
                        font.pixelSize: 11
                        color: backend.dirty ? theme.colors.orange : win.muted
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: win.chromeBorder
                }
            }
        }
    }

    Menu {
        id: insertMenu
        MenuItem {
            text: qsTr("Table…")
            onTriggered: tableDialog.open()
        }
        MenuItem {
            text: qsTr("Link…")
            onTriggered: linkDialog.open()
        }
        MenuItem {
            text: qsTr("Comment…")
            onTriggered: commentDialog.open()
        }
        MenuItem {
            text: qsTr("Footnote…")
            onTriggered: footnoteDialog.open()
        }
        MenuItem {
            text: qsTr("Endnote…")
            onTriggered: endnoteDialog.open()
        }
        MenuItem {
            text: qsTr("Citation…")
            onTriggered: citationDialog.open()
        }
        MenuItem {
            text: qsTr("Equation…")
            onTriggered: equationDialog.open()
        }
        MenuItem {
            text: qsTr("Page break")
            onTriggered: backend.insertPageBreak()
        }
        MenuItem {
            text: qsTr("Mail merge…")
            onTriggered: mergeCsvDialog.open()
        }
        MenuItem {
            text: qsTr("Image…")
            onTriggered: imageDialog.open()
        }
        MenuItem {
            text: qsTr("Video…")
            onTriggered: videoDialog.open()
        }
        MenuItem {
            text: qsTr("Symbol…")
            onTriggered: symbolDialog.open()
        }
        MenuItem {
            text: qsTr("Date")
            onTriggered: backend.insertDateTime(false)
        }
        MenuItem {
            text: qsTr("Date and time")
            onTriggered: backend.insertDateTime(true)
        }
        Menu {
            title: qsTr("Table")
            enabled: backend.inTable
            MenuItem { text: qsTr("Row above"); onTriggered: backend.insertTableRow(true) }
            MenuItem { text: qsTr("Row below"); onTriggered: backend.insertTableRow(false) }
            MenuItem { text: qsTr("Column before"); onTriggered: backend.insertTableColumn(true) }
            MenuItem { text: qsTr("Column after"); onTriggered: backend.insertTableColumn(false) }
            MenuItem { text: qsTr("Delete row"); onTriggered: backend.removeTableRow() }
            MenuItem { text: qsTr("Delete column"); onTriggered: backend.removeTableColumn() }
        }
    }

    Menu {
        id: formatMenu
        MenuItem {
            text: qsTr("Superscript")
            checkable: true
            checked: backend.superscript
            onTriggered: backend.toggleSuperscript()
        }
        MenuItem {
            text: qsTr("Subscript")
            checkable: true
            checked: backend.subscript
            onTriggered: backend.toggleSubscript()
        }
        Menu {
            title: qsTr("Line spacing")
            MenuItem { text: qsTr("Single"); onTriggered: backend.setLineSpacing(100) }
            MenuItem { text: qsTr("1.15 lines"); onTriggered: backend.setLineSpacing(115) }
            MenuItem { text: qsTr("1.5 lines"); onTriggered: backend.setLineSpacing(150) }
            MenuItem { text: qsTr("Double"); onTriggered: backend.setLineSpacing(200) }
        }
        Menu {
            title: qsTr("Paragraph spacing")
            MenuItem { text: qsTr("Compact"); onTriggered: backend.setParagraphSpacing(0, 4) }
            MenuItem { text: qsTr("Normal"); onTriggered: backend.setParagraphSpacing(0, 8) }
            MenuItem { text: qsTr("Open"); onTriggered: backend.setParagraphSpacing(6, 14) }
        }
        MenuItem { text: qsTr("UPPERCASE"); onTriggered: backend.transformSelectionCase(true) }
        MenuItem { text: qsTr("lowercase"); onTriggered: backend.transformSelectionCase(false) }
        MenuItem {
            text: qsTr("Remove link")
            enabled: backend.currentLink.length > 0
            onTriggered: backend.removeHyperlink()
        }
        MenuItem { text: qsTr("Clear formatting"); onTriggered: backend.clearFormatting() }
        MenuItem { text: qsTr("Print…"); onTriggered: backend.printDocument() }
    }

    Menu {
        id: reviewMenu
        MenuItem {
            objectName: "trackChangesItem"
            text: qsTr("Track changes")
            checkable: true
            checked: backend.trackChanges
            onTriggered: backend.setTrackChanges(!backend.trackChanges)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "acceptChangeItem"
            text: qsTr("Accept change")
            enabled: backend.revisionAtCursor
            onTriggered: backend.acceptChangeAtCursor()
        }
        MenuItem {
            objectName: "rejectChangeItem"
            text: qsTr("Reject change")
            enabled: backend.revisionAtCursor
            onTriggered: backend.rejectChangeAtCursor()
        }
        MenuSeparator {}
        MenuItem {
            objectName: "acceptAllChangesItem"
            text: qsTr("Accept all changes")
            enabled: backend.revisionCount > 0
            onTriggered: backend.acceptAllChanges()
        }
        MenuItem {
            objectName: "rejectAllChangesItem"
            text: qsTr("Reject all changes")
            enabled: backend.revisionCount > 0
            onTriggered: backend.rejectAllChanges()
        }
    }

    Dialog {
        id: symbolDialog
        objectName: "symbolDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Insert symbol")
        standardButtons: Dialog.Close
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        GridLayout {
            columns: 8
            rowSpacing: 6
            columnSpacing: 6

            Repeater {
                model: ["©", "®", "™", "§", "¶", "•", "…", "–", "—", "±", "×", "÷", "≈", "≠", "≤", "≥", "€", "£", "¥", "←", "→", "∞", "✓", "✕"]
                delegate: ToolButton {
                    text: modelData
                    font.pixelSize: 20
                    Layout.preferredWidth: 42
                    Layout.preferredHeight: 38
                    onClicked: {
                        backend.insertText(modelData)
                        symbolDialog.close()
                    }
                }
            }
        }
    }

    Dialog {
        id: tableDialog
        objectName: "tableDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Insert table")
        standardButtons: Dialog.Ok | Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: {
            tableRows.value = 3
            tableColumns.value = 3
        }
        onAccepted: backend.insertTable(tableRows.value, tableColumns.value)

        GridLayout {
            columns: 2
            rowSpacing: 12
            columnSpacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Rows") }
            SpinBox { id: tableRows; from: 1; to: 40; value: 3; editable: true }
            Label { text: qsTr("Columns") }
            SpinBox { id: tableColumns; from: 1; to: 12; value: 3; editable: true }
        }
    }

    Dialog {
        id: linkDialog
        objectName: "linkDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Insert link")
        standardButtons: Dialog.Ok | Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: {
            linkUrl.text = backend.currentLink
            linkText.text = editor.selectedText
            linkUrl.forceActiveFocus()
        }
        onAccepted: backend.insertHyperlink(linkText.text, linkUrl.text)

        GridLayout {
            columns: 2
            rowSpacing: 12
            columnSpacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Address") }
            TextField { id: linkUrl; implicitWidth: 320; placeholderText: "https://example.com" }
            Label { text: qsTr("Text to display") }
            TextField { id: linkText; implicitWidth: 320 }
        }
    }

    Dialog {
        id: commentDialog
        objectName: "commentDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Insert comment")
        standardButtons: Dialog.Ok | Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: {
            commentAuthor.text = ""
            commentText.text = ""
            commentAnchor.text = editor.selectedText
            commentText.forceActiveFocus()
        }
        onAccepted: backend.insertComment(commentText.text, commentAuthor.text)

        GridLayout {
            columns: 2
            rowSpacing: 12
            columnSpacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Author") }
            TextField { id: commentAuthor; implicitWidth: 360 }
            Label {
                id: commentAnchorLabel
                text: qsTr("Anchor text")
                visible: commentAnchor.text.length > 0
            }
            Label {
                id: commentAnchor
                Layout.preferredWidth: 360
                wrapMode: Text.Wrap
                color: win.muted
                visible: text.length > 0
            }
            Label { text: qsTr("Comment") }
            TextArea {
                id: commentText
                implicitWidth: 360
                implicitHeight: 110
                wrapMode: TextEdit.Wrap
            }
        }
    }

    Dialog {
        id: footnoteDialog
        objectName: "footnoteDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Insert footnote")
        standardButtons: Dialog.Ok | Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: {
            footnoteText.text = ""
            footnoteText.forceActiveFocus()
        }
        onAccepted: backend.insertFootnote(footnoteText.text)

        GridLayout {
            columns: 2
            rowSpacing: 12
            columnSpacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Footnote") }
            TextArea {
                id: footnoteText
                implicitWidth: 360
                implicitHeight: 110
                wrapMode: TextEdit.Wrap
            }
        }
    }

    Dialog {
        id: endnoteDialog
        objectName: "endnoteDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Insert endnote")
        standardButtons: Dialog.Ok | Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: {
            endnoteText.text = ""
            endnoteText.forceActiveFocus()
        }
        onAccepted: backend.insertEndnote(endnoteText.text)

        GridLayout {
            columns: 2
            rowSpacing: 12
            columnSpacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Endnote") }
            TextArea {
                id: endnoteText
                implicitWidth: 360
                implicitHeight: 110
                wrapMode: TextEdit.Wrap
            }
        }
    }

    Dialog {
        id: citationDialog
        objectName: "citationDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Insert citation")
        standardButtons: Dialog.Ok | Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        function validate() {
            standardButton(Dialog.Ok).enabled = citationAuthor.text.trim().length > 0
                && citationTitle.text.trim().length > 0 && citationYear.text.trim().length > 0
        }
        onOpened: {
            citationAuthor.text = ""
            citationTitle.text = ""
            citationYear.text = ""
            citationKey.text = ""
            validate()
            citationAuthor.forceActiveFocus()
        }
        onAccepted: backend.insertCitation(citationAuthor.text, citationTitle.text, citationYear.text, citationKey.text)

        GridLayout {
            columns: 2
            rowSpacing: 12
            columnSpacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Author") }
            TextField { id: citationAuthor; objectName: "citationAuthor"; implicitWidth: 330; onTextChanged: citationDialog.validate() }
            Label { text: qsTr("Title") }
            TextField { id: citationTitle; objectName: "citationTitle"; implicitWidth: 330; onTextChanged: citationDialog.validate() }
            Label { text: qsTr("Year") }
            TextField { id: citationYear; objectName: "citationYear"; implicitWidth: 330; onTextChanged: citationDialog.validate() }
            Label { text: qsTr("Key (optional)") }
            TextField { id: citationKey; objectName: "citationKey"; implicitWidth: 330; placeholderText: "lovelace1843" }
        }
    }

    Dialog {
        id: equationDialog
        objectName: "equationDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Insert equation")
        standardButtons: Dialog.Ok | Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        function validate() {
            standardButton(Dialog.Ok).enabled = equationText.text.trim().length > 0
        }
        onOpened: {
            equationText.text = ""
            validate()
            equationText.forceActiveFocus()
        }
        onAccepted: backend.insertEquation(equationText.text)

        GridLayout {
            columns: 2
            rowSpacing: 12
            columnSpacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Equation") }
            TextField {
                id: equationText
                objectName: "equationText"
                implicitWidth: 420
                placeholderText: "x = (-b ± √(b² - 4ac)) / 2a"
                onTextChanged: equationDialog.validate()
            }
        }
    }

    FileDialog {
        id: openDialog
        title: qsTr("Open document")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Documents (*.docx *.doc *.odt *.rtf *.html *.htm *.txt *.md)"), qsTr("All files (*)")]
        onAccepted: backend.openDocument(selectedFile)
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Save document")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "docx"
        nameFilters: [qsTr("Word document (*.docx)"), qsTr("HTML document (*.html)"), qsTr("Plain text (*.txt)"), qsTr("Legacy Word (*.doc)"), qsTr("Rich Text Format (*.rtf)"), qsTr("OpenDocument text (*.odt)")]
        onAccepted: backend.saveDocument(selectedFile)
    }

    FileDialog {
        id: pdfDialog
        title: qsTr("Export PDF")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "pdf"
        nameFilters: [qsTr("PDF document (*.pdf)")]
        onAccepted: backend.exportPdf(selectedFile)
    }

    FileDialog {
        id: imageDialog
        title: qsTr("Insert image")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Images (*.png *.jpg *.jpeg *.webp *.gif *.bmp *.svg)"), qsTr("All files (*)")]
        onAccepted: backend.insertImage(selectedFile)
    }

    FileDialog {
        id: videoDialog
        title: qsTr("Insert video")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Videos (*.mp4 *.mov *.mkv *.webm *.avi *.m4v)"), qsTr("All files (*)")]
        onAccepted: backend.insertVideo(selectedFile)
    }

    FileDialog {
        id: mergeCsvDialog
        title: qsTr("Choose mail merge data")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("CSV data (*.csv)"), qsTr("All files (*)")]
        onAccepted: {
            mergeFolderDialog.csvPath = selectedFile
            mergeFolderDialog.open()
        }
    }

    FolderDialog {
        id: mergeFolderDialog
        property url csvPath
        title: qsTr("Choose merge output folder")
        onAccepted: backend.mailMerge(csvPath, selectedFolder)
    }

    ColorDialog {
        id: textColorDialog
        title: qsTr("Text color")
        onAccepted: backend.setTextColor(selectedColor)
    }

    ColorDialog {
        id: highlightDialog
        title: qsTr("Highlight color")
        onAccepted: backend.setHighlightColor(selectedColor)
    }

    Dialog {
        id: newDialog
        objectName: "newDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Start a new document?")
        standardButtons: Dialog.Yes | Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        contentItem: Item {
            implicitWidth: 340
            implicitHeight: newDialogLabel.implicitHeight
            Label {
                id: newDialogLabel
                width: parent.width
                text: backend.dirty ? qsTr("The current document has unsaved changes.") : qsTr("Replace the current document with a clean sheet?")
                wrapMode: Text.Wrap
            }
        }
        onAccepted: backend.newDocument()
    }

    Dialog {
        id: discardDialog
        objectName: "discardDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Unsaved changes")
        standardButtons: Dialog.Cancel
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            spacing: 16
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.preferredWidth: 360
                text: qsTr("Save this document before closing, or discard the changes.")
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                Button {
                    text: qsTr("Discard")
                    onClicked: {
                        backend.newDocument()
                        discardDialog.close()
                        Qt.quit()
                    }
                }
                Button {
                    id: dialogSaveButton
                    text: qsTr("Save")
                    highlighted: true
                    onClicked: {
                        discardDialog.close()
                        if (backend.filePath)
                            backend.saveDocument()
                        else
                            saveDialog.open()
                    }
                    contentItem: Label {
                        text: dialogSaveButton.text
                        font: dialogSaveButton.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Button {
                    text: qsTr("Cancel")
                    onClicked: discardDialog.close()
                }
            }
        }
    }

    Dialog {
        id: statisticsDialog
        objectName: "statisticsDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Document statistics")
        standardButtons: Dialog.Close
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        GridLayout {
            columns: 2
            rowSpacing: 9
            columnSpacing: 28
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Words"); color: win.muted }
            Label { text: backend.wordCount; font.weight: Font.DemiBold }
            Label { text: qsTr("Characters"); color: win.muted }
            Label { text: backend.characterCount; font.weight: Font.DemiBold }
            Label { text: qsTr("Characters without spaces"); color: win.muted }
            Label { text: backend.characterNoSpacesCount; font.weight: Font.DemiBold }
            Label { text: qsTr("Paragraphs"); color: win.muted }
            Label { text: backend.paragraphCount; font.weight: Font.DemiBold }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                text: qsTr("Ixel shortcuts")
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            Repeater {
                model: [
                    { keys: "Ctrl+S", action: qsTr("Save") },
                    { keys: "Ctrl+O", action: qsTr("Open a document") },
                    { keys: "Ctrl+P", action: qsTr("Print") },
                    { keys: "Ctrl+Shift+P", action: qsTr("Export a PDF") },
                    { keys: "Ctrl+B / I / U", action: qsTr("Bold, italic, underline") },
                    { keys: "Ctrl+Shift+I", action: qsTr("Insert an image") },
                    { keys: "Ctrl+Shift+M", action: qsTr("Insert a video") },
                    { keys: "Ctrl+Shift+F", action: qsTr("Enter or leave Focused mode") },
                    { keys: "Ctrl+F / Ctrl+H", action: qsTr("Find and replace") },
                    { keys: "Ctrl+K", action: qsTr("Insert a link") },
                    { keys: "Ctrl+Return", action: qsTr("Insert a page break") },
                    { keys: "Ctrl+L / E / R / J", action: qsTr("Align left, center, right, justify") },
                    { keys: "F1", action: qsTr("Show or hide this help") },
                    { keys: "Ctrl+Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 150
                        text: modelData.keys
                        color: theme.accent
                        font.weight: Font.DemiBold
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
