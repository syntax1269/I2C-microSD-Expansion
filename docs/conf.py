# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
#
# SPDX-License-Identifier: MIT

"""Sphinx configuration for the I2C microSD Expansion platform documentation.

The pages in this directory are written in Markdown and rendered with
MyST-Parser. Where a document is already authoritative elsewhere in the
repository (the wire protocol reference and the conformance requirements), the
page includes that file instead of copying it, so the repository and this site
cannot drift apart.
"""

import datetime
import os

extensions = [
    "myst_parser",
    "sphinxcontrib.jquery",
]

source_suffix = {".rst": "restructuredtext", ".md": "markdown"}
root_doc = "index"

project = "I2C microSD Expansion"
author = "I2C microSD Expansion contributors"
creation_year = "2026"
current_year = str(datetime.datetime.now().year)
year_duration = (
    current_year if current_year == creation_year else creation_year + " - " + current_year
)
copyright = year_duration + " I2C microSD Expansion contributors"

# The site documents the current state of the module and its libraries, not a
# single library release, so it follows the branch Read the Docs is building.
version = os.environ.get("READTHEDOCS_VERSION", "latest")
release = version

language = "en"
exclude_patterns = ["_build", "Thumbs.db", ".DS_Store", ".env"]
# Plain-text index files copied verbatim to the root of the built site (no HTML
# wrapping, not parsed as source documents).
html_extra_path = ["llms.txt", "llms-full.txt"]
pygments_style = "sphinx"
todo_include_todos = False

myst_enable_extensions = ["colon_fence", "deflist"]
myst_heading_anchors = 3

html_theme = "sphinx_rtd_theme"
html_theme_options = {"navigation_depth": 3}
htmlhelp_basename = "I2CmicroSDExpansiondoc"

latex_documents = [
    (
        root_doc,
        "I2CmicroSDExpansion.tex",
        "I2C microSD Expansion Documentation",
        author,
        "manual",
    )
]

man_pages = [
    (
        root_doc,
        "i2cmicrosdexpansion",
        "I2C microSD Expansion Documentation",
        [author],
        1,
    )
]

texinfo_documents = [
    (
        root_doc,
        "I2CmicroSDExpansion",
        "I2C microSD Expansion Documentation",
        author,
        "I2CmicroSDExpansion",
        "Storage and peripheral expansion over I2C.",
        "Miscellaneous",
    )
]
