# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
#
# SPDX-License-Identifier: MIT

"""Sphinx configuration for the I2C microSD Expansion Zephyr driver."""

import datetime

extensions = ["sphinxcontrib.jquery"]

source_suffix = {".rst": "restructuredtext"}
master_doc = "index"

project = "I2C microSD Expansion Zephyr Driver"
author = "I2C microSD Expansion contributors"
creation_year = "2026"
current_year = str(datetime.datetime.now().year)
year_duration = (
    current_year if current_year == creation_year else creation_year + " - " + current_year
)
copyright = year_duration + " I2C microSD Expansion contributors"

version = "1.0.16"
release = "1.0.16"

language = "en"
exclude_patterns = ["_build", "Thumbs.db", ".DS_Store", ".env"]
pygments_style = "sphinx"
todo_include_todos = False

html_theme = "sphinx_rtd_theme"
htmlhelp_basename = "I2CmicroSDExpansionZephyrdoc"

latex_documents = [
    (
        master_doc,
        "I2CmicroSDExpansionZephyr.tex",
        "I2C microSD Expansion Zephyr Driver Documentation",
        author,
        "manual",
    )
]

man_pages = [
    (
        master_doc,
        "i2cmicrosdexpansionzephyr",
        "I2C microSD Expansion Zephyr Driver Documentation",
        [author],
        1,
    )
]

texinfo_documents = [
    (
        master_doc,
        "I2CmicroSDExpansionZephyr",
        "I2C microSD Expansion Zephyr Driver Documentation",
        author,
        "I2CmicroSDExpansionZephyr",
        "Native Zephyr driver for the I2C microSD Expansion module.",
        "Miscellaneous",
    )
]
