import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Glancelot

// ABOUT-PAGE: the top of Settings > About: what this program is, which build runs, and where its source, licenses and support
// are. A web address opens only on a click (AboutLinks holds the addresses); the licenses are inside the program.
// An executable that does not link about_links has no AboutLinks; the page then shows the same controls without addresses.
ColumnLayout {
    id: page
    objectName: "aboutPage"
    required property var settings // the Settings dialog: rowMatches(), revealItem()
    readonly property var links: typeof AboutLinks !== "undefined" ? AboutLinks : null
    // The link that did not open; its address then stays on the page until another one opens or the page is left.
    property string failedLink: ""
    property bool detailsCopied: false
    property bool addressCopied: false
    // Narrow for the text size: the second text of a link goes under the first, from the edge, so that no address breaks.
    readonly property bool narrow: width < 420 * Theme.textScale
    // What the settings search finds: a label and other words for it. Short lists, because the search also matches letters in order.
    readonly property var searchable: ({
        identity: ["Glancelot", "version local-first photo viewer"],
        details: [qsTr("Copy version details"), "commit built build Qt system"],
        source: [qsTr("Source code"), "repository GitHub"],
        issues: [qsTr("Report a problem"), "bug issue feedback"],
        license: [qsTr("License"), "licence GPL"],
        notices: [qsTr("Third-party notices"), "open source licenses"],
        support: [qsTr("Support on Ko-fi"), "donate donation"]
    })
    // The name of the section, as the settings search knows it: it finds the whole page.
    readonly property string sectionLabel: ((settings.sections || []).find(section => section.id === "about") || { label: "" }).label
    function matches(key) { return settings.rowMatches(searchable[key][0], searchable[key][1]) }
    function shown(key) { return settings.rowMatches(sectionLabel, "") || matches(key) }
    function anyMatch() { return Object.keys(searchable).some(matches) }

    function openLink(id) {
        if (!links) return
        addressCopied = false
        failedLink = links.open(id) ? "" : id
        if (!failedLink.length) return
        failure.Accessible.announce(failureText.text)
        Qt.callLater(revealFailure)
    }
    function revealFailure() { if (failure.visible) settings.revealItem(failure) }
    onVisibleChanged: if (!visible) { failedLink = ""; detailsCopied = false; addressCopied = false }

    // The page is longer than a small window: the control that the keyboard reaches scrolls into sight, here and further down.
    readonly property Item focusItem: Window.activeFocusItem
    onFocusItemChanged: Qt.callLater(revealFocus)
    function revealFocus() {
        if (!visible || !focusItem || !focusItem.visualFocus) return
        for (let at = focusItem; at; at = at.parent) if (at === parent) { settings.revealItem(focusItem); return }
    }

    readonly property Item scroller: {
        let at = parent
        while (at && !(typeof at.contentY === "number" && at.contentItem)) at = at.parent
        return at
    }

    spacing: Theme.gapXl
    Layout.fillWidth: true

    component Paragraph: Label {
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.textSmall
        wrapMode: Text.Wrap
        lineHeight: 1.4
        Layout.fillWidth: true
        Layout.maximumWidth: page.settings.measure
    }
    // An icon that is not drawn while it is scrolled out of sight. The software renderer does not cut off a shape that lies
    // wholly outside the page: it would show over the search field.
    component PageIcon: UiIcon {
        id: glyph
        opacity: {
            if (!page.scroller) return 1
            let top = -page.scroller.contentY
            for (let at = glyph; at && at !== page.scroller.contentItem; at = at.parent) top += at.y
            return top + height > 0 && top < page.scroller.height ? 1 : 0
        }
    }
    // One row of the list: what it is, and where it leads.
    component LinkRow: UiButton {
        id: row
        property string detail
        alignment: Qt.AlignLeft
        topPadding: Theme.gapSm
        bottomPadding: Theme.gapSm
        implicitHeight: Math.max(Theme.controlHeight + Theme.gapXs, implicitContentHeight + topPadding + bottomPadding)
        Layout.fillWidth: true
        contentItem: GridLayout {
            columns: page.narrow ? 2 : 3
            columnSpacing: Theme.gapSm
            rowSpacing: Theme.gapXxs
            PageIcon {
                name: row.iconName
                color: Theme.muted
                Layout.alignment: Qt.AlignVCenter
            }
            Label {
                textFormat: Text.PlainText
                text: row.text
                font: row.font
                color: Theme.text
                wrapMode: Text.Wrap
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }
            Label {
                visible: text.length > 0
                textFormat: Text.PlainText
                text: row.detail
                color: Theme.muted
                font.pixelSize: Theme.textSmall
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                horizontalAlignment: page.narrow ? Text.AlignLeft : Text.AlignRight
                Layout.row: page.narrow ? 1 : 0
                Layout.column: page.narrow ? 0 : 2
                Layout.columnSpan: page.narrow ? 2 : 1
                Layout.fillWidth: page.narrow
                Layout.maximumWidth: page.narrow ? -1 : page.width / 2
                Layout.alignment: Qt.AlignVCenter
            }
        }
    }
    component WebRow: LinkRow {
        property string link
        readonly property string address: page.links ? page.links.address(link) : ""
        objectName: "aboutLink-" + link
        iconName: "link"
        detail: address.replace("https://", "")
        tip: address.length ? qsTr("Opens %1 in your browser").arg(address) : ""
        visible: page.shown(link)
        ignoreKeyRepeat: true // a held key opens one page, not one per repeat
        Accessible.role: Accessible.Link
        Accessible.description: tip
        onClicked: page.openLink(link)
    }

    ColumnLayout {
        visible: page.shown("identity")
        spacing: Theme.gapLg
        RowLayout {
            spacing: Theme.gapLg
            Image {
                readonly property int side: 56
                // Test programs that don't link about_links have only the small icon.
                source: "qrc:/brand/icons/app/" + (Theme.dark ? "dark" : "light") + (page.links && page.visible ? "/glancelot-128.png" : "/glancelot-64.png")
                sourceSize: Qt.size(Math.ceil(side * Screen.devicePixelRatio), Math.ceil(side * Screen.devicePixelRatio))
                Layout.preferredWidth: side
                Layout.preferredHeight: side
                Accessible.ignored: true
                Rectangle { // rounds the corners of the square icon: a frame around it in the colour of the dialog
                    readonly property int frame: Theme.gapSm
                    anchors { fill: parent; margins: -frame }
                    color: "transparent"
                    border.width: frame
                    border.color: Theme.surface
                    radius: Theme.radiusCard + frame
                }
            }
            ColumnLayout {
                spacing: Theme.gapXxs
                Label {
                    objectName: "aboutName"
                    textFormat: Text.PlainText
                    text: "Glancelot"
                    color: Theme.text
                    font.pixelSize: Theme.textHeading
                    font.weight: Font.DemiBold
                    font.letterSpacing: -0.2
                    Accessible.role: Accessible.Heading
                }
                Label {
                    objectName: "aboutVersion"
                    textFormat: Text.PlainText
                    text: qsTr("Version %1").arg(Qt.application.version)
                    color: Theme.muted
                    font.pixelSize: Theme.textBody
                }
            }
        }
        ColumnLayout {
            spacing: Theme.gapXs
            Paragraph {
                text: qsTr("A local-first photo viewer. Viewing never changes your photos.")
                color: Theme.text
                font.pixelSize: Theme.textBody
            }
            Paragraph { text: qsTr("It works offline and sends nothing. Links open only when you click them.") }
        }
    }

    ColumnLayout {
        visible: page.shown("details")
        spacing: Theme.gapMd
        AboutBuildInfo {} // REL-01: commit, build time and kind
        Flow {
            spacing: Theme.gapMd
            Layout.fillWidth: true
            UiButton {
                objectName: "aboutCopyDetails"
                text: page.searchable.details[0]
                variant: "outline"
                width: Math.min(implicitWidth, parent.width)
                Accessible.description: qsTr("Copies the version, commit, build, Qt version and operating system, for a bug report.")
                onClicked: {
                    if (page.links) page.links.copyDetails()
                    page.detailsCopied = true
                    copiedTimer.restart()
                    Accessible.announce(qsTr("Version details copied"))
                }
            }
            CopiedNote { objectName: "aboutDetailsCopied"; visible: page.detailsCopied }
        }
    }
    component CopiedNote: Row {
        spacing: Theme.gapXs
        height: Theme.controlHeight
        PageIcon { name: "check"; color: Theme.muted; anchors.verticalCenter: parent.verticalCenter }
        Label {
            textFormat: Text.PlainText
            text: qsTr("Copied")
            color: Theme.muted
            font.pixelSize: Theme.textSmall
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Timer { id: copiedTimer; interval: 4000; onTriggered: { page.detailsCopied = false; page.addressCopied = false } }

    Rectangle {
        objectName: "aboutLinks"
        visible: ["source", "issues", "license", "notices"].some(page.shown)
        color: "transparent"
        radius: Theme.radiusCard
        border.width: Theme.borderWidth
        border.color: Theme.border
        implicitHeight: rows.implicitHeight + 2 * Theme.gapXs
        Layout.fillWidth: true
        ColumnLayout {
            id: rows
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: Theme.gapXs }
            spacing: 0
            WebRow { link: "source"; text: page.searchable.source[0] }
            WebRow { link: "issues"; text: page.searchable.issues[0] }
            LinkRow {
                objectName: "aboutLicense"
                iconName: "file"
                text: page.searchable.license[0]
                detail: qsTr("GNU GPL, version 3 or later")
                visible: page.shown("license")
                Accessible.description: detail
                onClicked: textView.show("license", text)
            }
            LinkRow {
                objectName: "aboutNotices"
                iconName: "file"
                text: page.searchable.notices[0]
                detail: qsTr("Qt, LibTIFF, Geist and others")
                visible: page.shown("notices")
                Accessible.description: detail
                onClicked: textView.show("notices", text)
            }
        }
    }

    ColumnLayout {
        visible: page.shown("support")
        spacing: Theme.gapSm
        Paragraph { text: qsTr("Glancelot is free and open source. If you like it, you can support its development.") }
        UiButton {
            id: support
            objectName: "aboutLink-support"
            readonly property string address: page.links ? page.links.address("support") : ""
            text: page.searchable.support[0]
            variant: "outline"
            contentItem: RowLayout {
                spacing: Theme.gapSm
                PageIcon { name: "star"; color: Theme.muted }
                Label {
                    textFormat: Text.PlainText
                    text: support.text
                    font: support.font
                    color: Theme.text
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
            tip: address.length ? qsTr("Opens %1 in your browser").arg(address) : ""
            ignoreKeyRepeat: true
            Layout.maximumWidth: page.width
            Accessible.role: Accessible.Link
            Accessible.description: tip
            onClicked: page.openLink("support")
        }
    }

    ColumnLayout {
        id: failure
        objectName: "aboutLinkFailure"
        visible: page.failedLink.length > 0
        onYChanged: Qt.callLater(page.revealFailure) // it gets its place and its height only now
        onHeightChanged: Qt.callLater(page.revealFailure)
        spacing: Theme.gapSm
        RowLayout {
            spacing: Theme.gapSm
            PageIcon { name: "alert"; Layout.alignment: Qt.AlignTop }
            Paragraph {
                id: failureText
                text: qsTr("Your browser could not be opened. You can copy the address and open it yourself.")
                color: Theme.text
            }
        }
        TextEdit {
            objectName: "aboutFailedAddress"
            textFormat: TextEdit.PlainText
            text: page.links && page.failedLink.length ? page.links.address(page.failedLink) : ""
            readOnly: true
            selectByMouse: true
            color: Theme.text
            selectionColor: Theme.primary
            selectedTextColor: Theme.textOnPrimary
            font.family: Theme.monoFamily
            font.pixelSize: Theme.textSmall
            wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
            Layout.fillWidth: true
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        Flow {
            spacing: Theme.gapMd
            Layout.fillWidth: true
            UiButton {
                objectName: "aboutCopyAddress"
                text: qsTr("Copy address")
                variant: "outline"
                width: Math.min(implicitWidth, parent.width)
                onClicked: {
                    page.links.copyAddress(page.failedLink)
                    page.addressCopied = true
                    copiedTimer.restart()
                    Accessible.announce(qsTr("Address copied"))
                }
            }
            CopiedNote { visible: page.addressCopied }
        }
    }

    Rectangle { // what follows is about the settings, not about the program
        visible: page.anyMatch() && page.settings.rowMatches("Settings management", "Export import backup reset")
        implicitHeight: Theme.borderWidth
        color: Theme.border
        Layout.fillWidth: true
    }

    AboutTextView {
        id: textView
        links: page.links
        parent: page.settings.parent
    }
}
