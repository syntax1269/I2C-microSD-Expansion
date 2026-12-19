"""Setuptools packaging for hosts that install this driver with pip.

MicroPython devices typically copy i2c_microsd.py directly to the filesystem;
this file exists for source distributions and documentation builds only.
"""
from os import path
import io

from setuptools import setup

here = path.abspath(path.dirname(__file__))
# README.md is the long description, the same source and content type the
# CircuitPython and Qwiic ports use, so the package page carries the driver's
# feature list instead of a short summary.
with io.open(path.join(here, "README.md"), encoding="utf-8") as fh:
    long_description = fh.read()

setup(
    name="i2c_microsd_expansion_micropython",
    version="1.0.19",
    description="MicroPython driver for the I2C microSD Expansion",
    long_description=long_description,
    long_description_content_type="text/markdown",
    url="https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython",
    project_urls={
        "Source": "https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython",
        "Documentation": "https://i2c-microsd-expansion-micropython.readthedocs.io/",
        "Changelog": "https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython/blob/main/CHANGELOG.md",
        "Umbrella project": "https://github.com/syntax1269/I2C-microSD-Expansion",
    },
    license="MIT",
    py_modules=["i2c_microsd"],
    python_requires=">=3.8",
    classifiers=[
        "License :: OSI Approved :: MIT License",
        "Programming Language :: Python :: Implementation :: MicroPython",
        "Topic :: Software Development :: Embedded Systems",
    ],
)
