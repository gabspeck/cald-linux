"""Keyboard walkthrough over AT-SPI; prints a JSON report.

Started by atspi-walkthrough.sh. It records what a screen reader receives:
focus changes (object:state-changed:focused), names and roles, and the entry
document's text and links.
"""
import json
import os
import subprocess
import sys
import time

import pyatspi
from gi.repository import GLib

WTYPE = os.environ['WTYPE']
focus_events = []


def on_focus(event):
    if event.detail1 == 1:
        try:
            focus_events.append(f'{event.source.getRoleName()} "{event.source.name}"')
        except Exception:
            focus_events.append('?')


def pump(seconds):
    end = time.time() + seconds
    context = GLib.MainContext.default()
    while time.time() < end:
        while context.pending():
            context.iteration(False)
        time.sleep(0.02)


def press(*keys):
    # Each wtype run creates a virtual keyboard; its first key is lost while
    # the compositor sends the keymap, so a Shift press goes first.
    subprocess.run([WTYPE, '-k', 'Shift_L', *keys], check=True)
    pump(0.6)


def app():
    desktop = pyatspi.Registry.getDesktop(0)
    for i in range(desktop.childCount):
        child = desktop.getChildAtIndex(i)
        if child and child.name == 'cald3':
            return child
    return None


def nodes(root, out=None):
    out = [] if out is None else out
    try:
        count = root.childCount
    except Exception:
        return out
    out.append(root)
    for i in range(min(count, 400)):
        child = root.getChildAtIndex(i)
        if child:
            nodes(child, out)
    return out


def find(predicate):
    for node in nodes(app()):
        try:
            if predicate(node):
                return node
        except Exception:
            pass
    return None


def showing(node):
    return node.getState().contains(pyatspi.STATE_SHOWING)


def last_focus():
    return focus_events[-1] if focus_events else None


def document():
    node = find(lambda n: n.getRoleName() == 'document frame' and showing(n))
    if not node:
        return None
    text = node.queryText()
    links = [node.getChildAtIndex(i) for i in range(node.childCount)]
    return {'name': node.name, 'characters': text.characterCount, 'start': text.getText(0, 120),
            'link_children': len(links), 'unnamed_links': sum(1 for l in links if l and not l.name),
            'first_links': [l.name for l in links[:12] if l]}


def unnamed_controls():
    found = []
    for node in nodes(app()):
        try:
            state = node.getState()
            if (state.contains(pyatspi.STATE_FOCUSABLE) and state.contains(pyatspi.STATE_SHOWING)
                    and not node.name and node.getRoleName() not in ('scroll bar', 'label', 'text', 'filler', 'panel')):
                found.append(node.getRoleName())
        except Exception:
            pass
    return found


for _ in range(60):
    if app() and find(lambda n: n.name == 'Look up a word or phrase'):
        break
    time.sleep(0.5)
else:
    print(json.dumps({'error': 'the application did not appear on the accessibility bus'}))
    sys.exit(1)

pyatspi.Registry.registerEventListener(on_focus, 'object:state-changed:focused')
pump(1)
report = {}
field = find(lambda n: n.name == 'Look up a word or phrase')
report['initial_focus'] = f'{field.getRoleName()} "{field.name}"' if field.getState().contains(pyatspi.STATE_FOCUSED) else None
report['unnamed_controls_at_start'] = unnamed_controls()
field.queryEditableText().setTextContents('run')
pump(0.5)
press('-k', 'Return')
pump(2)
report['after_enter'] = last_focus()
report['document'] = document()
report['f6_cycle'] = []
for _ in range(4):
    press('-k', 'F6')
    report['f6_cycle'].append(last_focus())
report['tab_sequence'] = []
for _ in range(40):
    press('-k', 'Tab')
    report['tab_sequence'].append(last_focus())
report['shift_tab_sequence'] = []
for _ in range(5):
    press('-M', 'shift', '-k', 'Tab', '-m', 'shift')
    report['shift_tab_sequence'].append(last_focus())
# Cross-references: links naming other headwords. Some point inside the
# same entry, so they are tried in order until one opens another entry.
actions = {'UK', 'US', 'Practise', 'Note', 'SMART thesaurus', 'Verb endings', 'Word building', 'Extra examples',
           'Collocations', 'Usage', 'Common learner error', 'See picture'}
doc = find(lambda n: n.getRoleName() == 'document frame' and showing(n))
candidates = [doc.getChildAtIndex(i) for i in range(doc.childCount)]
candidates = [c for c in candidates if c and c.name and c.name not in actions][:8]
report['tried_links'] = []
for link in candidates:
    report['tried_links'].append(link.name)
    link.queryAction().doAction(0)
    pump(2)
    shown = document()
    if shown and shown['name'] != 'run':
        report['after_link'] = {'focus': last_focus(), 'document': shown}
        press('-M', 'alt', '-k', 'Left', '-m', 'alt')
        pump(2)
        report['after_back'] = {'focus': last_focus(), 'document': (document() or {}).get('name')}
        break
report['focus_events'] = len(focus_events)
print(json.dumps(report, indent=1, ensure_ascii=False))
