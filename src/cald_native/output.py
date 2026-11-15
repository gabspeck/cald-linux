"""Copy and print scopes, following the original copyType/printType.

Selections, entries and result lists are copied as plain text and HTML with
the dictionary's attribution, without buttons and supplement panels (the
original removed smartt, collpan, clepan, extraexamps, word-building and
verb-endings). Printing shows a preview first; cancelling it prints nothing.
"""

import html as htmlib
import json
import re

from PySide6.QtCore import QEventLoop, QMimeData
from PySide6.QtGui import QGuiApplication
from PySide6.QtPrintSupport import QPrintPreviewDialog, QPrinter
from PySide6.QtWidgets import QDialog

from .content import document, escape


ATTRIBUTION = "Cambridge Advanced Learner's Dictionary - 3rd Edition © Cambridge University Press 2008"
RESULT_LIMIT = 1000   # getSearchString(1000)
ENTRY_LIMIT = 200     # gi_LimitEntry

# Removed from copies and prints: supplement panels (const.js aRemoveNode) and
# interface controls that are not dictionary text.
REMOVED = (".source-smartt_container,.source-smartt,.source-collpan,.source-clepan,.source-extraexamps,.source-upan,"
           ".source-word-building,.source-verb-endings,.source-spoken-pron,.source-pronunciation-practice,"
           ".source-note_icon,script,style,#cald-outlines")

FRAGMENT_SCRIPT = """(scope => {
  let root = null;
  if (scope === 'selection') {
    const selection = getSelection();
    if (selection.rangeCount && selection.toString().trim()) {
      root = document.createElement('div');
      for (let i = 0; i < selection.rangeCount; i++) root.appendChild(selection.getRangeAt(i).cloneContents());
    } else {
      // Like copyType: without a selection, the selected block.
      const focused = document.querySelector('.cald-focus');
      if (focused) root = focused.cloneNode(true);
    }
  } else {
    const main = document.querySelector('main');
    if (main) { root = main.cloneNode(true); root.querySelectorAll('footer').forEach(e => e.remove()); }
  }
  if (!root) return null;
  root.querySelectorAll(REMOVED).forEach(e => e.remove());
  root.querySelectorAll('.cald-focus,.cald-context,.cald-playing').forEach(e => e.classList.remove('cald-focus', 'cald-context', 'cald-playing'));
  root.querySelectorAll('[id]').forEach(e => e.removeAttribute('id'));
  root.querySelectorAll('details').forEach(e => e.setAttribute('open', ''));
  const holder = document.createElement('div');
  holder.style.cssText = 'position:absolute;left:-100000px;top:0;width:800px';
  holder.appendChild(root);
  document.body.appendChild(holder);
  const text = holder.innerText.replace(/\\n{3,}/g, '\\n\\n').trim();
  holder.remove();
  return text ? JSON.stringify({html: root.innerHTML, text}) : null;
})"""


def fragment(view, scope, done):
    """Call done({"html", "text"}) or done(None) for 'selection' or 'entry'."""
    script = FRAGMENT_SCRIPT.replace("REMOVED", json.dumps(REMOVED)) + f"({json.dumps(scope)})"
    def received(value):
        try:
            done(json.loads(value) if isinstance(value, str) else None)
        except ValueError:
            done(None)
    view.page().runJavaScript(script, received)


COPY_LISTENER = """(() => {
  if (window.caldAttributedCopy) return true;
  window.caldAttributedCopy = true;
  document.addEventListener('copy', event => {
    const selection = getSelection();
    if (!selection.rangeCount || !selection.toString().trim()) return;
    const root = document.createElement('div');
    for (let i = 0; i < selection.rangeCount; i++) root.appendChild(selection.getRangeAt(i).cloneContents());
    root.querySelectorAll(REMOVED).forEach(e => e.remove());
    const holder = document.createElement('div');
    holder.style.cssText = 'position:absolute;left:-100000px;top:0;width:800px';
    holder.appendChild(root);
    document.body.appendChild(holder);
    const text = holder.innerText.replace(/\\n{3,}/g, '\\n\\n').trim();
    holder.remove();
    if (!text) return;
    event.clipboardData.setData('text/plain', text + '\\n\\n' + ATTRIBUTION);
    event.clipboardData.setData('text/html', '<div>' + root.innerHTML + '</div><p><small>' + HTML_ATTRIBUTION + '</small></p>');
    event.preventDefault();
  });
  return true;
})()"""


def attributed_copy(view):
    """Make Ctrl+C in a content window copy like the original copyfunc:
    the cleaned selection with the dictionary's attribution."""
    script = (COPY_LISTENER.replace("HTML_ATTRIBUTION", json.dumps(escape(ATTRIBUTION)))
              .replace("ATTRIBUTION", json.dumps(ATTRIBUTION)).replace("REMOVED", json.dumps(REMOVED)))
    view.page().runJavaScript(script)


ARL_COLOURS = {"arl1": "#003088", "arl2": "#003088", "arl3": "#003088", "arl4": "#003088",
               "arl5": "#006000", "arl6": "#0000ff", "arl7": "#c00000"}


def result_class(display):
    match = re.match(r"<span class='(arl\d+)'", display or "")
    return match[1] if match else ""


def results_fragment(values, limit=RESULT_LIMIT):
    """Result lines as copied by getSearchString: display text, original colours."""
    from .lookup import plain
    rows = []
    for value in values[:limit]:
        display = getattr(value, "display", None)
        if display is None:
            rows.append((escape(str(value)), str(value)))
            continue
        colour = ARL_COLOURS.get(result_class(display), "")
        text = plain(display).strip()
        style = f' style="color:{colour}"' if colour else ""
        rows.append((f"<div{style}>{escape(text)}</div>", text))
    return {"html": "".join(html for html, _ in rows), "text": "\n".join(text for _, text in rows)}


def release_clipboard():
    """Replace a rich clipboard entry we still own with its plain text.

    A Python-created QMimeData left on the clipboard crashes PySide at process
    exit; plain text set by Qt does not, and stays available to clipboard
    managers. Call before the application quits."""
    global _rich_copy
    clipboard = QGuiApplication.clipboard()
    if clipboard is not None and _rich_copy is not None and clipboard.mimeData() is _rich_copy:
        clipboard.setText(clipboard.text())
    _rich_copy = None


_rich_copy = None


def copy(data):
    """Put a fragment on the clipboard as text and HTML, with attribution."""
    if not data or not data.get("text", "").strip():
        return False
    mime = QMimeData()
    mime.setText(data["text"] + "\n\n" + ATTRIBUTION)
    mime.setHtml(f"<div>{data['html']}</div><p><small>{escape(ATTRIBUTION)}</small></p>")
    global _rich_copy
    QGuiApplication.clipboard().setMimeData(mime)
    _rich_copy = mime
    return True


def print_document(parent, corpus, data, title, finished=None):
    """Preview and print a fragment with the original header and footer.

    Asynchronous: the page loads first, then the preview opens from the event
    loop (callers are often inside a page script callback, where a nested load
    would never finish). finished(accepted) reports the outcome. Returns False
    when there is nothing to print."""
    if not data or not data.get("text", "").strip():
        return False
    from PySide6.QtCore import QTimer
    from .webview import ContentView
    view = ContentView(corpus)
    # Keep the page alive until printing is over.
    pending = getattr(parent, "_cald_print_pages", set())
    parent._cald_print_pages = pending
    pending.add(view)

    def preview_and_print():
        printer = QPrinter(QPrinter.PrinterMode.HighResolution)
        printer.setDocName(title)
        preview = QPrintPreviewDialog(printer, parent)
        preview.setWindowTitle(f"Print preview · {title}")

        def paint(target):
            # The preview paints synchronously; wait for Chromium's output.
            done = QEventLoop()
            view.printFinished.connect(done.quit)
            view.print(target)
            done.exec()
            view.printFinished.disconnect(done.quit)

        preview.paintRequested.connect(paint)
        accepted = preview.exec() == QDialog.DialogCode.Accepted
        view.stop()
        pending.discard(view)
        view.deleteLater()
        if finished is not None:
            finished(accepted)

    def loaded(ok):
        view.loadFinished.disconnect(loaded)
        QTimer.singleShot(0, preview_and_print)

    view.loadFinished.connect(loaded)
    header = f'<p class="print-header"><small>{escape(ATTRIBUTION.split(" ©")[0])}</small></p>'
    view.show_html(document(header + data["html"], title=title))
    return True


def plain_lines(lines):
    text = "\n".join(lines)
    return {"html": "".join(f"<div>{escape(line)}</div>" for line in lines), "text": text}


def html_fragment(parts):
    """A fragment from rich HTML pieces (expanded result rows)."""
    from PySide6.QtGui import QTextDocument
    texts = []
    for part in parts:
        text_document = QTextDocument()
        text_document.setHtml(part)
        texts.append(text_document.toPlainText().strip())
    return {"html": "".join(f"<div>{part}</div>" for part in parts), "text": "\n\n".join(texts)}


def scope_buttons(parent, layout, labels, handler):
    """Copy and Print menu buttons for a dialog: labels map scope -> menu text."""
    from PySide6.QtWidgets import QMenu, QToolButton
    buttons = {}
    for verb in ("Copy", "Print"):
        button = QToolButton(parent)
        button.setText(verb)
        button.setAccessibleName(verb + " menu")
        button.setPopupMode(QToolButton.ToolButtonPopupMode.InstantPopup)
        menu = QMenu(verb, button)
        for scope, label in labels.items():
            menu.addAction(f"{verb} {label}", lambda verb=verb, scope=scope: handler(verb.lower(), scope))
        button.setMenu(menu)
        layout.addWidget(button)
        buttons[verb.lower()] = button
    # As in the original popups, Ctrl+C copies the current selection.
    from PySide6.QtGui import QAction, QKeySequence
    shortcut = QAction("Copy current selection", parent)
    shortcut.setShortcut(QKeySequence.StandardKey.Copy)
    shortcut.triggered.connect(lambda: handler("copy", next(iter(labels))))
    parent.addAction(shortcut)
    return buttons
