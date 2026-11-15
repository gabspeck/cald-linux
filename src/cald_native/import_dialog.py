"""User-reviewed import of an original CALD3 profile."""

import sqlite3

from PySide6.QtWidgets import QDialog, QDialogButtonBox, QLabel, QMessageBox, QPlainTextEdit, QVBoxLayout

from .legacy import import_preview, preview


class ImportDialog(QDialog):
    def __init__(self, window, profile):
        super().__init__(window)
        self.window = window
        self.report = preview(profile, window.index_path)
        self.setWindowTitle("Import original CALD3 personal data")
        self.resize(620, 450)
        layout = QVBoxLayout(self)
        members = sum(len(record["members"]) for record in self.report["lists"])
        self.summary = QLabel(f"Found {len(self.report['lists'])} lists with {members} saved meanings, "
                              f"{len(self.report['notes'])} notes, {len(self.report['history'])} history entries, "
                              f"and {len(self.report['preferences'])} preferences.")
        self.summary.setWordWrap(True)
        layout.addWidget(self.summary)
        layout.addWidget(QLabel("Original files will remain unchanged. Existing native notes and preferences will be kept."))
        details = QPlainTextEdit()
        details.setReadOnly(True)
        details.setAccessibleName("Legacy import preview")
        lines = [f"List: {record['name']} ({len(record['members'])} meanings)" for record in self.report["lists"]]
        lines += [f"Note: {record['title']}" for record in self.report["notes"]]
        lines += ["", "Unsupported or unresolved records:"] if self.report["issues"] else ["", "All recognized records can be imported."]
        lines += [f"{issue['source']}" + (f", line {issue['line']}" if "line" in issue else "") + f": {issue['message']}" for issue in self.report["issues"]]
        details.setPlainText("\n".join(lines))
        layout.addWidget(details)
        self.buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel)
        self.buttons.button(QDialogButtonBox.StandardButton.Ok).setText("Import supported data")
        self.buttons.accepted.connect(self.commit)
        self.buttons.rejected.connect(self.reject)
        layout.addWidget(self.buttons)

    def commit(self):
        try:
            result = import_preview(self.window.store, self.report)
            self.window.reload_personal_state()
            if any(result.values()):
                message = (f"Imported {result['lists']} lists, {result['members']} saved meanings, {result['notes']} notes, "
                           f"{result['history']} history entries and {result['preferences']} preferences.")
            else:
                message = "Nothing new to import: these records were imported before."
            QMessageBox.information(self, "Import complete", message + " Original files were unchanged.")
            self.accept()
        except (ValueError, OSError, sqlite3.DatabaseError) as error:
            QMessageBox.warning(self, "Could not import", str(error))
