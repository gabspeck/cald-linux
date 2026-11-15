"""Printing web content through the system print dialog."""

from PySide6.QtPrintSupport import QPrintDialog, QPrinter
from PySide6.QtWidgets import QDialog


def print_view(parent, view, title, *, finished=None):
    """Print a web view after the user confirms the print dialog.

    Cancelling prints nothing. Chromium prints the page with its print styles,
    which the original exercise and entry stylesheets define."""
    printer = QPrinter(QPrinter.PrinterMode.HighResolution)
    printer.setDocName(title)
    dialog = QPrintDialog(printer, parent)
    if dialog.exec() != QDialog.DialogCode.Accepted:
        return False
    def done(ok):
        view.printFinished.disconnect(done)
        if finished is not None:
            finished(ok)
    view.printFinished.connect(done)
    view.print(printer)
    # Keep the printer alive until Chromium has finished with it.
    view._cald_printer = printer
    return True
