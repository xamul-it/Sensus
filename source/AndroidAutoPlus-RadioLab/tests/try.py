#!/usr/bin/env python3
"""The app's pages in a window on the PC, to look at and to press: python tests/try.py.  With a file name: a picture of it instead."""
import os
import sys
os.environ.setdefault("QT_QUICK_BACKEND", "software")
from PySide6.QtCore import QTimer, QUrl  # noqa: E402
from PySide6.QtGui import QFont, QGuiApplication  # noqa: E402
from PySide6.QtQuick import QQuickView  # noqa: E402

app = QGuiApplication([])
app.setFont(QFont("Segoe UI"))
view = QQuickView()
view.setTitle("Android Auto+ (local test)")
view.setSource(QUrl.fromLocalFile(os.path.join(os.path.dirname(os.path.abspath(__file__)), "try.qml")))
root = view.rootObject()
if root is None: sys.exit("\n".join(e.toString() for e in view.errors()))
root.setProperty("zoom", min(1.0, (app.primaryScreen().availableGeometry().height() - 50) / 896))
if len(sys.argv) > 1: QTimer.singleShot(700, lambda: (view.grabWindow().save(sys.argv[1]), app.quit()))
view.show()
view.requestActivate()
sys.exit(app.exec())
