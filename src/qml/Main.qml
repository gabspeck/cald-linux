import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.settings as Settings
import io.gabriels.cald3.services

Kirigami.ApplicationWindow {
    id: root

    // The active dictionary names the window.
    title: Dictionary.activeKind === Dictionary.Oed2 ? L10n.i18nc("@title:window", "Oxford English Dictionary")
                                                    : L10n.i18nc("@title:window", "Cambridge Advanced Learner’s Dictionary")
    // Commands of CALD3 alone (SMART, advanced search, pictures, study,
    // exercises, SUPERwrite) are hidden and do nothing while OED2 is active.
    readonly property bool caldFeatures: (Dictionary.capabilities & Dictionary.Thesaurus) !== 0
    minimumWidth: Kirigami.Units.gridUnit * 20
    minimumHeight: Kirigami.Units.gridUnit * 16
    width: Kirigami.Units.gridUnit * 56
    height: Kirigami.Units.gridUnit * 36

    footer: Kirigami.InlineMessage {
        objectName: "personalDataError"
        visible: PersonalLibrary.errorMessage.length > 0 || session.errorMessage.length > 0 || desktop.errorMessage.length > 0 || output.errorMessage.length > 0
        type: Kirigami.MessageType.Error
        text: output.errorMessage.length > 0 ? output.errorMessage : desktop.errorMessage.length > 0 ? desktop.errorMessage : PersonalLibrary.errorMessage.length > 0 ? PersonalLibrary.errorMessage : session.errorMessage
    }

    pageStack.defaultColumnWidth: Kirigami.Units.gridUnit * 18
    pageStack.globalToolBar.style: Kirigami.ApplicationHeaderStyle.ToolBar
    pageStack.initialPage: [lookupPage, entryPage]

    // The menu bar is optional (Ctrl+M); the hamburger menu always has every command.
    readonly property bool showMenuBar: preferences.showMenuBar

    Preferences {
        id: preferences
        objectName: "preferencesState"
    }

    globalDrawer: Kirigami.GlobalDrawer {
        objectName: "globalDrawer"
        isMenu: true
        actions: [dictionaryMenu, viewMenu, toolsMenu, personalMenu, settingsAction, helpMenu]
    }

    menuBar: QQC2.MenuBar {
        visible: root.showMenuBar
        height: root.showMenuBar ? implicitHeight : 0
        QQC2.Menu {
            title: dictionaryMenu.text
            Repeater {
                model: dictionaryMenu.children
                delegate: QQC2.MenuItem {
                    required property QQC2.Action modelData
                    action: modelData
                }
            }
        }
        QQC2.Menu {
            title: viewMenu.text
            Repeater {
                model: viewMenu.children
                delegate: QQC2.MenuItem {
                    required property QQC2.Action modelData
                    action: modelData
                }
            }
        }
        QQC2.Menu {
            title: toolsMenu.text
            Repeater {
                model: toolsMenu.children
                delegate: QQC2.MenuItem {
                    required property QQC2.Action modelData
                    action: modelData
                }
            }
        }
        QQC2.Menu {
            title: personalMenu.text
            Repeater {
                model: personalMenu.children
                delegate: QQC2.MenuItem {
                    required property QQC2.Action modelData
                    action: modelData
                }
            }
            QQC2.MenuSeparator {}
            QQC2.MenuItem {
                action: settingsAction
            }
        }
        QQC2.Menu {
            title: helpMenu.text
            Repeater {
                model: helpMenu.children
                delegate: QQC2.MenuItem {
                    required property QQC2.Action modelData
                    action: modelData
                }
            }
        }
    }

    // Every command, once. Commands of features still being built are shown disabled.
    Kirigami.Action {
        id: dictionaryMenu
        objectName: "menuDictionary"
        text: L10n.i18nc("@title:menu", "&Dictionary")
        Kirigami.Action {
            objectName: "find"
            icon.name: "edit-find"
            text: L10n.i18nc("@action", "&Find")
            shortcut: StandardKey.Find
            onTriggered: {
                root.hideLists();
                root.pageStack.currentIndex = 0;
                lookupPage.focusSearch();
            }
        }
        Kirigami.Action {
            objectName: "switchDictionary"
            icon.name: "view-refresh"
            text: Dictionary.activeKind === Dictionary.Oed2 ? L10n.i18nc("@action", "Switch to &CALD3") : L10n.i18nc("@action", "Switch to &OED2")
            shortcut: "Ctrl+Shift+D"
            enabled: Dictionary.canSwitch
            onTriggered: dictionaryControl.switchDictionary()
        }
        Kirigami.Action {
            objectName: "lookupSelection"
            icon.name: "edit-find-replace"
            text: L10n.i18nc("@action", "Look Up &Selection")
            shortcut: "Ctrl+L"
            onTriggered: root.lookUp(entryPage.selectedText())
        }
        Kirigami.Action {
            objectName: "lookupClipboard"
            icon.name: "edit-paste"
            text: L10n.i18nc("@action", "Look Up &Clipboard")
            shortcut: "Ctrl+Shift+V"
            onTriggered: desktop.lookupClipboard()
        }
        Kirigami.Action {
            objectName: "back"
            icon.name: "go-previous"
            text: L10n.i18nc("@action", "&Back")
            shortcut: StandardKey.Back
            enabled: entryPage.entryController.canGoBack
            onTriggered: entryPage.goBack()
        }
        Kirigami.Action {
            objectName: "forward"
            icon.name: "go-next"
            text: L10n.i18nc("@action", "&Forward")
            shortcut: StandardKey.Forward
            enabled: entryPage.entryController.canGoForward
            onTriggered: entryPage.goForward()
        }
        Kirigami.Action {
            objectName: "copySelection"
            icon.name: "edit-copy"
            text: L10n.i18nc("@action", "&Copy Selection")
            shortcut: "Ctrl+Shift+C"
            onTriggered: output.copySelection(entryPage.entryView)
        }
        Kirigami.Action {
            objectName: "copyEntry"
            icon.name: "edit-copy"
            text: L10n.i18nc("@action", "Copy &Entry")
            onTriggered: output.copyEntry(entryPage.entryController)
        }
        Kirigami.Action {
            objectName: "copyResults"
            icon.name: "edit-copy"
            text: L10n.i18nc("@action", "Copy &Results")
            onTriggered: output.copyResults(lookupPage.results, -1)
        }
        Kirigami.Action {
            objectName: "print"
            icon.name: "document-print"
            text: L10n.i18nc("@action", "&Print…")
            shortcut: StandardKey.Print
            enabled: entryPage.entryId.length > 0
            onTriggered: output.printEntry(entryPage.entryController)
        }
        Kirigami.Action {
            objectName: "printSelection"
            icon.name: "document-print"
            text: L10n.i18nc("@action", "Print Selection…")
            enabled: entryPage.entryView.hasSelection
            onTriggered: output.printSelection(entryPage.entryView, entryPage.entryController.title)
        }
        Kirigami.Action {
            objectName: "printResults"
            icon.name: "document-print"
            text: L10n.i18nc("@action", "Print Results…")
            enabled: lookupPage.results.count > 0
            onTriggered: output.printResults(lookupPage.results, -1)
        }
        Kirigami.Action {
            objectName: "quit"
            icon.name: "application-exit"
            text: L10n.i18nc("@action", "&Quit")
            shortcut: StandardKey.Quit
            onTriggered: Qt.quit()
        }
    }

    Kirigami.Action {
        id: viewMenu
        objectName: "menuView"
        text: L10n.i18nc("@title:menu", "&View")
        Kirigami.Action {
            objectName: "largerText"
            icon.name: "zoom-in"
            text: L10n.i18nc("@action", "&Larger Text")
            shortcut: StandardKey.ZoomIn
            onTriggered: entryPage.stepTextSize(1)
        }
        Kirigami.Action {
            objectName: "smallerText"
            icon.name: "zoom-out"
            text: L10n.i18nc("@action", "&Smaller Text")
            shortcut: StandardKey.ZoomOut
            onTriggered: entryPage.stepTextSize(-1)
        }
        Kirigami.Action {
            objectName: "normalText"
            icon.name: "zoom-original"
            text: L10n.i18nc("@action", "&Normal Text Size")
            shortcut: "Ctrl+0"
            onTriggered: entryPage.stepTextSize(0)
        }
        Kirigami.Action {
            objectName: "showMenuBar"
            icon.name: "show-menu"
            text: L10n.i18nc("@action", "Show &Menu Bar")
            shortcut: "Ctrl+M"
            checkable: true
            checked: root.showMenuBar
            onTriggered: preferences.showMenuBar = !preferences.showMenuBar
        }
        Kirigami.Action {
            objectName: "quickFind"
            icon.name: "window-new"
            text: L10n.i18nc("@action", "&QUICKfind")
            enabled: Dictionary.ready
            onTriggered: desktop.showMode(1)
        }
        Kirigami.Action {
            objectName: "superWrite"
            icon.name: "window-new"
            text: L10n.i18nc("@action", "S&UPERwrite")
            visible: root.caldFeatures
            enabled: Dictionary.ready && root.caldFeatures
            onTriggered: desktop.showMode(2)
        }
    }

    Kirigami.Action {
        id: toolsMenu
        objectName: "menuTools"
        text: L10n.i18nc("@title:menu", "&Tools")
        Kirigami.Action {
            objectName: "smart"
            visible: root.caldFeatures
            icon.name: "view-list-tree"
            text: L10n.i18nc("@action", "SMART &Thesaurus")
            enabled: Dictionary.ready && root.caldFeatures
            onTriggered: root.showThesaurus("", [])
        }
        Kirigami.Action {
            objectName: "advancedSearch"
            visible: root.caldFeatures
            icon.name: "edit-find"
            text: L10n.i18nc("@action", "&Advanced Search")
            enabled: Dictionary.ready && root.caldFeatures
            onTriggered: root.showAdvancedSearch()
        }
        Kirigami.Action {
            objectName: "pictures"
            visible: root.caldFeatures
            icon.name: "view-preview"
            text: L10n.i18nc("@action", "&Picture Dictionary")
            enabled: Dictionary.ready && root.caldFeatures
            onTriggered: root.showPictures(-1, "")
        }
        Kirigami.Action {
            objectName: "study"
            visible: root.caldFeatures
            icon.name: "documentation"
            text: L10n.i18nc("@action", "S&tudy Pages")
            enabled: Dictionary.ready && root.caldFeatures
            onTriggered: root.showStudy(-1, 0)
        }
        Kirigami.Action {
            objectName: "exercises"
            visible: root.caldFeatures
            icon.name: "games-highscores"
            text: L10n.i18nc("@action", "&Exercises")
            enabled: Dictionary.ready && root.caldFeatures
            onTriggered: root.showExercises()
        }
        Kirigami.Action {
            id: exerciseActions
            objectName: "exerciseActions"
            text: L10n.i18nc("@title:menu", "Exercise Actions")
            visible: root.exercisePage !== null
            enabled: root.exercisePage !== null && root.exercisePage.visible
        }
    }

    Kirigami.Action {
        id: personalMenu
        objectName: "menuPersonal"
        text: L10n.i18nc("@title:menu", "&Personal")
        Kirigami.Action {
            objectName: "lists"
            icon.name: "view-list-text"
            text: L10n.i18nc("@action", "My &Lists")
            shortcut: "Ctrl+Shift+M"
            enabled: PersonalLibrary.available
            onTriggered: root.showLists(0)
        }
        Kirigami.Action {
            text: L10n.i18nc("@title:menu", "List Actions")
            Kirigami.Action {
                id: newListAction
                objectName: "newList"
                text: L10n.i18nc("@action", "New List…")
                icon.name: "list-add"
                enabled: PersonalLibrary.available && !PersonalLibrary.busy
                onTriggered: root.showLists(1)
            }
            Kirigami.Action {
                id: renameListAction
                objectName: "renameList"
                text: L10n.i18nc("@action", "Rename List…")
                icon.name: "edit-rename"
                enabled: PersonalLibrary.selectedList > 0 && !PersonalLibrary.busy
                onTriggered: root.showLists(2)
            }
            Kirigami.Action {
                id: deleteListAction
                objectName: "deleteList"
                text: L10n.i18nc("@action", "Delete List…")
                icon.name: "edit-delete"
                enabled: PersonalLibrary.selectedList > 0 && !PersonalLibrary.busy
                onTriggered: {
                    root.showLists(0);
                    listsPage.confirmDelete();
                }
            }
            Kirigami.Action {
                id: addListEntryAction
                objectName: "addListEntry"
                text: L10n.i18nc("@action", "Add Current Entry")
                icon.name: "list-add"
                enabled: PersonalLibrary.selectedList > 0 && !PersonalLibrary.busy && entryPage.entryId.length > 0
                onTriggered: {
                    root.showLists(0);
                    libraryControl.addEntry(entryPage.entryId, entryPage.entryController.focusId);
                }
            }
            Kirigami.Action {
                id: removeListEntryAction
                objectName: "removeListEntry"
                text: L10n.i18nc("@action", "Remove Entry from List")
                icon.name: "list-remove"
                enabled: listsPage.visible && PersonalLibrary.selectedRow >= 0 && !PersonalLibrary.busy
                onTriggered: libraryControl.removeEntry()
            }
            Kirigami.Action {
                id: openListEntryAction
                objectName: "openListEntry"
                text: L10n.i18nc("@action", "Open Saved Entry")
                icon.name: "document-open"
                enabled: listsPage.visible && PersonalLibrary.selectedRow >= 0 && !PersonalLibrary.busy
                onTriggered: libraryControl.openEntry()
            }
            Kirigami.Action {
                objectName: "copyListSelection"
                text: L10n.i18nc("@action", "Copy Saved Entry")
                icon.name: "edit-copy"
                enabled: listsPage.visible && PersonalLibrary.selectedRow >= 0 && !PersonalLibrary.busy
                onTriggered: libraryControl.copyList(true)
            }
            Kirigami.Action {
                objectName: "copyList"
                text: L10n.i18nc("@action", "Copy List")
                icon.name: "edit-copy"
                enabled: PersonalLibrary.entries.count > 0 && !PersonalLibrary.busy
                onTriggered: libraryControl.copyList(false)
            }
            Kirigami.Action {
                objectName: "printListSelection"
                text: L10n.i18nc("@action", "Print Saved Entry…")
                icon.name: "document-print"
                enabled: listsPage.visible && PersonalLibrary.selectedRow >= 0 && !PersonalLibrary.busy
                onTriggered: libraryControl.printList(true)
            }
            Kirigami.Action {
                objectName: "printList"
                text: L10n.i18nc("@action", "Print List…")
                icon.name: "document-print"
                enabled: PersonalLibrary.entries.count > 0 && !PersonalLibrary.busy
                onTriggered: libraryControl.printList(false)
            }
        }
        Kirigami.Action {
            objectName: "note"
            icon.name: "document-edit"
            text: L10n.i18nc("@action", "&Note for This Entry")
            shortcut: "Ctrl+Shift+N"
            enabled: PersonalLibrary.available && !PersonalLibrary.busy && entryPage.entryId.length > 0
            onTriggered: root.showNotes(entryPage.entryId, entryPage.entryController.focusId, false)
        }
        Kirigami.Action {
            id: allNotesAction
            objectName: "notes"
            text: L10n.i18nc("@action", "All Notes")
            icon.name: "view-list-text"
            enabled: PersonalLibrary.available && !PersonalLibrary.busy
            onTriggered: root.showNotes(entryPage.entryId, entryPage.entryController.focusId, true)
        }
        Kirigami.Action {
            text: L10n.i18nc("@title:menu", "Note Actions")
            Kirigami.Action {
                id: saveNoteAction
                objectName: "saveNote"
                text: L10n.i18nc("@action", "Save Note")
                icon.name: "document-save"
                enabled: notesPage.visible && !notesPage.showingAll && PersonalLibrary.noteEntry.length > 0 && !PersonalLibrary.busy
                onTriggered: libraryControl.saveNote()
            }
            Kirigami.Action {
                id: editSavedNoteAction
                objectName: "editSavedNote"
                text: L10n.i18nc("@action", "Edit Selected Note")
                icon.name: "document-edit"
                enabled: notesPage.visible && notesPage.showingAll && PersonalLibrary.notes.count > 0 && !PersonalLibrary.busy
                onTriggered: notesPage.editSelected()
            }
            Kirigami.Action {
                id: deleteNoteAction
                objectName: "deleteNote"
                text: L10n.i18nc("@action", "Delete Note")
                icon.name: "edit-delete"
                enabled: notesPage.visible && !notesPage.showingAll && PersonalLibrary.noteExists && !PersonalLibrary.busy
                onTriggered: libraryControl.deleteNote()
            }
            Kirigami.Action {
                id: deleteAllNotesAction
                objectName: "deleteAllNotes"
                text: L10n.i18nc("@action", "Delete All Notes…")
                icon.name: "edit-delete"
                enabled: PersonalLibrary.notes.count > 0 && !PersonalLibrary.busy
                onTriggered: {
                    root.showNotes(entryPage.entryId, entryPage.entryController.focusId, true);
                    notesPage.confirmDeleteAll();
                }
            }
            Kirigami.Action {
                id: openNoteEntryAction
                objectName: "openNoteEntry"
                text: L10n.i18nc("@action", "Open Note Entry")
                icon.name: "document-open"
                enabled: notesPage.visible && PersonalLibrary.noteEntry.length > 0 && !PersonalLibrary.busy
                onTriggered: notesPage.openSavedEntry()
            }
        }
    }

    Kirigami.Action {
        id: settingsAction
        objectName: "preferences"
        icon.name: "configure"
        text: L10n.i18nc("@action", "&Configure CALD3…")
        shortcut: StandardKey.Preferences
        onTriggered: root.openSettings("appearance")
    }

    Kirigami.Action {
        id: helpMenu
        objectName: "menuHelp"
        text: L10n.i18nc("@title:menu", "&Help")
        Kirigami.Action {
            objectName: "help"
            icon.name: "help-contents"
            text: L10n.i18nc("@action", "CALD3 &Handbook")
            shortcut: StandardKey.HelpContents
            enabled: Dictionary.ready
            onTriggered: root.showHelp("")
        }
        Kirigami.Action {
            objectName: "colourKey"
            icon.name: "color-management"
            text: L10n.i18nc("@action", "&Colour Key")
            enabled: Dictionary.ready
            onTriggered: root.showHelp("colours")
        }
        Kirigami.Action {
            objectName: "about"
            icon.name: "help-about"
            text: L10n.i18nc("@action", "&About CALD3")
            onTriggered: root.openSettings("about")
        }
    }

    function openSettings(moduleId: string) {
        // Reopen at the requested module, including About while settings are
        // already open. ConfigurationView otherwise only raises its window.
        dictionaryControl.closeWindow(configuration.configViewItem);
        configuration.open(moduleId);
        // ConfigurationView defaults to window modality on desktop. Settings
        // apply immediately while lookup stays available in the main window.
        dictionaryControl.setNonModalWindow(configuration.configViewItem);
    }

    LibraryControl {
        id: libraryControl
    }

    SessionState {
        id: session
        objectName: "sessionState"
        controller: entryPage.entryController
        window: root
        query: lookupPage.searchText
        fullText: lookupPage.fullText
        onRestoreQuery: (query) => lookupPage.searchText = query
        onRestoreFullText: (fullText) => lookupPage.fullText = fullText
    }

    DesktopControl {
        id: desktop
        objectName: "desktopControl"
        window: root
    }

    ShortcutControl {
        onActivated: (activationToken) => desktop.shortcutActivated(activationToken)
    }

    function restoreLookup(query: string, entryId: string) {
        lookupPage.restore(query, entryId);
    }

    function showLists(editing: int) {
        if (!listsPage.visible) {
            root.hideLists();
            libraryControl.showPage(root.pageStack, listsPage);
        }
        if (editing > 0)
            listsPage.beginEdit(editing);
    }

    function hideLists() {
        if (listsPage.visible || notesPage.visible)
            libraryControl.hidePage(root.pageStack);
    }

    function showNotes(entryId: string, senseId: string, all: bool) {
        if (entryId.length > 0)
            libraryControl.beginNote(entryId, senseId);
        else if (PersonalLibrary.notes.count > 0)
            libraryControl.selectNote(0);
        notesPage.showingAll = all;
        if (!notesPage.visible) {
            root.hideLists();
            libraryControl.showPage(root.pageStack, notesPage);
        }
    }

    // Pages above the columns that most sessions never open are created on
    // first use, so they cost nothing at launch, and then kept.
    property ThesaurusPage thesaurusPage: null
    property AdvancedSearchPage advancedSearchPage: null
    property PicturePage picturePage: null
    property PracticePage practicePage: null
    property StudyPage studyPage: null
    property HelpPage helpPage: null
    property ExercisePage exercisePage: null

    // Words, entries and categories chosen on those pages.
    PageRouter {
        id: mainRouter
        onEntryRequested: (entryId, focus, context, highlight) => root.openFromDiscovery(entryId, focus, context, highlight)
        onLookupRequested: (text) => root.lookUpFromDiscovery(text)
        onCategoryRequested: (code, also) => root.showThesaurus(code, also)
        onHelpShown: (route) => {
            if (!root.helpPage) {
                // A page asked for help before the help page existed.
                root.showHelp(route);
            } else if (!root.helpPage.visible) {
                libraryControl.showPage(root.pageStack, root.helpPage);
            }
        }
    }

    Component {
        id: thesaurusComponent
        ThesaurusPage {
            visible: false
        }
    }
    Component {
        id: advancedSearchComponent
        AdvancedSearchPage {
            visible: false
        }
    }
    Component {
        id: pictureComponent
        PicturePage {
            visible: false
        }
    }
    Component {
        id: helpComponent
        HelpPage {
            visible: false
        }
    }
    Component {
        id: exerciseComponent
        ExercisePage { visible: false }
    }
    Component {
        id: studyComponent
        StudyPage {
            visible: false
        }
    }
    Component {
        id: practiceComponent
        PracticePage {
            visible: false
        }
    }

    function thesaurus(): ThesaurusPage {
        if (!root.thesaurusPage)
            root.thesaurusPage = thesaurusComponent.createObject(root) as ThesaurusPage;
        return root.thesaurusPage;
    }

    function advancedSearch(): AdvancedSearchPage {
        if (!root.advancedSearchPage)
            root.advancedSearchPage = advancedSearchComponent.createObject(root) as AdvancedSearchPage;
        return root.advancedSearchPage;
    }

    function pictures(): PicturePage {
        if (!root.picturePage)
            root.picturePage = pictureComponent.createObject(root) as PicturePage;
        return root.picturePage;
    }

    // Create the exercise catalog on first use and share its menu actions.
    function showExercises() {
        if (!root.exercisePage) {
            root.exercisePage = exerciseComponent.createObject(root) as ExercisePage;
            libraryControl.setPageActions(exerciseActions, root.exercisePage);
        }
        if (!root.exercisePage.visible)
            libraryControl.showPage(root.pageStack, root.exercisePage);
    }

    // Help at a topic (see HelpBrowser.topic); "" opens the welcome page.
    function showHelp(route: string) {
        if (!root.helpPage)
            root.helpPage = helpComponent.createObject(root) as HelpPage;
        mainRouter.showHelp(route);
        if (!root.helpPage.visible)
            libraryControl.showPage(root.pageStack, root.helpPage);
    }

    // A study page by its original group and row; -1 shows the one last open.
    function showStudy(group: int, row: int) {
        if (!root.studyPage)
            root.studyPage = studyComponent.createObject(root) as StudyPage;
        mainRouter.showStudy(group, row);
        if (!root.studyPage.visible)
            libraryControl.showPage(root.pageStack, root.studyPage);
    }

    function practice(): PracticePage {
        if (!root.practicePage)
            root.practicePage = practiceComponent.createObject(root) as PracticePage;
        return root.practicePage;
    }

    // SMART opens above the entry it came from; that entry stays as it was.
    function showThesaurus(code: string, also: list<string>) {
        const page = root.thesaurus();
        mainRouter.showCategory(code, also);
        if (!page.visible)
            libraryControl.showPage(root.pageStack, page);
    }

    // A word double-clicked on a discovery page is looked up in the main window.
    function lookUpFromDiscovery(text: string) {
        root.closePages();
        root.lookUp(text);
    }

    // Closes every page shown above the window's columns.
    function closePages() {
        libraryControl.hideAllPages(root.pageStack);
    }

    // A word chosen on a discovery page opens in the main window; the page
    // closes and comes back as it was from the Tools menu.
    function openFromDiscovery(entryId: string, focus: string, context: string, highlight: string) {
        libraryControl.hideAllPages(root.pageStack);
        entryPage.open(entryId, focus, context, highlight, "");
        root.pageStack.currentIndex = 1;
    }

    // A picture link opens the picture dictionary at that picture, with the
    // linked part outlined; -1 opens the first picture or the one last shown.
    function showPictures(tocRow: int, area: string) {
        const page = root.pictures();
        mainRouter.showPicture(tocRow, area);
        if (!page.visible)
            libraryControl.showPage(root.pageStack, page);
    }

    function showAdvancedSearch() {
        const page = root.advancedSearch();
        if (!page.visible)
            libraryControl.showPage(root.pageStack, page);
    }

    function showPractice(word: string, ukPath: string, usPath: string) {
        const page = root.practice();
        mainRouter.showPractice(word, ukPath, usPath);
        if (!page.visible)
            libraryControl.showPage(root.pageStack, page);
    }

    NotesPage {
        id: notesPage
        objectName: "notesPage"
        visible: false
        actions: [saveNoteAction, editSavedNoteAction, deleteNoteAction, allNotesAction, deleteAllNotesAction, openNoteEntryAction]
    }

    ListsPage {
        id: listsPage
        objectName: "listsPage"
        visible: false
        actions: [newListAction, renameListAction, deleteListAction, addListEntryAction, removeListEntryAction, openListEntryAction]
    }

    Connections {
        target: PersonalLibrary
        function onNoteRequested(entryId: string, senseId: string) {
            root.showNotes(entryId, senseId, false);
        }
        function onEntryRequested(entryId: string, senseId: string, query: string, dictionary: int) {
            root.hideLists();
            // An item of the other dictionary switches to it; when that one
            // cannot be reached, the entry page says so and nothing switches.
            if (dictionary !== Dictionary.activeKind || query.length === 0) {
                if (entryPage.openIn(dictionary, entryId, senseId))
                    lookupPage.restore(query, entryId);
            } else {
                lookupPage.restore(query, entryId);
                entryPage.open(entryId, senseId, senseId, senseId, query);
            }
            root.pageStack.currentIndex = 1;
        }
    }

    Settings.ConfigurationView {
        id: configuration
        objectName: "configuration"
        window: root
        modules: [
            Settings.ConfigurationModule {
                moduleId: "appearance"
                text: L10n.i18nc("@title", "Appearance and Text")
                icon.name: "preferences-desktop-theme-global"
                page: () => Qt.createComponent("io.gabriels.cald3", "AppearanceSettings")
            },
            Settings.ConfigurationModule {
                moduleId: "audio"
                text: L10n.i18nc("@title", "Audio")
                icon.name: "audio-speakers"
                page: () => Qt.createComponent("io.gabriels.cald3", "AudioSettings")
            },
            Settings.ConfigurationModule {
                moduleId: "entries"
                text: L10n.i18nc("@title", "Entry Content")
                icon.name: "view-list-text"
                page: () => Qt.createComponent("io.gabriels.cald3", "EntrySettings")
            },
            Settings.ConfigurationModule {
                moduleId: "dictionary"
                text: L10n.i18nc("@title", "Dictionaries")
                icon.name: "folder-open"
                page: () => Qt.createComponent("io.gabriels.cald3", "DictionarySettings")
            },
            Settings.ConfigurationModule {
                moduleId: "index"
                text: L10n.i18nc("@title", "Search Index")
                icon.name: "view-refresh"
                page: () => Qt.createComponent("io.gabriels.cald3", "IndexSettings")
            },
            Settings.ConfigurationModule {
                moduleId: "about"
                text: L10n.i18nc("@title", "About CALD3")
                icon.name: "help-about"
                page: () => Qt.createComponent("io.gabriels.cald3", "AboutPage")
            }
        ]
    }

    // F6 and Shift+F6 move between the search field, the visible list and
    // the entry (the way out of the entry's own Tab order).
    Shortcut {
        sequences: ["F6"]
        onActivated: root.cycleFocus(1)
    }
    Shortcut {
        sequences: ["Shift+F6"]
        onActivated: root.cycleFocus(-1)
    }

    function cycleFocus(step: int) {
        let current = 0;
        if (lookupPage.listHasFocus())
            current = 1;
        else if (entryPage.entryHasFocus())
            current = 2;
        focusTimer.target = (current + step + 3) % 3;
        root.pageStack.currentIndex = focusTimer.target === 2 ? 1 : 0;
        // After the page row has made its column current (it focuses the
        // page's default item when the column changes).
        focusTimer.restart();
    }

    Timer {
        id: focusTimer
        property int target: 0
        interval: 0
        onTriggered: {
            if (focusTimer.target === 0)
                lookupPage.focusSearch();
            else if (focusTimer.target === 1)
                lookupPage.focusList();
            else
                entryPage.focusEntry();
        }
    }

    // Looks up text from the entry, the clipboard or another application.
    function lookUp(text: string) {
        const trimmed = text.trim();
        if (trimmed.length === 0)
            return;
        lookupPage.searchText = trimmed;
        lookupPage.search(false);
    }

    LookupPage {
        id: lookupPage
        objectName: "lookupPage"
    }

    Connections {
        target: lookupPage
        function onOpenResult(entryId: string, focus: string, context: string, highlight: string, query: string, terms: list<string>) {
            entryPage.openResult(entryId, focus, context, highlight, query, terms);
            // The entry column becomes current: in one column it replaces the
            // list (Back returns); in two columns both stay visible.
            root.pageStack.currentIndex = 1;
        }
        // Build what Enter would open while the user is still typing.
        function onPositioned(label: string) {
            entryPage.prefetchLookup(label);
        }
    }

    EntryPage {
        id: entryPage
        objectName: "entryPage"
        onNotesRequested: (entryId, senseId) => root.showNotes(entryId, senseId, true)
        onDictionarySettingsRequested: root.openSettings("dictionary")
        Connections {
            target: entryPage.entryController
            // Back, Forward and History bring back the search the page came from.
            function onRestored(query: string) {
                lookupPage.restore(query, entryPage.entryId);
            }
            function onActionRequested(href: string) {
                libraryControl.handleEntryAction(href);
            }
            function onPracticeRequested(word: string, ukPath: string, usPath: string) {
                root.showPractice(word, ukPath, usPath);
            }
            function onCategoryRequested(code: string, also: list<string>) {
                root.showThesaurus(code, also);
            }
            function onPictureRequested(tocRow: int, area: string) {
                root.showPictures(tocRow, area);
            }
            function onStudyRequested(group: int, row: int) {
                root.showStudy(group, row);
            }
        }
        Connections {
            target: entryPage.entryView
            // A double-clicked word is looked up like a typed one.
            function onLookupRequested(text: string) {
                root.lookUp(text);
            }
        }
    }

    // Until the dictionary is ready: choose the CALD3 folder, or see the
    // search index being prepared, with Cancel. No modal dialogs.
    Rectangle {
        id: startup
        objectName: "startup"
        anchors.fill: parent
        z: 10
        visible: Dictionary.state !== Dictionary.Ready
        color: Kirigami.Theme.backgroundColor

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width - Kirigami.Units.gridUnit * 4, Kirigami.Units.gridUnit * 30)
            spacing: Kirigami.Units.largeSpacing

            Kirigami.InlineMessage {
                objectName: "startupError"
                Layout.fillWidth: true
                type: Kirigami.MessageType.Error
                visible: Dictionary.errorMessage.length > 0
                text: Dictionary.errorMessage
            }

            Kirigami.PlaceholderMessage {
                objectName: "chooseCorpus"
                Layout.fillWidth: true
                visible: Dictionary.state === Dictionary.NoCorpus || Dictionary.state === Dictionary.Failed
                icon.name: "folder-open"
                text: L10n.i18nc("@info", "Choose your dictionary folder")
                explanation: L10n.i18nc("@info", "Select the original CALD3 folder: the one that contains cald3.data and chrome. It is only read, never changed.")
                helpfulAction: Kirigami.Action {
                    icon.name: "document-open-folder"
                    text: L10n.i18nc("@action:button", "Choose Folder…")
                    onTriggered: folderDialog.open()
                }
            }

            Kirigami.PlaceholderMessage {
                objectName: "preparing"
                Layout.fillWidth: true
                visible: Dictionary.state === Dictionary.Preparing
                icon.name: "view-refresh"
                text: L10n.i18nc("@info", "Preparing the dictionary")
                explanation: L10n.i18nc("@info", "Building the search index. This happens once for this dictionary folder.")
                QQC2.ProgressBar {
                    Layout.fillWidth: true
                    from: 0
                    to: 1
                    value: Dictionary.progress
                    indeterminate: Dictionary.progressStage.length === 0
                }
                QQC2.Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: Dictionary.progressStage
                    color: Kirigami.Theme.disabledTextColor
                }
                QQC2.Button {
                    objectName: "cancelPreparing"
                    Layout.alignment: Qt.AlignHCenter
                    icon.name: "dialog-cancel"
                    text: L10n.i18nc("@action:button", "Cancel")
                    onClicked: dictionaryControl.cancel()
                }
            }

            Kirigami.PlaceholderMessage {
                objectName: "cancelled"
                Layout.fillWidth: true
                visible: Dictionary.state === Dictionary.Cancelled
                icon.name: "dialog-cancel"
                text: L10n.i18nc("@info", "The search index was not built")
                explanation: L10n.i18nc("@info", "The dictionary needs it to search. Building takes a few seconds.")
                helpfulAction: Kirigami.Action {
                    objectName: "resumePreparing"
                    icon.name: "media-playback-start"
                    text: L10n.i18nc("@action:button", "Build Search Index")
                    onTriggered: dictionaryControl.resume()
                }
            }
        }
    }

    DictionaryControl {
        id: dictionaryControl
    }

    OutputControl { id: output; objectName: "outputControl" }

    FolderDialog {
        id: folderDialog
        title: L10n.i18nc("@title:window", "Choose the CALD3 Folder")
        onAccepted: dictionaryControl.openCorpusUrl(folderDialog.selectedFolder)
    }

    Connections {
        target: Dictionary
        // Another folder or disc: its old search no longer applies. (A switch
        // of dictionary restores that dictionary's search through the entry
        // controller instead.)
        // A source that could not be reached at launch: a passive message.
        function onNoticeChanged() {
            if (Dictionary.notice.length > 0)
                root.showPassiveNotification(Dictionary.notice, "long");
        }
        // CALD3's own pages close on a switch; the search page shows.
        function onActiveChanged() {
            root.closePages();
            root.pageStack.currentIndex = 0;
        }
        function onSourceReopened() {
            lookupPage.searchText = "";
            lookupPage.showingResults = false;
        }
        function onReadyChanged() {
            if (Dictionary.ready)
                lookupPage.focusSearch();
        }
    }

    Component.onCompleted: {
        // Start at the search, also in a narrow window.
        root.pageStack.currentIndex = 0;
        lookupPage.focusSearch();
        session.initialize();
        if (Dictionary.notice.length > 0)
            root.showPassiveNotification(Dictionary.notice, "long");
    }
}
