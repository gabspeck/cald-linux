# Search index format and coverage

Build the disposable index outside the corpus:

```sh
cald-native --corpus /path/to/CALD3 --build-index /tmp/cald-search.sqlite
CALD_TEST_INDEX=/tmp/cald-search.sqlite python -m pytest tests/test_search_index.py -q
```

Without `CALD_TEST_INDEX`, the integration tests build their own temporary index.
The builder preserves all headword rows, main entries, entry anchors, original
ARL fields, token dictionaries, inflection/base relationships, and token
occurrences with their source structure and positions. Main, advanced, and SMART
records retain separate namespaces; rows with the same spelling are not merged.
The FTS5 display index is supplementary and does not replace original postings.

The supplied corpus produces 41,886 headword rows, 36,840 entries, and 767,433
anchors. Main/advanced/SMART ARL record counts are 134,229 / 201,681 / 80,250.
Token counts are 68,559 / 63,375 / 1,978 and posting counts are
200,804 / 2,304,874 / 91,638. Tests check source records and positional data
across page boundaries, all row counts, anchor coverage, and database integrity.

Metadata stores the format version, a SHA-256 corpus-manifest fingerprint, and
coverage counts. Building uses a temporary sibling database and validates it
before replacement. A failed build leaves the previous database untouched.
Index files can be deleted and recreated; they never store personal data.

## Lookup and cache lifecycle

Lookup searches the original token occurrences, not just entry titles. It applies
case and accent normalization for dictionary and advanced searches; SMART codes
remain case sensitive. The punctuation stripping follows `search.js` and
`common_search.js`. Whitespace or `&` intersects terms, `|` joins alternatives,
and quotes require adjacent source token positions in the same structure.
`*` matches any token suffix/substring and `?` matches one character. Advanced
filter codes such as `|10|` remain atomic tokens. Examples include `look up`,
`"look up"`, `run*`, `r?n`, `dictionary | thesaurus`, and SMART `"IID*"`.
Malformed quotes and operators produce a visible query error. Results preserve
source record order, with duplicate source-sense/display pairs removed using
the rule in the original JavaScript. Spellings and alphabetical positioning
use the full original headword list; selecting a homograph does not collapse
its separately indexed entry contexts.

Background jobs use cancellation events and monotonically increasing channel
IDs. Superseded results cannot replace current results. Preparation and search
run off the GUI thread. Cache validity checks version, database integrity, and
the original-file fingerprint; changing corpus content invalidates it. Builders
hold a nonblocking process lock, build beside the active cache, and replace only
after successful validation and a final cancellation check. Cancellation or a
failed build leaves the prior cache intact. Delete the cache to force a rebuild;
personal data is in a separate database and is not touched.
