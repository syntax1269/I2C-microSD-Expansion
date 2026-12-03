# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT

"""Sphinx configuration for the MicroPython I2C microSD Expansion library."""

import datetime
import os
import sys

sys.path.insert(0, os.path.abspath(".."))

extensions = [
    "sphinx.ext.autodoc",
    "sphinxcontrib.jquery",
    "sphinx.ext.viewcode",
    "myst_parser",
]

source_suffix = {".rst": "restructuredtext", ".md": "markdown"}
master_doc = "index"

project = "MicroPython I2C microSD Expansion Library"
author = "I2C microSD Expansion contributors"
creation_year = "2026"
current_year = str(datetime.datetime.now().year)
year_duration = (
    current_year if current_year == creation_year else creation_year + " - " + current_year
)
copyright = year_duration + " I2C microSD Expansion contributors"

version = "1.0.0"
release = "1.0.0"

language = "en"
exclude_patterns = ["_build", "Thumbs.db", ".DS_Store", ".env", "DESCRIPTION.rst"]
autodoc_mock_imports = ["machine", "micropython"]

html_theme = "sphinx_rtd_theme"
htmlhelp_basename = "MicroPythonI2CmicroSDExpansiondoc"
