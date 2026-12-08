#------------------------------------------------------------------------
#
# Install script for qwiic_sd_expansion_py, an independent driver for the
# I2C microSD Expansion module in the Qwiic ecosystem.
#
# It uses the sparkfun_qwiic_i2c transport for platform-independent I2C
# access and follows the Qwiic driver conventions, so the qwiic package can
# discover it. It is not authored, published or endorsed by SparkFun
# Electronics.
#
# More information on qwiic is at https://www.sparkfun.com/qwiic
#
#==================================================================================
# Copyright (c) 2026 I2C microSD Expansion contributors
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.
#==================================================================================

from setuptools import setup
from os import path
import io

here = path.abspath(path.dirname(__file__))

# get the long description from README.md, the same source the CircuitPython
# port uses: PyPI renders it as Markdown, so the project page carries the full
# feature list instead of a one-paragraph summary.
with io.open(path.join(here, "README.md"), encoding="utf-8") as f:
    long_description = f.read()

setup(

    name='qwiic_sd_expansion_py',

    # Versions should comply with PEP440.  For a discussion on single-sourcing
    # the version across setup.py and the project code, see
    # http://packaging.python.org/en/latest/tutorial.html#version
    version='1.0.20',

    description='Qwiic Python driver for the I2C microSD Expansion module',
    long_description_content_type='text/markdown',
    long_description=long_description,

    # The project's main homepage.
    url='https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py',

    # Author details
    author='syntax1269',
    author_email='syntax1269@users.noreply.github.com',
    maintainer='syntax1269',
    maintainer_email='syntax1269@users.noreply.github.com',

    install_requires=['sparkfun_qwiic_i2c'],
    python_requires='>=3.8',

    project_urls={
        'Source': 'https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py',
        'Documentation': 'https://i2c-microsd-expansion-qwiic-py.readthedocs.io/',
        'Changelog': 'https://github.com/syntax1269/I2C_microSD_Expansion_Qwiic_Py/blob/main/CHANGELOG.md',
        'Umbrella project': 'https://github.com/syntax1269/I2C-microSD-Expansion',
    },

    # Choose your license
    license='MIT',

    # See https://pypi.python.org/pypi?%3Aaction=list_classifiers
    classifiers=[
        # How mature is this project? Common values are
        #   3 - Alpha
        #   4 - Beta
        #   5 - Production/Stable
        'Development Status :: 5 - Production/Stable',

        # Indicate who your project is intended for
        'Intended Audience :: Developers',
        'Topic :: Software Development :: Build Tools',

        # Pick your license as you wish (should match "license" above)
        'License :: OSI Approved :: MIT License',

        # Specify the Python versions you support here.
        'Programming Language :: Python :: 3',

    ],

    # What does your project relate to?
    keywords='electronics, maker, qwiic, i2c, sd, storage',

    # You can just specify the packages manually here if your project is
    # simple. Or you can use find_packages().
    py_modules=["qwiic_sd_expansion_py"],

)
