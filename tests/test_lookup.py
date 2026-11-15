import pytest

from cald_native.lookup import Lookup, QueryError, browse_key


@pytest.fixture(scope="module")
def lookup(index_path):
    service = Lookup(index_path)
    yield service
    service.close()


def test_normalization_and_case_preserve_source_results(lookup):
    assert lookup.search("CAFÉ") == lookup.search("cafe")
    assert any(r.text.startswith("café n") for r in lookup.search("café"))
    assert lookup.search("dictionary.") == lookup.search("dictionary")
    assert lookup.search("look/up") == lookup.search("look up")


def test_positional_phrases_and_boolean_combinations(lookup):
    ordinary = lookup.search("look up")
    phrase = lookup.search('"look up"')
    assert len(ordinary) == 5
    assert [r.text.strip() for r in phrase] == ["look up", "look up to sb"]
    assert set(phrase) < set(ordinary)
    left, right = lookup.search("dictionary"), lookup.search("thesaurus")
    assert set(lookup.search("dictionary | thesaurus")) == set(left) | set(right)
    assert set(lookup.search("look & up")) == set(ordinary)


def test_wildcards_order_and_contextual_deduplication(lookup):
    results = lookup.search("run*")
    assert len(results) > 100
    assert any(r.text.startswith("run v") for r in results)
    assert any(r.text.startswith("runner n") for r in results)
    assert [r.source_row for r in results] == sorted(r.source_row for r in results)
    assert len({(r.sense_id, r.display.split(">", 1)[1]) for r in results}) == len(results)
    assert lookup.search("r?n")
    assert lookup.search("r?n") != lookup.search("run*")


def test_smart_is_case_sensitive_and_advanced_facets_are_tokens(lookup):
    results = lookup.search('"IID*"', "st")
    assert len(results) == 7
    assert not lookup.search('"iid*"', "st")
    assert [r.text for r in lookup.search('"F+B*"', "st")] == ["season creep n"]
    assert len(lookup.search("|10|", "as")) > 1000
    assert not lookup.search("no-such-word-zzzz")


@pytest.mark.parametrize("query", ['"', '""', 'dictionary |', '| dictionary', 'cat && dog'])
def test_malformed_queries_are_explained(lookup, query):
    with pytest.raises(QueryError):
        lookup.search(query)


def test_browsing_and_spelling_use_complete_source_headwords(lookup):
    words = lookup.headwords()
    assert len(words) == 41886
    assert [label for _, label, key in words if key == "a"] == ["a", "A"]
    row = lookup.alphabetical("abominable snowman")
    assert words[row][1] == "abominable snowman"
    assert lookup.alphabetical("CAFÉ") == lookup.alphabetical("cafe")
    assert browse_key("ice-cream") == "icecream"
    assert "dictionary" in lookup.suggestions("dictionry")


def test_word_list_headwords_that_queries_cannot_reach(lookup):
    # The query rule joins or drops these characters, so typed searches find
    # nothing (as in the original); a word-list choice still opens the entry.
    for label in ("aide-mémoire", "geddit?", "vitamin B12", "$64000 question", "2:1"):
        assert not lookup.search(label), label
        results = lookup.headword(label)
        assert results, label
        assert all(result.collection == "fs" for result in results)
    assert [r.text.split(" n")[0] for r in lookup.headword("vitamin B12")] == ["vitamin B12"]
    assert lookup.headword("") == [] and lookup.headword("no such headword") == []
