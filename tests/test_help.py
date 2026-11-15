"""The original help centre: contents, offline links and the nested archive."""

import io
from pathlib import Path
import re
from urllib.parse import parse_qs, urlsplit
import zipfile

from cald_native.corpus import Corpus
from cald_native.help import ROUTES, TOPICS, contents, page
from cald_native.html_content import HtmlAdapter


ROOT = Path(__file__).resolve().parents[1] / "CALD3"


def test_every_topic_renders_and_every_link_and_image_resolves_offline():
    corpus = Corpus(ROOT)
    tree = contents(corpus)
    books, topics = [], []
    def walk(nodes):
        for name, url, children in nodes:
            (topics.append((name, url)) if url else books.append(name))
            walk(children)
    walk(tree)
    assert len(topics) == 63 and len(books) == 16
    paths = corpus.collection("help").paths
    external = set()
    for name, url in topics:
        adapter = HtmlAdapter(corpus, "help", url)
        output = adapter.render(title=name)
        assert len(re.sub(r"\s+", " ", re.sub(r"<[^>]+>", " ", output))) > 200, url
        # Only the application's own selection script; none of RoboHelp's.
        assert re.findall(r"<script[^>]*>", output) == ['<script src="cald://asset/selection.js" defer>']
        for kind, target in re.findall(r'(href|src)="cald://(?:content|resource)/help\?path=([^"]+)"', output):
            path = parse_qs("path=" + target.replace("&amp;", "&"))["path"][0].split("#")[0]
            assert path in paths, (url, path)
        external |= set(re.findall(r"cald://action/external\?url=([^\"&]+)", output))
    # Web addresses are only opened on request; nothing is fetched.
    assert len(external) == 6
    # Every route from the application's windows names a topic or native page.
    for route in ROUTES.values():
        assert route.startswith("native:") and route[7:] in TOPICS or route in {url for _, url in topics} or route in paths, route
    corpus.close()


def test_nested_help_archive_matches_the_help_collection():
    corpus = Corpus(ROOT)
    archive = zipfile.ZipFile(io.BytesIO(corpus.read("help", "CALD help centre 170108.zip")))
    names = {n for n in archive.namelist() if not n.endswith("/")}
    paths = set(corpus.collection("help").paths) - {"CALD help centre 170108.zip"}
    assert names == paths and len(names) == 349
    def visible(data):
        text = data.decode("cp1252", errors="replace")
        return re.sub(r"\s+", " ", re.sub(r"<script.*?</script>|<[^>]+>", " ", text, flags=re.S | re.I)).strip()
    for name in names:
        if name.endswith(".htm"):
            assert visible(archive.read(name)) == visible(corpus.read("help", name)), name
    corpus.close()


def test_native_pages_link_to_existing_topics():
    for name in TOPICS:
        for target in re.findall(r'cald://action/help\?topic=([a-z-]+)', page(name)):
            assert target in TOPICS, (name, target)
