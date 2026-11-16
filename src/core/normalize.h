#pragma once

#include <QString>

namespace cald {

// Case and accent folding of the source search: full case folding, NFKD,
// then combining marks removed ("Café" → "cafe", "Straße" → "strasse").
QString simplify(const QString &text);

// Decodes &amp; &lt; &gt; &quot; &apos; &nbsp; and numeric references; other
// text is unchanged. The corpus labels and displays use only &amp;.
QString unescapeHtml(const QString &text);

// Text of source display markup: tags removed, entities decoded.
QString plainText(const QString &markup);

// Alphabetical-list key of typed text, as the source's getApproxIdSearch:
// entities decoded, spaces and `.*?;!()+,[:]<>^_`-{}~` removed, simplified.
QString browseKey(const QString &text);

}
