"""Declarative catalogs read from the original custom JavaScript resources."""

import json
import re

from .paths import CorpusError


def source_array(source, member, name):
    """Read a JSON-compatible array literal from an original custom script.

    `source` is a Corpus or a corpus root; the file is read through the
    corpus resolver, which confines it to the selected distribution."""
    from .corpus import Corpus
    corpus = source if isinstance(source, Corpus) else Corpus(source)
    try:
        text = corpus.custom_member(member).decode("utf-8")
    finally:
        if corpus is not source:
            corpus.close()
    match = re.search(r"\b" + re.escape(name) + r"\s*=\s*(\[.*?\]);", text, re.S)
    if not match:
        raise CorpusError(f"Missing source array {name} in {member}")
    return json.loads(match[1])


def study_topics(source):
    return [source_array(source, "study_pages.js", name) for name in ("aTopStudy", "aBottomStudy")]


def advanced_filters(source):
    return source_array(source, "as.js", "g_AS_Array")
