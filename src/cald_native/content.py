"""Semantic entry rendering and validated local resource/action URLs."""

from collections import Counter
import html
import json
import re
from urllib.parse import parse_qs, quote, urlencode, urlsplit, unquote
import xml.etree.ElementTree as ET

from .corpus import clean_path
from .paths import CorpusError
from .validation import id_path


COLLECTIONS = frozenset({"fs", "popup_fs", "fs/include", "as", "st", "pict", "thumb", "sound", "study_pages", "exercises", "help", "extra/wordbuild", "extra/vending"})
SOURCE_TAGS = frozenset("b c cat-xref category cg clepan collpan cp-gw cp-head cp-title def dn eg entry examp extraexamp extraexamps fr freq gl gram grams gwblock gwblock_b gwblock_h head hw i idiom idiom_b idiom_h include inf infgrp infl lab label lex mcat nondv note note_icon nu obj phrasal_verb phrasal_verb_b phrasal_verb_h phrase phraserec phraserec_b phraserec_h picref picrefs pos posblock posblock_b posblock_h posblock_t posgram pron prons pronunciation-practice region runon runon_b runon_h sb scat scroll_tag sense sense_b sense_t senseno sk_img sm smartt smartt_container sp spellvar spoken-pron spoken-prons table td text title tr type u upan usage ussymbol v var verb-endings w word-building x xeg xref xtext".split())
BLOCK_TAGS = frozenset("entry head posblock posblock_h posblock_b posblock_t gwblock gwblock_h gwblock_b sense sense_b sense_t idiom idiom_h idiom_b runon runon_h runon_b phrasal_verb phrasal_verb_h phrasal_verb_b phraserec phraserec_h phraserec_b examp extraexamp eg def category cg cp-title cp-head picrefs".split())
SUPPLEMENTS = {"collpan": "Collocations", "clepan": "Common learner errors", "extraexamps": "Extra examples", "upan": "Usage note", "smartt": "SMART thesaurus", "word-building": "Word building", "verb-endings": "Verb endings"}
EXTRA_PANELS = {"word-building": ("extra/wordbuild", "Word building"), "verb-endings": ("extra/vending", "Verb endings")}


def escape(value):
    return html.escape(str(value), quote=True)


BLOCKS = frozenset({"entry", "gwblock", "posblock", "idiom", "runon", "phrasal_verb", "phraserec"})


def pronunciation_variant(node):
    """UK or US, from the speaker icon the original binds Pronuk/Pronus to."""
    icon = node.find("sk_img")
    kind = icon.get("type", "") if icon is not None else ""
    if kind == "snd/us_speak.png":
        return "US"
    if kind == "snd/uk_speak.png":
        return "UK"
    return "US" if "American" in node.get("title", "") else "UK"


def autoplay_reference(references, ancestors, variant, focus=""):
    """The recording autoplay plays, following selectDictItemResult/autoPlayPron.

    The original selects the result's focus element and plays the first
    recording of the chosen variant inside it; an element without a recording
    plays nothing. With no focus, the first recording in the entry plays (the
    first block is selected)."""
    if variant not in ("UK", "US"):
        return None
    for (kind, path), stack in zip(references, ancestors):
        if kind == variant and (not focus or focus in stack):
            return path
    return None


def resource_url(collection, path):
    if collection not in COLLECTIONS:
        raise CorpusError("Unknown resource collection")
    return "cald://resource/" + quote(collection, safe="") + "?" + urlencode({"path": clean_path(path)})


def action_url(action, **arguments):
    return "cald://action/" + action + "?" + urlencode(arguments)


def parse_action(url):
    parsed = urlsplit(url)
    if parsed.scheme != "cald" or parsed.netloc != "action" or parsed.fragment:
        raise CorpusError("Invalid application action")
    action = parsed.path.lstrip("/")
    args = parse_qs(parsed.query, keep_blank_values=True, strict_parsing=True)
    allowed = {"lookup": {"text"}, "play": {"path"}, "note": {"id", "sense"}, "record": {"id", "word", "uk", "us"}, "select": {"id"}, "help": {"topic"},
               "supplement": {"collection", "path"}, "picture": {"row", "area"}, "study": {"group", "row"}, "external": {"url"}}
    if action == "lookup" and set(args) == {"text", "scroll"}:
        allowed["lookup"] = {"text", "scroll"}
    if action not in allowed or set(args) != allowed[action] or any(len(v) != 1 for v in args.values()):
        raise CorpusError("Unknown or malformed application action")
    args = {k: v[0] for k, v in args.items()}
    if any(len(value) > 1000 for value in args.values()):
        raise CorpusError("Application action argument is too long")
    if action in {"note", "record", "select"}:
        id_path(args["id"])
    if action == "note":
        id_path(args["sense"])
    if action == "lookup" and not args["text"].strip():
        raise CorpusError("Lookup text is empty")
    if action == "lookup" and "scroll" in args and not re.fullmatch(r"\d{1,7}", args["scroll"]):
        raise CorpusError("Invalid scroll position")
    if action in {"play", "supplement"}:
        clean_path(args["path"])
    if action == "help" and not re.fullmatch(r"[a-z][a-z-]{0,39}", args["topic"]):
        raise CorpusError("Invalid help topic")
    if action == "record":
        for variant in ("uk", "us"):
            if args[variant]:
                clean_path(args[variant])
    if action == "supplement" and args["collection"] not in {"extra/wordbuild", "extra/vending"}:
        raise CorpusError("Unknown supplement collection")
    if action == "picture" and (not args["row"].isdigit() or not args["area"].isdigit()):
        raise CorpusError("Invalid picture target")
    if action == "study" and (args["group"] not in {"0", "1"} or not args["row"].isdigit() or int(args["row"]) > 31):
        raise CorpusError("Invalid study topic")
    if action == "external":
        target = urlsplit(args["url"])
        if target.scheme not in {"http", "https"} or not target.hostname or target.username or target.password:
            raise CorpusError("Invalid external link")
    return action, args


def parse_xml(data):
    if b"<!DOCTYPE" in data.upper() or b"<!ENTITY" in data.upper():
        raise CorpusError("XML document types and entities are forbidden")
    return ET.fromstring(data)


def document(body, *, title="CALD3"):
    return (f'<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'
            '<meta http-equiv="Content-Security-Policy" content="default-src cald:; script-src cald:; style-src cald: \'nonce-caldpreferences\'; img-src cald:; connect-src none; object-src none; base-uri none; form-action none">'
            f'<title>{escape(title)}</title><link rel="stylesheet" href="cald://asset/entry.css">'
            '<script src="cald://asset/selection.js" defer></script></head><body><main>' + body +
            '<footer>Cambridge Advanced Learner’s Dictionary · Third edition · © Cambridge University Press 2008</footer></main></body></html>')


class Renderer:
    def __init__(self, corpus):
        self.corpus = corpus
        self.tags = Counter()
        self.attributes = Counter()
        self.unknown = Counter()
        self.entry_id = None
        self.ids = set()
        self.audio = []
        self.audio_ancestors = []
        self.id_stack = []

    def render_entry(self, entry_id):
        body, title = self.entry_markup(entry_id)
        return document(body, title=title)

    def entry_markup(self, entry_id):
        """The entry's body markup and title, for pages that show several entries."""
        root = parse_xml(self.corpus.read("fs", id_path(entry_id)))
        self.entry_id = entry_id
        self.ids = set()
        self.audio = []
        # The source IDs enclosing each recording, so autoplay can search the
        # selected element like autoPlayPron(obj).
        self.audio_ancestors = []
        self.id_stack = []
        return self.node(root), "".join(root.find("head/hw").itertext()) if root.find("head/hw") is not None else "Dictionary entry"

    def children(self, node, stack, included, context):
        outer, self.parent = getattr(self, "parent", None), node
        try:
            return escape(node.text or "") + "".join(self.node(child, stack, included, context) + escape(child.tail or "") for child in node)
        finally:
            self.parent = outer

    def node(self, node, stack=(), included=False, context=None):
        tag = node.tag
        self.tags[tag] += 1
        self.attributes.update((tag, attr) for attr in node.attrib)
        if tag in {"script", "iframe", "object", "style"}:
            raise CorpusError(f"Executable source tag is not permitted in entry XML: {tag}")
        if tag not in SOURCE_TAGS and not included:
            self.unknown[tag] += 1
        attributes = ' class="source-' + escape(re.sub(r"[^a-zA-Z0-9_-]", "-", tag)) + '"'
        source_id = node.get("id")
        if not included and tag in BLOCKS and source_id:
            context = source_id
        context = context or self.entry_id
        tracked = bool(source_id) and not included
        if source_id and not included and source_id not in self.ids:
            attributes += f' id="{escape(source_id)}"'
            self.ids.add(source_id)
        if node.get("title"):
            attributes += f' title="{escape(node.get("title"))}"'
        for name, value in node.attrib.items():
            key = re.sub(r"[^a-zA-Z0-9_-]", "-", name)
            attributes += f' data-source-{key}="{escape(value)}"'
        if tag == "include" and "path" in node.attrib:
            path = clean_path(node.attrib["path"])
            if path in stack or len(stack) >= 32:
                raise CorpusError(f"Cyclic or excessively deep include: {path}")
            fragment = parse_xml(self.corpus.read("fs/include", path))
            return '<span class="included-header">' + self.node(fragment, (*stack, path), True, context) + "</span>"
        if tag == "scroll_tag":
            return ""
        if tag == "note":
            return ""
        if tag == "note_icon":
            return f'<a{attributes} href="{escape(action_url("note", id=self.entry_id, sense=context))}">Note</a>'
        if tag == "pronunciation-practice":
            # The original micro binding takes the UK/US recordings next to it
            # (its parent group) and the word from its pword attribute.
            group = self.parent if self.parent is not None else node
            files = {}
            for spoken in group.iter("spoken-pron"):
                files.setdefault(pronunciation_variant(spoken), spoken.get("file", ""))
            url = action_url("record", id=self.entry_id, word=node.get("pword", "")[:256], uk=files.get("UK", ""), us=files.get("US", ""))
            return f'<a{attributes} href="{escape(url)}">Practise pronunciation</a>'
        if tag in EXTRA_PANELS:
            # The source binding opens extra.skn/<collection> with the name after
            # the first slash of its icon's file; entries spell verb endings
            # "vendings/V…", while the collection is vending.skn.
            icon = node.find("sk_img")
            file = icon.get("file", "") if icon is not None else ""
            if "/" not in file:
                raise CorpusError(f"{SUPPLEMENTS[tag]} reference has no source file")
            collection, label = EXTRA_PANELS[tag]
            url = action_url("supplement", collection=collection, path=clean_path(file.split("/")[1] + ".HTM"))
            return f'<a{attributes} href="{escape(url)}">{label}</a>'
        if tag == "sk_img":
            if node.get("src") and not node.get("skin"):
                source = "thumb" if node.get("src") in self.corpus.collection("thumb").paths else "pict"
                image = f'<img{attributes} src="{escape(resource_url(source, node.get("src")))}" alt="Dictionary illustration">'
                target = re.fullmatch(r"openPictureDictionary\((\d+),\s*['\"](\d+)['\"]\)", node.get("onclick", ""))
                if target:
                    return f'<a href="{escape(action_url("picture", row=target[1], area=target[2]))}">{image}</a>'
                return image
            return ""  # Presentation icons are replaced by labelled parent controls.
        if tag == "spoken-pron":
            variant = pronunciation_variant(node)
            self.audio.append((variant, node.attrib["file"]))
            self.audio_ancestors.append(tuple(self.id_stack))
            return f'<a{attributes} data-variant="{variant}" data-path="{escape(node.attrib["file"])}" href="{escape(action_url("play", path=node.attrib["file"]))}">{variant} audio</a>'
        if tag == "smartt":
            # The original SMART popup lists the sense's other categories under
            # "See also"; each category link carries them.
            outer, self.smart_codes = getattr(self, "smart_codes", ()), tuple(x.get("code", "") for x in node.iter("cat-xref"))
            content = self.children(node, stack, included, context)
            self.smart_codes = outer
        else:
            if tracked:
                self.id_stack.append(source_id)
            try:
                content = self.children(node, stack, included, context)
            finally:
                if tracked:
                    self.id_stack.pop()
        if tag == "cat-xref":
            from .thesaurus import category_path
            code = node.attrib["code"]
            category_path(code)
            also = [other for other in getattr(self, "smart_codes", ()) if other != code]
            for other in also:
                category_path(other)
            query = "?" + urlencode({"also": ",".join(also)}) if also else ""
            return f'<a{attributes} href="cald://category/{quote(code, safe="")}{escape(query)}">{content}</a>'
        if tag == "x" and node.get("ref_entry"):
            id_path(node.attrib["ref_entry"])
            return f'<a{attributes} href="cald://entry/{node.attrib["ref_entry"]}#{quote(node.get("focus", ""))}">{content}</a>'
        if tag == "x" and node.get("onclick"):
            target = re.fullmatch(r"openStudyPage\(['\"]([01])['\"],\s*['\"](\d+)['\"]\)", node.get("onclick"))
            if target:
                return f'<a{attributes} href="{escape(action_url("study", group=target[1], row=target[2]))}">{content}</a>'
        if tag == "nondv":
            text = "".join(node.itertext())
            return f'<a{attributes} href="{escape(action_url("lookup", text=text))}">{content}</a>'
        if tag == "picref":
            target = re.fullmatch(r"openPictureDictionary\((\d+),\s*['\"](\d+)['\"]\)", node.get("onclick", ""))
            if target:
                return f'<a{attributes} href="{escape(action_url("picture", row=target[1], area=target[2]))}">{content}</a>'
        if tag in SUPPLEMENTS and tag not in EXTRA_PANELS:
            return f'<details{attributes}><summary>{SUPPLEMENTS[tag]}</summary>{content}</details>'
        if tag == "freq" and not content:
            content = escape(node.get("title", "").split(":", 1)[0])
        if tag == "ussymbol":
            content = "US "
        if tag == "c" and node.get("reglabel"):
            content = f'<span class="source-region">{escape(node.get("reglabel"))} </span>' + content
        html_tag = tag if tag in {"b", "i", "u", "table", "tr", "td"} else "div" if tag in BLOCK_TAGS else "span"
        return f"<{html_tag}{attributes}>{content}</{html_tag}>"
