#!/usr/bin/env python3
"""Build the portfolio while keeping the hand-authored index.html untouched."""

from __future__ import annotations

import hashlib
import html
import re
import shutil
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
INDEX_PATH = ROOT / "index.html"
OUTPUT_PATH = ROOT / "dist"

STYLE_PATTERN = re.compile(r"<style\b[^>]*>(.*?)</style\s*>", re.IGNORECASE | re.DOTALL)
SCRIPT_PATTERN = re.compile(
    r"<script\b(?P<attrs>[^>]*)>(?P<body>.*?)</script\s*>",
    re.IGNORECASE | re.DOTALL,
)
IFRAME_PATTERN = re.compile(r"<iframe\b", re.IGNORECASE)
SRCDOC_PATTERN = re.compile(
    r"(?<![\w:-])srcdoc\s*=\s*(?P<quote>[\"'])(?P<value>.*?)(?P=quote)",
    re.IGNORECASE | re.DOTALL,
)
INLINE_SCRIPT_ASSETS = (
    "assets/site.js",
    "assets/ti-model-data.js",
    "assets/ti-model-viewer.js",
)
BOM_COMPONENTS = (
    "projects/custom-keyboard/interactive-bom/ibom.html",
    "projects/esp32-s3-dev-board/interactive-bom/ibom.html",
    "projects/texas-instruments-mspm0/interactive-bom/ibom.html",
)


def _find_tag_end(source: str, start: int) -> int:
    quote = None
    for position in range(start, len(source)):
        char = source[position]
        if quote:
            if char == quote:
                quote = None
        elif char in ("'", '"'):
            quote = char
        elif char == ">":
            return position + 1
    raise ValueError("Unterminated iframe tag in index.html")


def transform_index(source: str) -> tuple[str, dict[str, bytes]]:
    replacements: list[tuple[int, int, str]] = []
    assets: dict[str, bytes] = {}

    style_matches = list(STYLE_PATTERN.finditer(source))
    if len(style_matches) != 1:
        raise ValueError(f"Expected one inline style block, found {len(style_matches)}")
    style = style_matches[0]
    assets["assets/site.css"] = style.group(1).encode("utf-8")
    replacements.append(
        (style.start(), style.end(), '<link rel="stylesheet" href="assets/site.css">')
    )

    inline_scripts = [
        match
        for match in SCRIPT_PATTERN.finditer(source)
        if not re.search(r"(?<![\w:-])src\s*=", match.group("attrs"), re.IGNORECASE)
    ]
    if len(inline_scripts) != len(INLINE_SCRIPT_ASSETS):
        raise ValueError(
            f"Expected {len(INLINE_SCRIPT_ASSETS)} inline scripts, found {len(inline_scripts)}"
        )
    for match, asset_path in zip(inline_scripts, INLINE_SCRIPT_ASSETS):
        assets[asset_path] = match.group("body").encode("utf-8")
        replacements.append(
            (
                match.start(),
                match.end(),
                f'<script src="{asset_path}"></script>',
            )
        )

    iframe_starts = list(IFRAME_PATTERN.finditer(source))
    if len(iframe_starts) != len(BOM_COMPONENTS):
        raise ValueError(
            f"Expected {len(BOM_COMPONENTS)} embedded BOM iframes, found {len(iframe_starts)}"
        )
    for iframe_match, component_path in zip(iframe_starts, BOM_COMPONENTS):
        tag_start = iframe_match.start()
        tag_end = _find_tag_end(source, tag_start)
        tag = source[tag_start:tag_end]
        srcdoc_matches = list(SRCDOC_PATTERN.finditer(tag))
        if len(srcdoc_matches) != 1:
            raise ValueError(f"Expected one srcdoc attribute for {component_path}")
        srcdoc_match = srcdoc_matches[0]
        src_attributes = list(
            re.finditer(r"(?<![\w:-])src\s*=", tag, re.IGNORECASE)
        )
        if any(
            not srcdoc_match.start("value")
            <= attribute.start()
            < srcdoc_match.end("value")
            for attribute in src_attributes
        ):
            raise ValueError(
                f"Unexpected src attribute on embedded BOM iframe: {component_path}"
            )

        embedded_document = html.unescape(srcdoc_match.group("value")).encode("utf-8")
        component_file = ROOT / Path(component_path)
        if not component_file.is_file() or component_file.read_bytes() != embedded_document:
            raise ValueError(
                f"Embedded BOM differs from its repository component: {component_path}"
            )

        loader = (
            f'<script src="assets/iframe-component-loader.js" '
            f'data-component="{component_path}"></script>'
        )
        value_start = tag_start + srcdoc_match.start("value")
        value_end = tag_start + srcdoc_match.end("value")
        replacements.append(
            (value_start, value_end, html.escape(loader, quote=True))
        )

    assets["assets/iframe-component-loader.js"] = (
        ROOT / "assets/iframe-component-loader.js"
    ).read_bytes()

    generated = source
    for start, end, replacement in sorted(replacements, reverse=True):
        generated = generated[:start] + replacement + generated[end:]

    generated_bytes = generated.encode("utf-8")
    source_size = len(source.encode("utf-8"))
    if len(generated_bytes) >= source_size:
        raise ValueError("Generated index is not smaller than the source index")
    return generated, assets


def build_site() -> tuple[int, int, str]:
    source_bytes = INDEX_PATH.read_bytes()
    source_hash = hashlib.sha256(source_bytes).hexdigest()
    source = source_bytes.decode("utf-8")
    generated, assets = transform_index(source)

    if OUTPUT_PATH.is_symlink():
        raise ValueError(f"Refusing to replace symlinked build output: {OUTPUT_PATH}")
    if OUTPUT_PATH.exists():
        shutil.rmtree(OUTPUT_PATH)
    OUTPUT_PATH.mkdir(parents=True)

    (OUTPUT_PATH / "index.html").write_bytes(generated.encode("utf-8"))
    for relative_path, content in assets.items():
        destination = OUTPUT_PATH / Path(relative_path)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(content)
    shutil.copytree(ROOT / "projects", OUTPUT_PATH / "projects")

    if hashlib.sha256(INDEX_PATH.read_bytes()).hexdigest() != source_hash:
        raise RuntimeError("The source index.html changed during the build")

    return len(source_bytes), len(generated.encode("utf-8")), source_hash


if __name__ == "__main__":
    source_size, generated_size, source_hash = build_site()
    print(f"Built {OUTPUT_PATH.relative_to(ROOT)}")
    print(f"index.html: {source_size:,} -> {generated_size:,} bytes")
    print(f"Source index SHA-256: {source_hash}")
