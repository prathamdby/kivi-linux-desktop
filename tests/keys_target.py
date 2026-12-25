#!/usr/bin/env python3
"""A window for keys_tests: writes what it received to a file.

usage: keys_target.py gtk3|gtk4|terminal FILE
"""
import json
import os
import sys

kind, path = sys.argv[1], sys.argv[2]
state = {"text": "", "returns": 0}


def save():
    with open(path + ".tmp", "w") as out:
        json.dump(state, out)
    os.replace(path + ".tmp", path)


def run_terminal():
    import tty

    tty.setcbreak(sys.stdin.fileno())
    print("selected", flush=True)
    save()
    while True:
        data = os.read(sys.stdin.fileno(), 4096)
        if not data:
            return
        state["returns"] += data.count(b"\n")
        state["text"] += data.replace(b"\n", b"").decode()
        save()


def run_gtk():
    import gi

    gi.require_version("Gtk", "3.0" if kind == "gtk3" else "4.0")
    from gi.repository import GLib, Gtk

    entry = Gtk.Entry()
    entry.set_text("selected")

    def changed(_):
        state["text"] = entry.get_text()
        save()

    def activated(_):
        state["returns"] += 1
        save()

    entry.connect("changed", changed)
    entry.connect("activate", activated)

    window = Gtk.Window(title="keys-target")
    if kind == "gtk3":
        window.add(entry)
        window.show_all()
    else:
        window.set_child(entry)
        window.present()
    entry.grab_focus()
    entry.select_region(0, -1)
    state["text"] = "selected"
    save()
    GLib.MainLoop().run()


run_terminal() if kind == "terminal" else run_gtk()
