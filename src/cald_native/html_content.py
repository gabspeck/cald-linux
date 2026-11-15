"""Adapt legacy supplemental HTML without executing legacy scripts."""

from html.parser import HTMLParser
import posixpath
import re
from urllib.parse import quote, unquote, urlencode, urlsplit

from .content import COLLECTIONS, action_url, document, escape, resource_url
from .corpus import clean_path
from .paths import CorpusError
from .validation import id_path


ALLOWED = set("div span p h1 h2 h3 h4 h5 h6 table tbody thead tfoot tr td th col colgroup b i u strong em small big sub sup ul ol li dl dt dd pre code blockquote br hr img map area a center font label".split())
VOID = {"br", "hr", "img", "area", "col"}
AREA = re.compile(r"window\.parent\.areaClick\(['\"](\d{9}|)['\"],\s*['\"](\d{9}|)['\"]\);?")


def content_url(collection, path):
    return resource_url(collection, path).replace("cald://resource/", "cald://content/", 1)


class HtmlAdapter(HTMLParser):
    def __init__(self, corpus, collection, path):
        super().__init__(convert_charrefs=True)
        if collection not in COLLECTIONS:
            raise CorpusError("Unknown HTML collection")
        self.corpus, self.collection, self.path = corpus, collection, clean_path(path)
        self.output = []
        self.skip = []
        self.hotspots = []
        self.unsupported_actions = []
        self.inert_targets = []
        self.tags = {}
        self.in_title = False
        self.source_title = []
        self.title = ""
        self.images = []
        self.picture = False

    def relative(self, value):
        value = unquote(value)
        parsed = urlsplit(value)
        if parsed.scheme or parsed.netloc:
            raise CorpusError(f"External HTML resource is not allowed: {value}")
        return clean_path(posixpath.normpath(posixpath.join(posixpath.dirname(self.path), parsed.path)))

    def callback(self, attributes):
        value = attributes.get("area_click", "")
        match = AREA.fullmatch(value)
        if match:
            sense, entry = match.groups()
            if not sense and not entry:
                self.inert_targets.append(value)
                return None
            if sense:
                id_path(sense)
            if entry:
                id_path(entry)
            label = attributes.get("title", "Dictionary word")
            url = f"cald://entry/{entry}#{sense}" if entry else f"cald://sense/{sense}"
            self.hotspots.append({"id": attributes.get("id", ""), "label": label, "sense_id": sense, "entry_id": entry, "url": url,
                                  "shape": attributes.get("shape", "").lower(), "coords": attributes.get("coords", "")})
            return url
        if value:
            self.unsupported_actions.append(value)
        return None

    def handle_starttag(self, tag, values):
        if tag == "title":
            self.in_title = True
        if tag in {"head", "script", "style", "object", "iframe"}:
            self.skip.append(tag)
            return
        if self.skip:
            return
        if tag in {"html", "body", "meta", "link"}:
            return
        attributes = dict(values)
        self.tags[tag] = self.tags.get(tag, 0) + 1
        if tag not in ALLOWED:
            # Preserve unknown textual content but never an executable element.
            return
        safe = {}
        for name in {"title", "id", "class", "name", "usemap", "alt"}:
            if attributes.get(name) is not None:
                safe[name] = attributes[name]
        for name in {"colspan", "rowspan", "width", "height", "border"}:
            value = attributes.get(name, "")
            if value and re.fullmatch(r"\d{1,5}%?", value):
                safe[name] = value
        callback = self.callback(attributes)
        if tag == "a":
            if attributes.get("url", "").isdigit():
                safe["href"] = "cald://source/" + attributes["url"]
            elif attributes.get("href"):
                href = attributes["href"]
                if href.startswith("#"):
                    safe["href"] = href
                elif not urlsplit(href).scheme and not href.startswith("//"):
                    safe["href"] = content_url(self.collection, self.relative(href))
                else:
                    # External help links remain explicit user actions, never requests.
                    if urlsplit(href).scheme in {"https", "http"}:
                        safe["href"] = action_url("external", url=href)
        if tag == "img" and attributes.get("src"):
            safe["src"] = resource_url(self.collection, self.relative(attributes["src"]))
        if tag == "map" and attributes.get("name"):
            safe["id"] = attributes["name"]
        if tag == "area":
            if callback:
                safe["href"] = callback
                safe["alt"] = attributes.get("title", "Dictionary word")
            for name in ("shape", "coords"):
                value = attributes.get(name, "")
                if (name == "shape" and value.casefold() in {"poly", "polygon", "rect", "circle", "default"}) or (name == "coords" and re.fullmatch(r"[\d,\s.-]+", value)):
                    safe[name] = value
        if attributes.get("onclick") and not callback:
            self.unsupported_actions.append(attributes["onclick"])
        if tag == "img" and self.picture:
            self.output.append('<span class="map-image">')
        if tag == "img" and callback:
            self.output.append(f'<a href="{escape(callback)}">')
        self.output.append("<" + tag + "".join(f' {key}="{escape(value)}"' for key, value in safe.items()) + ">")
        if tag == "img" and callback:
            self.output.append("</a>")
        if tag == "img" and self.picture:
            index = len(self.images)
            self.images.append((safe.get("width", "0"), safe.get("height", "0")))
            self.output.append(f"<!--cald-highlight-{index}--></span>")

    def handle_endtag(self, tag):
        if tag == "title":
            self.in_title = False
        if self.skip:
            if tag == self.skip[-1]:
                self.skip.pop()
            return
        if tag in ALLOWED and tag not in VOID:
            self.output.append(f"</{tag}>")

    def handle_startendtag(self, tag, attrs):
        self.handle_starttag(tag, attrs)
        self.handle_endtag(tag)

    def handle_data(self, data):
        if self.in_title:
            self.source_title.append(data)
        if not self.skip:
            self.output.append(escape(data))

    def render(self, *, title="Dictionary supplement", picture=False, focus=None):
        self.picture = picture
        raw = self.corpus.read(self.collection, self.path)
        try:
            source = raw.decode("utf-8")
        except UnicodeDecodeError:
            source = raw.decode("windows-1252")
        self.feed(source)
        self.close()
        title = "".join(self.source_title).strip() or title
        self.title = title
        body = f"<h1>{escape(title)}</h1>" + "".join(self.output)
        for index, (width, height) in enumerate(self.images):
            shapes = []
            for target in self.hotspots:
                if not focus or target["id"] != str(focus) or not re.fullmatch(r"[\d,\s.-]+", target["coords"]):
                    continue
                values = [float(value) for value in re.split(r"[,\s]+", target["coords"].strip()) if value]
                shape = target["shape"]
                if shape in {"poly", "polygon"} and len(values) >= 6 and len(values) % 2 == 0:
                    points = " ".join(f"{values[i]},{values[i+1]}" for i in range(0, len(values), 2))
                    shapes.append(f'<polygon points="{points}"/>')
                elif shape == "rect" and len(values) == 4:
                    x1, y1, x2, y2 = values
                    shapes.append(f'<rect x="{min(x1,x2)}" y="{min(y1,y2)}" width="{abs(x2-x1)}" height="{abs(y2-y1)}"/>')
                elif shape == "circle" and len(values) == 3 and values[2] >= 0:
                    shapes.append(f'<circle cx="{values[0]}" cy="{values[1]}" r="{values[2]}"/>')
            overlay = ""
            if shapes and str(width).isdigit() and str(height).isdigit():
                overlay = f'<svg class="selected-area" viewBox="0 0 {width} {height}" aria-hidden="true">' + "".join(shapes) + "</svg>"
            body = body.replace(f"<!--cald-highlight-{index}-->", overlay)
        if picture and self.hotspots:
            # Named links complement the original map for keyboard users.
            seen = set()
            links = []
            for target in self.hotspots:
                identity = target["sense_id"], target["entry_id"]
                if identity not in seen:
                    links.append(f'<li><a href="{escape(target["url"])}">{escape(target["label"])}</a></li>')
                    seen.add(identity)
            body = '<div class="picture">' + body + "</div><h2>Words in this picture</h2><ul>" + "".join(links) + "</ul>"
        return document(body, title=title)
