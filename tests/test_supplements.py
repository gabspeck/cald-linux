"""Entry supplements rendered from real source entries, plus corpus-wide target checks."""

from pathlib import Path
import re
from urllib.parse import unquote

import pytest

from cald_native.content import Renderer, parse_action
from cald_native.corpus import Corpus, Table
from cald_native.html_content import HtmlAdapter
from cald_native.thesaurus import category_path


ROOT = Path(__file__).resolve().parents[1] / "CALD3"
# Source entries name 51 distinct picture areas that the target picture lacks
# (or names only inside a compound ID such as "72800/8476"). The original
# compares IDs exactly and opens the picture without a highlight.
DANGLING_PICTURE_AREAS = 51
ACTION = re.compile(r'href="(cald://action/[^"]+)"')


@pytest.fixture(scope="module")
def corpus():
    source = Corpus(ROOT)
    yield source
    source.close()


def section(output, tag):
    match = re.search(rf'<details class="source-{tag}"[^>]*><summary>([^<]+)</summary>(.*?)</details>', output, re.S)
    assert match, tag
    return match[1], match[2]


def actions(output, name):
    found = []
    for url in ACTION.findall(output):
        action, arguments = parse_action(url.replace("&amp;", "&"))
        if action == name:
            found.append(arguments)
    return found


def test_inline_panels_keep_their_full_source_text(corpus):
    renderer = Renderer(corpus)
    a = renderer.render_entry("000000058")
    label, body = section(a, "clepan")
    assert label == "Common learner errors"
    assert "a or an?" in body and "an old building" in body
    label, body = section(a, "extraexamps")
    assert label == "Extra examples"
    assert "What is the usual pay for a job like this one?" in body
    ability = renderer.render_entry("000000900")
    label, body = section(ability, "collpan")
    assert label == "Collocations"
    assert "Collocations for" in body and "possess" in body
    assert "He does not possess the necessary academic ability to study law." in body
    can = renderer.render_entry("000102572")
    label, body = section(can, "upan")
    assert label == "Usage note"
    assert "can, could" in body and "standard spoken English" in body


def test_word_building_and_verb_endings_open_their_source_files(corpus):
    renderer = Renderer(corpus)
    ability = renderer.render_entry("000000900")
    assert actions(ability, "supplement") == [{"collection": "extra/wordbuild", "path": "WB000001.HTM"}]
    assert "Word building</a>" in ability
    abandon = renderer.render_entry("000000360")
    # The source writes "vendings/V0000001"; the file lives in extra/vending.
    targets = actions(abandon, "supplement")
    assert {"collection": "extra/vending", "path": "V0000001.HTM"} in targets
    assert "Verb endings</a>" in abandon
    forms = HtmlAdapter(corpus, "extra/vending", "V0000001.HTM").render()
    assert "abandoning" in forms


def test_picture_and_smart_actions_reach_their_targets(corpus):
    renderer = Renderer(corpus)
    output = renderer.render_entry("000005483")
    assert {"row": "239", "area": "680"} in actions(output, "picture")
    table = Table(ROOT, ROOT / "cald3.data/pict.skn/toc.skn")
    try:
        assert table.text(239, "REF") == "foot.htm"
    finally:
        table.close()
    adapter = HtmlAdapter(corpus, "pict", "foot.htm")
    adapter.render(picture=True, focus="680")
    assert any(item["id"] == "680" and item["label"] == "Achilles tendon" for item in adapter.hotspots)
    _, smart = section(output, "smartt")
    codes = [unquote(code) for code in re.findall(r'href="cald://category/([^"]+)"', smart)]
    assert codes
    for code in codes:
        assert corpus.has_resource("st", category_path(code))


def test_every_source_supplement_target_resolves(corpus):
    """Scan all entries: no supplement is empty and every target file/area exists."""
    pictures = Table(ROOT, ROOT / "cald3.data/pict.skn/toc.skn")
    areas = {}
    dangling = set()
    counts = dict.fromkeys(["collpan", "clepan", "extraexamps", "upan", "word-building", "verb-endings", "picture"], 0)
    try:
        for path in sorted(corpus.collection("fs").paths):
            data = corpus.read("fs", path)
            if not any(tag in data for tag in (b"<collpan", b"<clepan", b"<extraexamps", b"<upan", b"<word-building", b"<verb-endings", b"openPictureDictionary")):
                continue
            output = Renderer(corpus).render_entry(path.rsplit("/", 1)[1][:-4])
            for tag in ("collpan", "clepan", "extraexamps", "upan"):
                for body in re.findall(rf'<details class="source-{tag}"[^>]*><summary>[^<]+</summary>(.*?)</details>', output, re.S):
                    assert re.sub(r"<[^>]+>|\s", "", body), (path, tag)
                    counts[tag] += 1
            for target in actions(output, "supplement"):
                assert corpus.has_resource(target["collection"], target["path"]), (path, target)
                counts["word-building" if target["collection"] == "extra/wordbuild" else "verb-endings"] += 1
            for target in actions(output, "picture"):
                row = int(target["row"])
                if row not in areas:
                    reference = pictures.text(row, "REF")
                    assert corpus.has_resource("pict", reference), (path, target)
                    source = corpus.read("pict", reference).decode("windows-1252")
                    areas[row] = set(re.findall(r'<(?:area|img)\b[^>]*\bid="([^"]+)"', source, re.I))
                # The source opens the picture even when the area ID is absent;
                # it only skips the highlight. Track those source gaps exactly.
                if target["area"] not in areas[row]:
                    dangling.add((row, target["area"]))
                counts["picture"] += 1
    finally:
        pictures.close()
    assert all(counts.values()), counts
    assert len(dangling) == DANGLING_PICTURE_AREAS, sorted(dangling)
