# Proposal

## Why

The OED's value lies largely in searches that CALD has no equivalent for: quotations by author, work or date, and etymologies by language. The original viewer (OED2 on CD-ROM 1.13) offered these searches, and once `add-oed-dictionary` makes OED2 usable they are what remains for OED2 to be complete.

## What Changes

- Field searches matching the original viewer's help: text search restricted to definitions, etymologies or quotation text, plus cited form, author, work and language searches.
- Date filter on quotation results, with years from 1 to 2000 as the original allowed.
- Combined queries over several fields.
- List views of every searchable value in a field, such as all authors cited in quotations or all language names in etymologies. Each value can open its results.
- Results shown in keyword-in-context form, with links to the matching entry and sense.
- Extra sections in the OED2 search index for the fields above, built from the decoded SGML.

Out of scope: the original's proprietary results files and the link from Word for Windows.

## Capabilities

### New Capabilities
- `oed-field-search`: field-restricted, author, work, language, cited-form and combined searches over OED2, the date filter, per-field value lists and keyword-in-context results.

### Modified Capabilities
(none)

## Impact

- `src/core`: OED2 index format version bump with field sections, and query support for field restrictions and the date filter.
- QML: an OED search page with field selection, the date filter, value lists and KWIC results, available only while OED2 is active.
- Index rebuild on first launch after upgrading, as for any index format change.
- Depends on `add-oed-dictionary`.
