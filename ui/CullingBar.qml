import QtQuick
import QtQuick.Controls
import Glancelot

// C2A (META-05): the marks of the photo on the canvas, to see and to click, and what the rating keys do there. In the grid the keys
// belong to PhotoGrid. The commands arrive here also while the bar is hidden, so it is always instantiated. While photos are compared
// (C3) the keys mean the selected one, and CompareView shows the marks.
Item {
    id: bar
    required property var host
    required property rect area             // what no panel covers
    property bool allowed: true             // the window's controls show, and there is a canvas
    property bool pointed: false            // the pointer is over the photo
    readonly property var culling: viewer.culling
    readonly property var marks: culling.shown
    readonly property bool hasPhoto: marks.path !== undefined && (host.comparing || blockedStates.indexOf(host.previewState) < 0) // that state is the open photo's
    readonly property var blockedStates: ["loading-folder", "no-folder", "inaccessible", "empty", "none", "folder", "unsupported"]
    readonly property int stars: marks.rating > 0 ? marks.rating : 0
    readonly property bool held: hover.hovered || host.focusWithin(bar)
    readonly property real room: Math.max(0, area.width - 2 * Theme.gapMd - 2 * Theme.gapSm)
    readonly property int mostRows: room >= 8 * target + Theme.gapMd ? 3 : 4 // stars and flags beside each other, or not
    readonly property bool fits: room >= 5 * target && area.height >= mostRows * (target + Theme.gapMd) + 2 * edge
    // Beside the grid the window's controls never hide, so there the bar comes with the pointer or a key.
    readonly property bool shown: allowed && hasPhoto && fits
                                  && (!host.combinedMode || pointed || held || feedbackTimer.running)
    readonly property bool inUse: shown && held // the window's controls stay
    readonly property real edge: area.height < 200 * Theme.textScale ? Theme.gapSm : Theme.gapLg
    readonly property int glyphSize: Theme.glyphSize
    readonly property int target: (Theme.largeTargets ? Theme.buttonWidth : Theme.buttonWidth - Theme.gapXs) + glyphSize - Theme.iconSize
    readonly property bool saying: feedback.visible
    readonly property real noticeFloor: feedback.visible ? y + (shown ? Math.min(0, feedback.y) : feedback.y) : shown ? y : Infinity // where a notice has to end
    // Large text in a narrow place: the four labels share a row of it, and another program's label shows only where it has room beside them.
    readonly property real labelMost: Math.floor((room - (otherLabelSign.wanted ? otherLabelSign.implicitWidth : 0)) / 4)
    // The same for what a person presses: it keeps clear of a bar that only waits for the pointer too, or it would move away under it.
    readonly property real pressFloor: Math.min(noticeFloor, allowed && fits ? y : Infinity)
    signal noticeRequested(string text, string kind, bool keep, var group) // `group`: undefined, or as in DeleteFlow.joinNotice()
    signal noticeRestated(string group, var say) // as in DeleteFlow.restateNotice()

    width: Math.min(flow.oneRow, room) + 2 * Theme.gapSm
    height: flow.implicitHeight + 2 * Theme.gapXs
    x: Math.round(area.x + (area.width - width) / 2)
    y: area.y + area.height - height - edge

    HoverHandler { id: hover } // here and not in the surface, which would lose the pointer by hiding
    function reasonForNone() { return viewer.loading ? qsTr("The photo is still loading. Press the key again when it shows.") : qsTr("Open a photo first.") }
    function mark(id) {
        if (!hasPhoto) { noticeRequested(reasonForNone(), "info", false, undefined); return }
        if (host.heldBack) { noticeRequested(host.heldBackText, "info", false, undefined); return } // D3
        host.wakeHud() // the bar stays while it is used, by touch too
        if (culling.advance && !host.comparing) host.stopSlideshow()
        culling.markShown(id, !host.comparing) // says so itself when it can't. The next photo would end a comparison
    }
    function goToUnreviewed() { host.wakeHud(); host.stopSlideshow(); culling.findUnreviewed(viewer.filePath, true) }

    Connections {
        target: viewer
        function onViewCommand(id) {
            if (id === "clear-tags") { // C2B, wherever the keys are
                const tagged = bar.culling.tagged
                bar.culling.clearTags()
                bar.noticeRequested(tagged === 0 ? qsTr("No photo is tagged.") : tagged === 1 ? qsTr("The tag of 1 photo is removed.")
                                    : qsTr("The tags of %1 photos are removed.").arg(tagged.toLocaleString(Qt.locale(), "f", 0)), "info", false, undefined)
            }
            if (bar.host.gridScope) return
            if (id === "next-unreviewed") bar.goToUnreviewed()
            else if (bar.culling.isMark(id)) bar.mark(id)
        }
    }
    Connections {
        target: bar.culling
        function onMarked(text, path, count) {
            surface.Accessible.announce(text)
            if (bar.host.gridScope || bar.host.comparing) return
            feedback.path = path
            feedback.text = text
            feedbackTimer.restart()
        }
        function onUnreviewedFound(path) { if (!bar.host.gridScope && !bar.host.comparing) viewer.preview(path, true) } // CLOUD-FILES: fetched like the photo of a step
        function onNoneUnreviewed(text) { if (!bar.host.gridScope && !bar.host.comparing) bar.noticeRequested(text, "info", false, undefined) }
        function onNotice(text, alert, keep) { bar.noticeRequested(text, keep ? "warning" : alert ? "alert" : "info", keep, undefined) }
        function onTold(id, text, about) {
            bar.noticeRequested(text, about === "lost" ? "alert" : "warning", true,
                                { id: "marks " + about, name: id, say: ids => bar.culling.toldSince(ids[0]), closed: ids => bar.culling.noticeClosed(ids[ids.length - 1]) })
        }
        // C2B: in the grid the header shows it. Here nothing does, and next and previous pass photos by.
        function onFilterChanged() {
            const filter = bar.culling.filter
            if (filter.length && !bar.host.paneAvailable("grid")) bar.noticeRequested(qsTr("Next and Previous show only: %1").arg(bar.culling.filterName(filter)), "info", false, undefined)
        }
        function onLostChanged() { bar.noticeRestated("marks lost", ids => bar.culling.toldSince(ids[0])) }
    }

    component MarkButton: UiButton {
        id: button
        property string command: ""
        property string glyph: ""
        property bool solid: false
        iconOnly: true
        implicitWidth: bar.target
        implicitHeight: bar.target
        cornerRadius: Theme.radiusSmall
        focusPolicy: Qt.TabFocus // a click leaves the keys with the photo
        onVisibleChanged: if (!visible && activeFocus) bar.host.focusContent() // the bar or its reason has gone, and the keyboard goes back to the photo
        tip: command.length ? bar.host.withShortcut(text, command) : text
        MarkGlyph {
            anchors.centerIn: parent
            visible: button.glyph.length > 0
            size: bar.glyphSize
            name: button.glyph
            solid: button.solid
            color: !button.solid ? Theme.muted : button.glyph === "reject" ? Theme.danger : Theme.text
        }
    }

    // A sign that has something to say. Its text shows beside it under the pointer and when the keyboard is there, and a press or a tap
    // puts it where the notices are.
    component SignButton: MarkButton {
        ToolTip.visible: (hovered || visualFocus) && visible
        onClicked: bar.noticeRequested(text, "info", false, undefined)
    }

    Rectangle {
        id: surface
        objectName: "cullingBar"
        anchors.fill: parent
        visible: bar.shown
        radius: Theme.radiusControl
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.border
        Accessible.role: Accessible.ToolBar
        Accessible.name: qsTr("Rating and sorting")
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons } // nothing between the buttons pans the photo
        Flow { // one row, or more in a narrow window and with large controls
            id: flow
            readonly property real oneRow: Math.ceil(starRow.width + flagRow.width + labelRow.width + stepRow.width + 3 * spacing) + 1 // a fraction must not wrap it
            anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: Theme.gapSm; rightMargin: Theme.gapSm; topMargin: Theme.gapXs }
            spacing: Theme.gapMd
            Row {
                id: starRow
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Stars")
                Repeater {
                    model: 5
                    delegate: MarkButton {
                        required property int index
                        readonly property bool isRating: bar.stars === index + 1
                        objectName: "cullingStar" + (index + 1)
                        command: isRating ? "rate-0" : "rate-" + (index + 1) // the star that ends the row takes the stars away again
                        text: isRating ? qsTr("Remove the stars") : index === 0 ? qsTr("Rate 1 star") : qsTr("Rate %1 stars").arg(index + 1)
                        glyph: "star"
                        solid: index < bar.stars
                        Accessible.checkable: true
                        Accessible.checked: isRating
                        onClicked: bar.mark(command)
                    }
                }
            }
            Row {
                id: flagRow
                MarkButton {
                    objectName: "cullingPick"
                    selected: bar.marks.picked === true
                    solid: selected
                    glyph: "pick"
                    text: selected ? qsTr("Remove the pick") : qsTr("Mark as pick")
                    command: selected ? "flag-none" : "flag-pick"
                    Accessible.checkable: true
                    Accessible.checked: selected
                    onClicked: bar.mark(command)
                }
                MarkButton {
                    objectName: "cullingReject"
                    selected: bar.marks.rejected === true
                    solid: selected
                    glyph: "reject"
                    text: selected ? qsTr("Remove the rejection") : qsTr("Mark as rejected")
                    command: selected ? "flag-none" : "flag-reject"
                    Accessible.checkable: true
                    Accessible.checked: selected
                    onClicked: bar.mark(command)
                }
                MarkButton { // C2B
                    objectName: "cullingTag"
                    selected: bar.marks.tagged === true
                    solid: selected
                    glyph: "tag"
                    text: selected ? qsTr("Remove the tag") : qsTr("Tag for this session. Nothing is written to a file")
                    command: "toggle-tag"
                    Accessible.checkable: true
                    Accessible.checked: selected
                    onClicked: bar.mark(command)
                }
            }
            Row {
                id: labelRow
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("Colour label")
                Repeater {
                    model: [{ id: "red", initial: qsTr("R", "initial of Red"), set: qsTr("Add the red label"), unset: qsTr("Remove the red label") },
                            { id: "yellow", initial: qsTr("Y", "initial of Yellow"), set: qsTr("Add the yellow label"), unset: qsTr("Remove the yellow label") },
                            { id: "green", initial: qsTr("G", "initial of Green"), set: qsTr("Add the green label"), unset: qsTr("Remove the green label") },
                            { id: "blue", initial: qsTr("B", "initial of Blue"), set: qsTr("Add the blue label"), unset: qsTr("Remove the blue label") }]
                    delegate: MarkButton {
                        id: labelButton
                        required property var modelData
                        objectName: "cullingLabel-" + modelData.id
                        implicitWidth: Math.max(bar.target, Math.min(ownMark.implicitWidth + 2 * Theme.gapXs, bar.labelMost))
                        selected: bar.marks.labelId === modelData.id
                        text: selected ? modelData.unset : modelData.set
                        command: "label-" + modelData.id
                        LabelMark { id: ownMark; anchors.centerIn: parent; labelId: labelButton.modelData.id; initial: labelButton.modelData.initial }
                        Accessible.checkable: true
                        Accessible.checked: selected
                        onClicked: bar.mark(command)
                    }
                }
                SignButton { // a label from another program that has no button here
                    id: otherLabelSign
                    objectName: "cullingOtherLabelSign"
                    readonly property bool wanted: ["", "red", "yellow", "green", "blue"].indexOf(bar.marks.labelId || "") < 0 && bar.room >= 5 * (bar.target + 2 * Theme.gapXs)
                    visible: wanted
                    implicitWidth: Math.max(bar.target, otherMark.implicitWidth + 2 * Theme.gapXs)
                    text: qsTr("Label: %1").arg(bar.marks.label || "")
                    LabelMark { id: otherMark; objectName: "cullingOtherLabel"; anchors.centerIn: parent; labelId: bar.marks.labelId || ""; initial: bar.marks.labelInitial || "" }
                }
            }
            Row {
                id: stepRow
                spacing: Theme.gapXs
                SignButton {
                    objectName: "cullingConflict"
                    visible: bar.marks.conflicting === true
                    text: qsTr("The saved marks of this photo contradict each other. Set its stars, flag and label again to settle that.")
                    UiIcon { anchors.centerIn: parent; size: bar.glyphSize; name: "alert" }
                }
                Label {
                    id: countLabel
                    objectName: "cullingProgress"
                    visible: bar.culling.progressKnown && implicitWidth <= bar.room - 2 * bar.target - 2 * parent.spacing
                    height: bar.target
                    leftPadding: Theme.textScale > 1 ? Theme.gapXs : 0 // in line with the marks above it when the bar has several rows
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    readonly property string reviewed: bar.culling.reviewed.toLocaleString(Qt.locale(), "f", 0)
                    readonly property string total: bar.culling.total.toLocaleString(Qt.locale(), "f", 0)
                    text: (bar.culling.counting ? qsTr("%1 of %2 reviewed so far") : qsTr("%1 of %2 reviewed")).arg(reviewed).arg(total)
                    color: Theme.muted
                    font.pixelSize: Theme.textSmall
                    font.features: { "tnum": 1 }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
                MarkButton {
                    objectName: "cullingNextUnreviewed"
                    text: qsTr("Next unreviewed photo")
                    command: "next-unreviewed"
                    UiIcon { anchors.centerIn: parent; size: bar.glyphSize; name: bar.host.rtl ? "chevron-left" : "chevron-right" }
                    onClicked: bar.goToUnreviewed()
                }
                MarkButton {
                    id: advanceButton
                    objectName: "cullingAdvanceButton"
                    selected: bar.culling.advance
                    text: selected ? qsTr("After a mark: goes to the next photo") : qsTr("After a mark: stays on this photo")
                    Row {
                        anchors.centerIn: parent
                        spacing: -Theme.gapXs
                        MarkGlyph { anchors.verticalCenter: parent.verticalCenter; size: bar.glyphSize - Theme.gapXs; solid: advanceButton.selected; color: solid ? Theme.text : Theme.muted }
                        UiIcon { anchors.verticalCenter: parent.verticalCenter; size: bar.glyphSize; name: bar.host.rtl ? "chevron-left" : "chevron-right"; color: advanceButton.selected ? Theme.text : Theme.muted }
                    }
                    Accessible.role: Accessible.CheckBox
                    Accessible.checkable: true
                    Accessible.checked: selected
                    Accessible.name: qsTr("Go to the next photo after a mark")
                    onClicked: bar.culling.advance = !bar.culling.advance
                }
            }
        }
    }
    // What a key did, where the bar doesn't say it: the bar is hidden, or it shows the next photo already.
    Rectangle {
        id: feedback
        objectName: "cullingFeedback"
        property string text: ""
        property string path: ""
        readonly property bool elsewhere: bar.host.pathKey(bar.marks.path || "") !== bar.host.pathKey(path)
        readonly property bool comparing: bar.host.comparing
        readonly property bool wanted: feedbackTimer.running && !bar.host.gridScope && !comparing && (!bar.shown || elsewhere)
        onComparingChanged: feedbackTimer.stop() // what it says is about a photo from before, also when the comparison ends
        // Above a high bar in a low window there is no room. Then it is in the bar's last row for that moment, over the count or beside the
        // buttons, whichever is wider, and never over a button. Where a photo's name has no room there, it says only what the key did.
        readonly property real overCount: countLabel.visible ? countLabel.width : 0
        readonly property real besideButtons: (bar.host.rtl ? stepRow.x : flow.width - stepRow.x - stepRow.width) - Theme.gapSm
        readonly property real placeInBar: Math.max(overCount, besideButtons)
        readonly property bool inBar: bar.shown && bar.y - height - Theme.gapSm < bar.area.y && placeInBar >= 3 * Theme.textSmall
        readonly property int padding: inBar ? Theme.gapXs : Theme.gapMd
        width: inBar ? placeInBar : Math.min(feedbackText.implicitWidth + 2 * padding, bar.area.width - 2 * Theme.gapMd)
        height: Math.ceil(feedbackLine.height) + 2 * Theme.gapXs // not from the label: its text depends on whether this is in the bar
        x: !inBar ? (bar.width - width) / 2 : flow.x + (overCount >= besideButtons ? stepRow.x + countLabel.x : bar.host.rtl ? 0 : flow.width - width)
        y: inBar ? flow.y + stepRow.y + (stepRow.height - height) / 2 : bar.shown ? -height - Theme.gapSm : bar.height - height
        visible: opacity > 0 && !comparing // it doesn't fade out over the compared photos
        opacity: wanted ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
        radius: Theme.radiusControl
        color: Theme.surface
        border.width: Theme.borderWidth
        border.color: Theme.border
        Accessible.ignored: true // it is announced
        Label {
            id: feedbackText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 2 * parent.padding)
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            readonly property string named: bar.host.fillText(qsTr("%1: %2"), [bar.host.shownName(feedback.path), feedback.text])
            FontMetrics { id: feedbackLine; font: feedbackText.font }
            TextMetrics { id: namedRoom; font: feedbackText.font; text: feedbackText.named }
            text: feedback.elsewhere && !(feedback.inBar && namedRoom.advanceWidth > feedback.placeInBar - 2 * Theme.gapXs) ? named : feedback.text
            color: Theme.text
            font.pixelSize: Theme.textSmall
        }
        Timer { id: feedbackTimer; objectName: "cullingFeedbackTimer"; interval: 1200 }
    }
}
