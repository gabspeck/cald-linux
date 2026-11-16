#pragma once

// Installs the accessibility interfaces of EntryView (idempotent): the entry
// as a read-only document with the text interface, and each laid-out link
// as a child with the hyperlink and action ("press") interfaces, so screen
// readers read the entry and can follow its links.
void installEntryAccessibility();
