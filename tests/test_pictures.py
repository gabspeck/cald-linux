"""Picture dictionary coverage over the whole source table of contents."""

from pathlib import Path
import re
import sqlite3

from cald_native.corpus import Corpus, Table
from cald_native.html_content import HtmlAdapter


ROOT = Path(__file__).resolve().parents[1] / "CALD3"


def test_every_picture_image_thumbnail_and_hotspot_resolves(index_path):
    corpus = Corpus(ROOT)
    table = Table(ROOT, ROOT / "cald3.data/pict.skn/toc.skn")
    db = sqlite3.connect(Path(index_path).resolve().as_uri() + "?mode=ro", uri=True)
    anchors = dict(db.execute("SELECT source_id, entry_id FROM anchors"))
    entries = {row[0] for row in db.execute("SELECT source_id FROM entries")}
    db.close()
    pictures = hotspots = inert = thumbnails = 0
    try:
        assert len(table) == 678 and table.text(0, "TITLE") == "Index"
        for row in range(1, len(table)):
            title, reference = table.text(row, "TITLE"), table.text(row, "REF")
            assert title and corpus.has_resource("pict", reference), (row, reference)
            source = corpus.read("pict", reference).decode("windows-1252")
            for image in re.findall(r'<img\b[^>]*\bsrc="([^"]+)"', source, re.I):
                assert corpus.has_resource("pict", image), (reference, image)
            base = reference.rsplit(".", 1)[0] + ".jpg"
            if corpus.has_resource("thumb", base):
                thumbnails += 1
            else:
                assert corpus.has_resource("pict", base), reference
            adapter = HtmlAdapter(corpus, "pict", reference)
            output = adapter.render(title=title, picture=True)
            assert not adapter.unsupported_actions, (reference, adapter.unsupported_actions)
            inert += len(adapter.inert_targets)
            for target in adapter.hotspots:
                assert target["label"], (reference, target)
                if target["sense_id"]:
                    assert target["sense_id"] in anchors, (reference, target)
                if target["entry_id"]:
                    assert target["entry_id"] in entries, (reference, target)
                if target["sense_id"] and target["entry_id"]:
                    assert anchors[target["sense_id"]] == target["entry_id"], (reference, target)
                assert target["url"] in output
                hotspots += 1
            pictures += 1
        # Thumbnails that entries show for pictures resolve in thumb or pict.
        for path in corpus.collection("fs").paths:
            for image in re.findall(rb'<sk_img type="thumb" src="([^"]+)"', corpus.read("fs", path)):
                name = image.decode()
                assert corpus.has_resource("thumb", name) or corpus.has_resource("pict", name), (path, name)
    finally:
        table.close()
        corpus.close()
    assert pictures == 677
    assert thumbnails == THUMBNAILS and hotspots == HOTSPOTS and inert == INERT, (thumbnails, hotspots, inert)


# 476 pictures have a thumbnail of the same name; the list uses the full image
# for the other 201. Five source areas have empty areaClick targets.
THUMBNAILS, HOTSPOTS, INERT = 476, 1904, 5
