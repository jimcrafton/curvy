"""Marks on GUI tests, a class or one test. tools/runGuiTests.py reads them from the source, so write them as decorators by these names."""
import os
import unittest

NO_DIALOGS = "CURVY_GUI_NO_DIALOGS"


def dialog_test(item):
    """The test is about Windows' own file dialog and shows it (every other test hands the app its path: App.answer_file_dialog)."""
    return unittest.skipIf(os.environ.get(NO_DIALOGS), "shows Windows' file dialog")(item)


def flaky_test(cause):
    """Cannot be made reliable, for this cause (also in T-15): the runner runs it once more after a failure, and says so."""
    if not cause:
        raise ValueError("say why the test is flaky")
    return lambda item: item
