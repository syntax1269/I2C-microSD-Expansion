# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
#
# SPDX-License-Identifier: MIT

"""Sphinx configuration for the I2C microSD Expansion ESP-IDF component."""

import datetime

extensions = ["sphinxcontrib.jquery", "myst_parser"]

source_suffix = {".rst": "restructuredtext", ".md": "markdown"}
master_doc = "index"

project = "I2C microSD Expansion ESP-IDF Component"
author = "I2C microSD Expansion contributors"
creation_year = "2026"
current_year = str(datetime.datetime.now().year)
year_duration = (
    current_year if current_year == creation_year else creation_year + " - " + current_year
)
copyright = year_duration + " I2C microSD Expansion contributors"

version = "0.1.10"
release = "0.1.10"

language = "en"
exclude_patterns = ["_build", "Thumbs.db", ".DS_Store", ".env", "CODE_OF_CONDUCT.md"]
pygments_style = "sphinx"
todo_include_todos = False

html_theme = "sphinx_rtd_theme"
htmlhelp_basename = "I2CmicroSDExpansionEspIdfDoc"

latex_documents = [
    (
        master_doc,
        "I2CmicroSDExpansionESPIDF.tex",
        "I2C microSD Expansion ESP-IDF Component Documentation",
        author,
        "manual",
    )
]

man_pages = [
    (
        master_doc,
        "i2cmicrosdexpansionespidf",
        "I2C microSD Expansion ESP-IDF Component Documentation",
        [author],
        1,
    )
]

texinfo_documents = [
    (
        master_doc,
        "I2CmicroSDExpansionESPIDF",
        "I2C microSD Expansion ESP-IDF Component Documentation",
        author,
        "I2CmicroSDExpansionESPIDF",
        "Host library for the I2C microSD Expansion module.",
        "Miscellaneous",
    )
]
