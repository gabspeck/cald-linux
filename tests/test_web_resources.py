import pytest

from cald_native.content import resource_url
from cald_native.webview import resource_request


def test_only_registered_assets_and_corpus_resources_can_be_requested():
    assert resource_request("cald://asset/entry.css") == ("asset", "entry.css")
    assert resource_request(resource_url("fs/include", "00000/0000000/000000000.xml")) == ("fs/include", "00000/0000000/000000000.xml")


@pytest.mark.parametrize("url", ["file:///etc/passwd", "http://example.com/", "cald://asset/../../secret",
    "cald://asset/unapproved.js", "cald://resource/components?path=skAnnotation.js",
    "cald://resource/fs?path=../outside", "cald://resource/fs?path=%2e%2e%2foutside",
    "cald://resource/fs?path=x&path=y", "cald://user@resource/fs?path=x", "cald://resource:80/fs?path=x"])
def test_invalid_and_escaping_resource_requests_are_rejected(url):
    with pytest.raises(ValueError):
        resource_request(url)
