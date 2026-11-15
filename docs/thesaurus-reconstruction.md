# Reconstructed SMART category pages

Three category pages are absent from the supplied source distribution, while
their labels and indexed word/sense associations survive. The native corpus
reader reconstructs these pages on demand and caches them for that reader's
lifetime. It never changes the original archive or filesystem tables.

| Code | Source label | Surviving indexed senses |
| --- | --- | --- |
| IID | Physical properties of solids, liquids and gases | allotropy, allotropic, atomic number, immiscible, meniscus (liquid sense), miscible, undiluted |
| KJAA | Artistic styles and genres | Regency |
| F+B | Steady, regular and unchanged | season creep |

Each reconstructed page includes its original category label, all exact SMART
token occurrences linked to their source senses, the original result display
markup, a route to the thesaurus root, and a reconstruction notice. Ancestors,
siblings, and children are not guessed from the category codes. The missing
hierarchy remains explicitly unavailable.

The token dictionary and occurrence table under
`cald3.data/st.skn/arl.skn/idx_index.skn/wordlist/tok.skn` determine the result
rows. The SMART ARL table provides sense IDs and display text. Corresponding
`as.skn` sense resources provide category names. Recovery requires all the
source labels to agree and each sense ID to match its index record; incomplete
or conflicting source evidence produces an error instead of invented content.

For a reviewable export outside the original distribution:

```sh
cald-native --corpus /path/to/CALD3 \
  --rebuild-thesaurus /tmp/cald-reconstructed-thesaurus
```

This writes the three XML pages in their original virtual path layout and a
`provenance.json` identifying the label sources, index rows, sense IDs,
reconstruction format, SHA-256 hashes, and unavailable hierarchy. Existing
original pages always take precedence; a complete replacement corpus will use
its own pages automatically. Unknown missing categories are not silently
reconstructed. Export refuses destinations within CALD3 and symlink escapes.

`cald-native --corpus /path/to/CALD3 --validate` counts original resources
separately and lists reconstructed resources explicitly. The historical
`validation-baseline.json` preserves the original gaps; the current validation
report records whether those references now resolve through recovery.
