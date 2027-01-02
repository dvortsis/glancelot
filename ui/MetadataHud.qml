import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

Rectangle {
    id: root
    color: Theme.surface
    clip: true

    property var model: null
    property var capabilities: null // D2: null in a program without the model
    property bool showAll: false    // META-01-FULL: all details instead of the overview; stays from photo to photo
    property string about: ""        // C3: the photo that these details are of, while the window shows others side by side
    property var place: null         // F3: the MapFlow, which knows the position of the open photo
    signal closeRequested()

    component Fact: Text {
        textFormat: Text.PlainText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.textSmall
        color: Theme.muted
        wrapMode: Text.Wrap
        visible: text.length > 0
        Layout.fillWidth: true
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }

    component ViewButton: UiButton {
        Accessible.role: Accessible.RadioButton
        Accessible.checkable: true
        Accessible.checked: selected
        implicitHeight: Math.max(Theme.controlHeight, Math.round(Theme.textBody * 1.6)) // a line of large text is higher than the control
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }

    component PlaceButton: UiButton { // F3: in a narrow panel its text takes a second line
        id: placeButton
        variant: "outline"
        implicitHeight: Math.max(Theme.controlHeight, Math.ceil(implicitContentHeight) + 2 * Theme.gapXs)
        Layout.fillWidth: true
        Layout.fillHeight: true // as high as the other one
        Layout.minimumWidth: 0
        contentItem: Text {
            textFormat: Text.PlainText
            text: placeButton.text
            font: placeButton.font
            color: placeButton.foreground
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    component PageIcon: UiIcon { // isn't drawn while it is scrolled out of sight: the software renderer doesn't cut off a shape that lies wholly outside the page
        id: glyph
        opacity: {
            if (!page.visible || !page.overflows) return 1
            let top = -page.contentY
            for (let at = glyph; at && at !== page.contentItem; at = at.parent) top += at.y
            return top + height > 0 && top < page.height ? 1 : 0
        }
    }

    Binding { // the list has rows only while it can be seen
        target: root.model ? root.model.details : null
        when: root.model !== null
        property: "active"
        value: root.showAll && root.visible
    }

    property string copiedMessage: ""
    Timer {
        id: copyTimer
        interval: 1800
        onTriggered: root.copiedMessage = ""
    }

    function showCopied(msg) {
        root.copiedMessage = msg
        copyTimer.restart()
    }

    Rectangle {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: Theme.borderWidth
        color: Theme.border
    }

    Rectangle { // the overview has the keys
        visible: page.visible && page.activeFocus
        x: column.x + page.x - Theme.gapXs
        y: column.y + page.y - Theme.gapXs
        width: page.width + 2 * Theme.gapXs
        height: page.height + 2 * Theme.gapXs
        color: "transparent"
        radius: Theme.radiusControl
        border.width: Theme.focusWidth
        border.color: Theme.focusRing
    }

    ColumnLayout {
        id: column
        anchors.fill: parent
        anchors.margins: Theme.gapMd
        spacing: Theme.gapSm

        // Header
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gapSm

            UiIcon {
                name: "info"
                size: Theme.iconSize
                color: Theme.primary
            }

            Text {
                textFormat: Text.PlainText
                text: qsTr("Metadata")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textTitle
                font.bold: true
                color: Theme.text
                elide: Text.ElideRight // longer translations give way to the actions instead of overlapping them
                Layout.fillWidth: true
                Layout.minimumWidth: 0
            }

            UiButton {
                visible: root.model && root.model.hasMetadata
                text: root.copiedMessage.length > 0 ? root.copiedMessage : qsTr("Copy Summary")
                tip: qsTr("Copy summary of camera, exposure, and image details")
                onClicked: {
                    if (root.model) {
                        root.model.copySummary()
                        root.showCopied(qsTr("Copied!"))
                    }
                }
            }

            UiButton {
                // Icon-only like UiDialog's close button: a named, compact control that leaves room for the title.
                text: qsTr("Close metadata inspector")
                iconName: "close"
                iconOnly: true
                tip: qsTr("Close metadata inspector (I)")
                onClicked: root.closeRequested()
            }
        }

        // All below the header. Where it doesn't fit, as with large text in a small window, it scrolls, and the two lists keep some lines.
        Flickable {
            id: page
            objectName: "metadataPage"
            readonly property bool overflows: sheet.implicitHeight > height + 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: Math.max(Theme.controlHeight, Math.round(Theme.textBody * 1.6)) // a button can always be seen
            contentWidth: width
            contentHeight: sheet.height
            clip: true
            interactive: overflows
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            activeFocusOnTab: overflows && !root.showAll || activeFocus // so that the keys can read it to its end. The list of all details has its own
            Accessible.role: Accessible.Pane
            Accessible.name: root.showAll ? qsTr("All details") : qsTr("Overview")
            Accessible.focusable: activeFocusOnTab
            onOverflowsChanged: { if (!overflows) contentY = 0; Qt.callLater(revealFocus) }
            onHeightChanged: Qt.callLater(revealFocus)
            onContentHeightChanged: Qt.callLater(revealFocus) // a view that has just been chosen may grow only after one of its buttons got the focus
            function scrollTo(y) { contentY = Math.max(0, Math.min(contentHeight - height, y)) }
            // The control in here that has the focus, and its place; the list of all details as a whole. It follows every move of the layout (as UiDialog.Body).
            // After a click on "All details" it is the list: that is what the person wants to see. Who uses the keys still has the button in sight.
            readonly property var focused: {
                const clicked = inspector.active && allButton.activeFocus && !allButton.down && allButton.focusReason === Qt.MouseFocusReason
                const item = clicked ? inspector : Window.activeFocusItem
                let top = 0
                let part = item
                for (let at = item; at !== sheet; at = at.parent) {
                    if (!at || at === tagList) return { item: null }
                    if (at === inspector) { part = at; top = 0 }
                    top += at.y
                }
                return { item: item, top: top, height: part.height }
            }
            onFocusedChanged: Qt.callLater(revealFocus)
            // A button that was clicked isn't moved: it would go away under the pointer before the release. A line of the list takes the focus
            // only after the release, and then the list comes into sight.
            function revealFocus() {
                if (!overflows || !focused.item || focused.item.focusReason === Qt.MouseFocusReason) return
                const bottom = focused.top + focused.height
                if (focused.top < contentY || focused.height > height) scrollTo(focused.height > height ? focused.top : Math.max(focused.top - Theme.gapSm, bottom - height))
                else if (bottom > contentY + height) scrollTo(Math.min(focused.top, bottom + Theme.gapSm - height))
            }
            // Undefined for a key that isn't its own, or one that a button in it has.
            function target(event) {
                if (!activeFocus || !overflows || event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier | Qt.ShiftModifier)) return undefined
                const line = 3 * Theme.textSmall, most = Math.max(line, height - line)
                return ({
                    [Qt.Key_Up]: contentY - line, [Qt.Key_Down]: contentY + line, [Qt.Key_PageUp]: contentY - most, [Qt.Key_PageDown]: contentY + most,
                    [Qt.Key_Home]: 0, [Qt.Key_End]: contentHeight
                })[event.key]
            }
            Keys.onShortcutOverride: event => event.accepted = target(event) !== undefined
            Keys.onPressed: event => {
                const to = target(event)
                event.accepted = to !== undefined
                if (event.accepted) scrollTo(to)
            }
            ScrollBar.vertical: UiScrollBar { // in the margin, and always there when there is more
                objectName: "metadataPageBar"
                parent: root
                visible: page.visible && page.overflows
                policy: ScrollBar.AlwaysOn
                x: column.x + page.x + (mirrored ? -width - Theme.gapXxs : page.width + Theme.gapXxs)
                y: column.y + page.y
                height: page.height
            }
        ColumnLayout {
            id: sheet
            width: page.width
            height: Math.max(page.height, implicitHeight)
            spacing: Theme.gapSm

        Fact {
            objectName: "metadataAbout"
            text: root.about.length ? qsTr("Details of %1, which was open before you compared photos.").replace("%1", () => root.about) : ""
        }

        // META-01-FULL: the overview, or all details with the raw tags
        GridLayout {
            objectName: "metadataViews"
            visible: viewer.fileCount > 0
            columns: width >= overviewButton.implicitWidth + allButton.implicitWidth + columnSpacing ? 2 : 1 // large text in a narrow panel
            columnSpacing: Theme.gapXs
            rowSpacing: Theme.gapXs
            Layout.fillWidth: true
            Layout.fillHeight: false
            ViewButton { id: overviewButton; objectName: "metadataOverview"; text: qsTr("Overview"); selected: !root.showAll; onClicked: root.showAll = false }
            ViewButton { id: allButton; objectName: "metadataAll"; text: qsTr("All details"); selected: root.showAll; onClicked: root.showAll = true }
        }
        Loader {
            id: inspector
            objectName: "metadataInspector"
            active: root.showAll && root.model !== null
            visible: active
            readonly property real least: Math.min(page.height, 12 * Theme.textSmall) // it scrolls by itself, so the page needn't be higher than that
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: least
            Layout.preferredHeight: least
            sourceComponent: MetadataInspector {
                details: root.model.details
                loading: root.model.loading
                onCopied: root.showCopied(qsTr("Copied!"))
            }
        }

        ColumnLayout { // the overview
            visible: !root.showAll
            spacing: Theme.gapSm
            Layout.fillWidth: true
            Layout.fillHeight: true

        // Fast Overview / Camera & Exposure Card
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: cardLayout.implicitHeight + Theme.gapMd * 2
            color: Theme.background
            radius: Theme.radiusControl
            border.color: Theme.border
            border.width: Theme.borderWidth
            visible: root.model && root.model.hasMetadata

            ColumnLayout {
                id: cardLayout
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.gapMd
                spacing: Theme.gapXs

                Text {
                    textFormat: Text.PlainText
                    text: root.model ? root.model.cameraSummary : ""
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textBody
                    font.bold: true
                    color: Theme.text
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    visible: text.length > 0 // the model leaves the summary empty when there is no camera
                }

                Text {
                    objectName: "exposureSummary"
                    textFormat: Text.PlainText
                    text: root.model ? root.model.exposureSummary : ""
                    font.family: Theme.monoFamily
                    font.pixelSize: Theme.textSmall
                    color: Theme.text
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    visible: text.length > 0
                }

                Text {
                    textFormat: Text.PlainText
                    text: root.model ? root.model.dimensionsSummary : ""
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textSmall
                    color: Theme.muted
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    visible: text.length > 0
                }

                ColumnLayout { // F3: the position, and what can be done with it
                    objectName: "metadataPlace"
                    visible: root.model !== null && root.model.hasGps
                    spacing: Theme.gapXs
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    RowLayout {
                        spacing: Theme.gapXs
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        PageIcon {
                            name: "map-pin"
                            size: 14
                            color: Theme.muted
                            Layout.alignment: Qt.AlignTop
                        }
                        Text {
                            objectName: "metadataPosition"
                            textFormat: Text.PlainText
                            text: root.model ? root.model.locationSummary : ""
                            font.family: Theme.monoFamily
                            font.pixelSize: Theme.textCaption
                            color: Theme.text
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                    }
                    Fact {
                        objectName: "metadataNoPlace"
                        text: root.place !== null && root.place.problem === "zero" ? root.place.reason : ""
                    }
                    GridLayout {
                        visible: root.place !== null && root.place.problem !== "zero"
                        columns: width >= mapButton.implicitWidth + coordinatesButton.implicitWidth + columnSpacing ? 2 : 1
                        columnSpacing: Theme.gapXs
                        rowSpacing: Theme.gapXs
                        Layout.fillWidth: true
                        Layout.fillHeight: false
                        PlaceButton {
                            id: mapButton
                            objectName: "metadataShowOnMap"
                            enabled: root.place !== null && root.place.problem === ""
                            text: qsTr("Show on map")
                            tip: qsTr("Opens a map website in your browser")
                            onClicked: root.place.show(mapButton)
                        }
                        PlaceButton {
                            id: coordinatesButton
                            objectName: "metadataCopyCoordinates"
                            enabled: mapButton.enabled
                            text: qsTr("Copy coordinates")
                            tip: root.place !== null ? root.place.shownCoordinates : ""
                            onClicked: if (root.place.copy()) root.showCopied(qsTr("Copied!"))
                        }
                    }
                }
            }
        }

        // D2: how this photo is shown, and what holds for its folder. Also without metadata.
        ColumnLayout {
            id: shownAs
            objectName: "metadataShownAs"
            // Reading the summary is what makes this look again when a fact changes.
            readonly property string colours: root.capabilities ? root.capabilities.colourSummary : ""
            readonly property var source: root.capabilities && root.capabilities.colourSummary.length ? root.capabilities.item("colour.source") : ({})
            // The decoder tells only of the first page of a document.
            readonly property bool pages: viewer.animationController.frameCount > 1 && !viewer.animationController.isAnimated
            visible: root.capabilities !== null && viewer.imageTier.length > 0 && root.about.length === 0 // there is a photo, and it is shown
            spacing: Theme.gapXxs
            Layout.fillWidth: true
            Layout.fillHeight: false // the room belongs to the list
            Fact {
                objectName: "metadataDetail"
                text: viewer.imageTier === "full" ? qsTr("Shown in full detail.") : viewer.imageTier === "fit" ? qsTr("Shown scaled to the window.")
                    : viewer.imageTier === "preview" ? qsTr("Shows the preview inside the file.") : ""
            }
            Fact {
                objectName: "metadataColours"
                text: shownAs.source.detail ? (shownAs.pages ? qsTr("First page: %1. %2") : qsTr("%1. %2")).arg(shownAs.source.detail).arg(shownAs.colours) : shownAs.colours
            }
            Fact {
                objectName: "metadataBitDepth"
                text: qsTr("Bits per colour: unknown")
            }
            RowLayout {
                objectName: "metadataReadOnly"
                visible: root.capabilities !== null && root.capabilities.sourceReadOnly === "yes"
                spacing: Theme.gapXs
                Layout.fillWidth: true
                Layout.fillHeight: false
                PageIcon { name: "lock"; size: Theme.textSmall + 2; color: Theme.text; Layout.alignment: Qt.AlignTop }
                Fact {
                    color: Theme.text
                    text: qsTr("Read-only drive: this photo can't be renamed, moved or deleted.")
                }
            }
        }

        // Category Filter Pills: wrap onto a second line instead of running past a narrow panel or longer translations.
        Flow {
            Layout.fillWidth: true
            spacing: Theme.gapXs

            Repeater {
                // Filter keys stay English (the model matches them); only the pill text is translated.
                model: ["All", "Camera", "Image", "GPS", "IPTC", "Summary"]
                delegate: Rectangle {
                    id: pill
                    required property string modelData
                    readonly property string label: ({All: qsTr("All"), Camera: qsTr("Camera"), Image: qsTr("Image"), GPS: qsTr("GPS"), IPTC: qsTr("IPTC"), Summary: qsTr("Summary")})[modelData] || modelData
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Show %1 tags").arg(label)
                    Accessible.checkable: true
                    Accessible.checked: active
                    readonly property bool active: root.model && root.model.categoryFilter === modelData
                    implicitWidth: pillText.implicitWidth + Theme.gapSm * 2
                    implicitHeight: 24
                    radius: Theme.radiusSmall
                    color: active ? Theme.primary : (pillHover.hovered ? Theme.hover : Theme.background)
                    border.color: active ? Theme.primary : Theme.border
                    border.width: Theme.borderWidth

                    HoverHandler { id: pillHover }
                    TapHandler {
                        onTapped: if (root.model) root.model.categoryFilter = pill.modelData
                    }

                    Text {
                        textFormat: Text.PlainText
                        id: pillText
                        anchors.centerIn: parent
                        text: pill.label
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.textCaption
                        font.bold: pill.active
                        color: pill.active ? Theme.textOnPrimary : Theme.text
                    }
                }
            }
        }

        // Search bar
        UiTextField {
            id: searchField
            objectName: "metadataSearch"
            Layout.fillWidth: true
            placeholderText: qsTr("Search tags (e.g. ISO, Lens, GPS)...")
            Accessible.name: qsTr("Search metadata tags")
            text: root.model ? root.model.searchFilter : ""
            onTextChanged: if (root.model) root.model.searchFilter = text
        }

        // Matching tag counter
        RowLayout {
            Layout.fillWidth: true
            visible: root.model && root.model.count > 0

            Text {
                textFormat: Text.PlainText
                text: qsTr("%1 tags").arg(root.model ? root.model.count : 0)
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textCaption
                color: Theme.muted
                Layout.fillWidth: true
            }

            Text {
                textFormat: Text.PlainText
                visible: searchField.text.length > 0
                text: qsTr("filtered")
                font.family: Theme.fontFamily
                font.pixelSize: Theme.textCaption
                color: Theme.text
            }
        }

        // Virtualized Tag List
        ListView {
            id: tagList
            readonly property real least: Math.min(page.height, 12 * Theme.textSmall) // about two tags
            visible: root.model !== null && root.model.count > 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: least
            Layout.preferredHeight: least
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.model
            spacing: Theme.gapXs

            ScrollBar.vertical: UiScrollBar {}

            delegate: Rectangle {
                id: rowRect
                width: tagList.width
                implicitHeight: rowLayout.implicitHeight + Theme.gapSm * 2
                color: rowHover.hovered ? Theme.hover : (index % 2 === 0 ? Theme.surface : Theme.background)
                radius: Theme.radiusSmall
                border.color: rowHover.hovered ? Theme.border : "transparent"
                border.width: Theme.borderWidth

                HoverHandler { id: rowHover }

                RowLayout {
                    id: rowLayout
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: Theme.gapSm
                    spacing: Theme.gapSm

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.gapXs

                            Text {
                                textFormat: Text.PlainText
                                text: model.label || model.key || ""
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.textSmall
                                font.bold: true
                                color: Theme.text
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }

                            // Category badge
                            Rectangle {
                                implicitWidth: catText.implicitWidth + 8
                                implicitHeight: 16
                                radius: 8
                                color: Qt.alpha(Theme.muted, 0.15)
                                visible: (model.category || "").length > 0

                                Text {
                                    textFormat: Text.PlainText
                                    id: catText
                                    anchors.centerIn: parent
                                    text: model.category || ""
                                    font.family: Theme.fontFamily
                                    font.pixelSize: 10
                                    color: Theme.muted
                                }
                            }
                        }

                        Text {
                            textFormat: Text.PlainText
                            text: model.value || model.rawValue || ""
                            font.family: Theme.monoFamily
                            font.pixelSize: Theme.textSmall
                            color: Theme.text
                            wrapMode: Text.Wrap // at spaces; a single long word still breaks
                            Layout.fillWidth: true
                        }
                    }

                    UiButton {
                        visible: rowHover.hovered
                        text: qsTr("Copy")
                        tip: qsTr("Copy tag value to clipboard")
                        onClicked: {
                            if (root.model) {
                                root.model.copyTag(model.key)
                                root.showCopied(qsTr("Copied %1").arg(model.label || model.key))
                            }
                        }
                    }
                }
            }
        }

        // Empty state
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: nothing.implicitHeight
            color: "transparent"
            visible: (!root.model || root.model.count === 0) && (!root.model || !root.model.loading)

            ColumnLayout {
                id: nothing
                anchors.centerIn: parent
                spacing: Theme.gapSm

                PageIcon {
                    name: "info"
                    size: 32
                    color: Theme.muted
                    Layout.alignment: Qt.AlignHCenter
                }

                Text {
                    textFormat: Text.PlainText
                    text: searchField.text.length > 0 ? qsTr("No tags match filter") : qsTr("No metadata available")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textBody
                    color: Theme.muted
                    Layout.alignment: Qt.AlignHCenter
                }

                UiButton {
                    visible: searchField.text.length > 0
                    text: qsTr("Clear filter")
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: searchField.text = ""
                }
            }
        }

        // Loading state
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: reading.implicitHeight
            color: "transparent"
            visible: root.model && root.model.loading

            ColumnLayout {
                id: reading
                anchors.centerIn: parent
                spacing: Theme.gapSm

                PageIcon {
                    objectName: "metadataLoading"
                    name: "spinner"
                    size: 32
                    color: Theme.muted
                    Layout.alignment: Qt.AlignHCenter
                }

                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Reading metadata...")
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.textSmall
                    color: Theme.muted
                    Layout.alignment: Qt.AlignHCenter
                }
            }
        }
        } // overview
        } // sheet
        } // page
    }
}
