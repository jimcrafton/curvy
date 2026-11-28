r"""The paths the GUI tests depend on. Importing this puts newui's test driver on sys.path.

The default is the newui checkout the app is built from; set the NEWUI_DIR environment variable to use another one.
"""
import os
import sys

REPO_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SAMPLES_DIR = os.path.join(REPO_DIR, "Resources", "samples")
NEWUI_DIR = os.environ.get("NEWUI_DIR", os.path.join(REPO_DIR, "3rdparty", "newui"))

sys.path.insert(0, os.path.join(NEWUI_DIR, "tools", "guitest"))
