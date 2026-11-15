"""Native personal vocabulary and annotation dialogs."""

from PySide6.QtCore import Qt
from PySide6.QtWidgets import (QDialog, QDialogButtonBox, QHBoxLayout, QInputDialog, QLabel,
    QLineEdit, QListWidget, QListWidgetItem, QMessageBox, QPushButton, QSplitter, QTextEdit, QVBoxLayout)

from .lookup import Lookup, plain


class ListsDialog(QDialog):
    def __init__(self, window):
        super().__init__(window)
        self.window = window
        self.store = window.store
        self.setWindowTitle("My vocabulary lists")
        self.resize(740, 520)
        layout = QVBoxLayout(self)
        toolbar = QHBoxLayout()
        for label, callback in [("New list", self.new_list), ("Rename", self.rename), ("Delete list", self.delete),
                                ("Add current entry", self.add_current), ("Remove entry", self.remove)]:
            button = QPushButton(label)
            button.clicked.connect(callback)
            toolbar.addWidget(button)
        from .output import scope_buttons
        self.output_buttons = scope_buttons(self, toolbar, {"selection": "current selection", "all": "all"}, self.output)
        layout.addLayout(toolbar)
        splitter = QSplitter()
        self.lists = QListWidget()
        self.lists.setAccessibleName("My vocabulary lists")
        self.entries = QListWidget()
        self.entries.setAccessibleName("Saved dictionary entries")
        self.lists.currentItemChanged.connect(self.load_entries)
        self.lists.currentItemChanged.connect(self.remember_list)
        self.entries.itemActivated.connect(self.open_entry)
        splitter.addWidget(self.lists)
        splitter.addWidget(self.entries)
        layout.addWidget(splitter)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Close | QDialogButtonBox.StandardButton.Help)
        buttons.rejected.connect(self.reject)
        buttons.helpRequested.connect(lambda: self.window.help("working_with_your_lists.htm"))
        layout.addWidget(buttons)
        # Reopen the list chosen last time, like the original skpref.topicIndex.
        self.refresh(self.store.get("selected_list"))

    def remember_list(self, item, previous=None):
        if item is not None:
            self.store.set("selected_list", item.data(Qt.ItemDataRole.UserRole))

    def output(self, verb, scope):
        """Copy or print the selected saved entry or the whole list (topic.js)."""
        from . import output
        items = [self.entries.item(i) for i in range(self.entries.count())]
        if scope == "selection":
            items = [item for item in items if item.isSelected()] or ([self.entries.currentItem()] if self.entries.currentItem() else [])
        if not items or not self.lists.currentItem():
            return
        lines = [item.text() for item in items]
        title = self.lists.currentItem().text()
        data = output.plain_lines(lines if scope == "selection" else [title, *lines])
        if verb == "copy":
            output.copy(data)
        else:
            output.print_document(self, self.window.corpus, data, title)

    def selected(self):
        item = self.lists.currentItem()
        return item.data(Qt.ItemDataRole.UserRole) if item else None

    def refresh(self, selected=None):
        self.lists.clear()
        for record in self.store.lists():
            item = QListWidgetItem(record["name"])
            item.setData(Qt.ItemDataRole.UserRole, record["id"])
            self.lists.addItem(item)
            if record["id"] == selected:
                self.lists.setCurrentItem(item)
        if self.lists.currentRow() < 0 and self.lists.count():
            self.lists.setCurrentRow(0)

    def new_list(self):
        name, ok = QInputDialog.getText(self, "New list", "List name")
        if ok:
            try:
                self.refresh(self.store.create_list(name))
            except ValueError as error:
                QMessageBox.warning(self, "List name", str(error))

    def rename(self):
        identifier = self.selected()
        if identifier is None:
            return
        name, ok = QInputDialog.getText(self, "Rename list", "New name", text=self.lists.currentItem().text())
        if ok:
            try:
                self.store.rename_list(identifier, name)
                self.refresh(identifier)
            except ValueError as error:
                QMessageBox.warning(self, "List name", str(error))

    def delete(self):
        identifier = self.selected()
        if identifier is not None and QMessageBox.question(self, "Delete list", "Delete this list and its memberships?") == QMessageBox.StandardButton.Yes:
            self.store.delete_list(identifier)
            self.refresh()

    def load_entries(self, *args):
        self.entries.clear()
        identifier = self.selected()
        if identifier is None:
            return
        lookup = Lookup(self.window.index_path)
        try:
            for member in self.store.members(identifier):
                entry_id, sense_id = member["entry_id"], member["sense_id"]
                row = lookup.db.execute("SELECT title FROM entries WHERE source_id=?", (entry_id,)).fetchone()
                focused = lookup.db.execute("SELECT display FROM records WHERE collection='fs' AND source_id=? ORDER BY source_row LIMIT 1", (sense_id,)).fetchone()
                item = QListWidgetItem(plain(focused[0] if focused else row[0]) if row else f"Unavailable entry {entry_id}")
                item.setData(Qt.ItemDataRole.UserRole, (entry_id, sense_id))
                self.entries.addItem(item)
        finally:
            lookup.close()

    def add_current(self):
        identifier = self.selected()
        if identifier is not None and self.window.current_location:
            self.store.add_entry(identifier, self.window.current_location.entry_id, self.window.current_location.sense_id or None)
            self.load_entries()

    def remove(self):
        identifier, item = self.selected(), self.entries.currentItem()
        if identifier is not None and item:
            self.store.remove_entry(identifier, *item.data(Qt.ItemDataRole.UserRole))
            self.load_entries()

    def open_entry(self, item):
        self.window.open_entry(*item.data(Qt.ItemDataRole.UserRole))
        self.accept()


class NotesDialog(QDialog):
    def __init__(self, window, entry_id, sense_id=None):
        super().__init__(window)
        self.window = window
        self.entry_id = entry_id
        self.sense_id = sense_id or entry_id
        self.setWindowTitle("My entry note")
        self.resize(560, 390)
        layout = QVBoxLayout(self)
        self.title = QLineEdit()
        self.title.setAccessibleName("Note title")
        self.title.setPlaceholderText("Optional note title")
        self.title.setText(window.store.note_title(entry_id, self.sense_id))
        layout.addWidget(self.title)
        self.editor = QTextEdit()
        self.editor.setAcceptRichText(False)
        self.editor.setAccessibleName("Personal entry note")
        self.editor.setPlainText(window.store.note(entry_id, self.sense_id))
        layout.addWidget(self.editor)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Save | QDialogButtonBox.StandardButton.Cancel | QDialogButtonBox.StandardButton.Help)
        buttons.helpRequested.connect(lambda: hasattr(self.window, "help") and self.window.help("to_view_your_notes.htm"))
        buttons.accepted.connect(self.save)
        buttons.rejected.connect(self.reject)
        delete = buttons.addButton("Delete this note", QDialogButtonBox.ButtonRole.DestructiveRole)
        delete.clicked.connect(self.delete)
        delete_all = buttons.addButton("Delete all notes…", QDialogButtonBox.ButtonRole.DestructiveRole)
        delete_all.clicked.connect(self.delete_all)
        layout.addWidget(buttons)

    def save(self):
        self.window.store.save_note(self.entry_id, self.editor.toPlainText(), self.sense_id, self.title.text())
        self.accept()

    def delete(self):
        self.window.store.save_note(self.entry_id, "", self.sense_id, "")
        self.accept()

    def delete_all(self):
        if QMessageBox.question(self, "Delete all notes", "Permanently delete all your notes for this dictionary?") == QMessageBox.StandardButton.Yes:
            self.window.store.delete_notes()
            self.accept()
