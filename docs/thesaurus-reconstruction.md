# Reconstructed SMART category pages

Three category pages are absent from the supplied distribution while entries
still link to them and their labels and indexed word associations survive. The
application reconstructs them when it reads the thesaurus (`Thesaurus::load`
in `src/core/thesaurus.cpp`). It never changes the original files.

| Code | Source label | Surviving indexed senses |
| --- | --- | --- |
| IID | Physical properties of solids, liquids and gases | allotropy, allotropic, atomic number, immiscible, meniscus (liquid sense), miscible, undiluted |
| KJAA | Artistic styles and genres | Regency |
| F+B | Steady, regular and unchanged | season creep |

## Evidence

For each code, the SMART index token equal to the code (case-sensitive, as
SMART codes are matched) gives the indexed records of `st.skn/arl.skn`. Each
record's advanced-search sense page (`as.skn`) is read; its root id must be
the record's sense id, and its `cat-xref` elements with that code give the
category label. Reconstruction requires every sense to name the category, all
labels to agree, and at least one sense to remain after the original
deduplication rule (same sense and display text listed once). Otherwise it
reports what is missing or conflicting and the category is not shown;
`Thesaurus::problems()` lists the reason.

## In the application

A reconstructed category appears under the root of the SMART hierarchy with
its source label. Its page says that it was reconstructed and that its broader
and narrower categories are unknown, and Related Categories marks the
hierarchy as unavailable. Ancestors, siblings and children are not guessed from
the code's spelling. Its words come from the same query as any other category
(`"IID*"`), and entry links to it open it.

When the selected corpus contains an original page for one of these codes, that
page is used and nothing is reconstructed for it.

## Export for review

```sh
build/bin/cald-tool --corpus CALD3 export-thesaurus /tmp/cald-reconstructed-thesaurus
```

This needs the current search index (`cald-tool build-index`). It writes the
reconstructed pages in their original virtual path layout (`IID_/IID.xml`,
`KJAA/KJAA.xml`, `F+B_/F+B.xml`) and `provenance.json` with, per page, the
label sources, index rows, sense ids, result count, reconstruction format
version, unavailable hierarchy and the page's SHA-256. Everything is computed
before anything is written, so failing evidence writes nothing. The command
refuses destinations inside the CALD3 folder, including through symbolic links.
Each page has this form:

```xml
<thes id="IID" reconstructed="true" recovery-version="1">
  <parent><id></id><description>SMART thesaurus</description></parent>
  <me><id>IID</id><description>Physical properties of solids, liquids and gases</description></me>
  <reconstruction hierarchy="unavailable">Reconstructed from …</reconstruction>
  <results count="7">
    <result guid="000018367" source-row="1275" collection="as" path="00001/0000183/000018367.xml">
      <label>allotropy</label><display>…original display markup…</display>
    </result>
    …
  </results>
</thes>
```

`cald-tool validate` counts original resources only; the historical
`validation-baseline.json` keeps the 34 resources whose IID, KJAA or F+B
references have no original page.
