"""Setuptools packaging for hosts that install this driver with pip.

MicroPython devices typically copy i2c_microsd.py directly to the filesystem;
this file exists for source distributions and documentation builds only.
"""
from os import path
import io

from setuptools import setup

here = path.abspath(path.dirname(__file__))
with io.open(path.join(here, "DESCRIPTION.rst"), encoding="utf-8") as fh:
    long_description = fh.read()

setup(
    name="i2c_microsd_expansion_micropython",
    version="1.0.2",
    description="MicroPython driver for the I2C microSD Expansion",
    long_description=long_description,
    long_description_content_type="text/x-rst",
    url="https://github.com/syntax1269/I2C_microSD_Expansion_MicroPython",
    license="MIT",
    py_modules=["i2c_microsd"],
    python_requires=">=3.8",
    classifiers=[
        "License :: OSI Approved :: MIT License",
        "Programming Language :: Python :: Implementation :: MicroPython",
        "Topic :: Software Development :: Embedded Systems",
    ],
)
