"""Custom Finder layout for the HachiShifter DMG (executed by dmgbuild)."""

import os


stage = os.environ["HACHI_DMG_STAGE"]
background = os.environ["HACHI_DMG_BACKGROUND"]
volume_icon = os.environ["HACHI_DMG_VOLUME_ICON"]

app_name = "HachiShifter Next.app"
files = [
    (os.path.join(stage, app_name), app_name),
    (os.path.join(stage, "licenses"), "licenses"),
    (os.path.join(stage, "BUILD-INFO.txt"), "BUILD-INFO.txt"),
]
symlinks = {"Applications": "/Applications"}
hide = ["licenses", "BUILD-INFO.txt"]

icon = volume_icon
background = background
window_rect = ((240, 180), (800, 450))
default_view = "icon-view"
show_status_bar = False
show_tab_view = False
show_toolbar = False
show_pathbar = False
show_sidebar = False
arrange_by = None
label_pos = "bottom"
text_size = 15.0
icon_size = 136.0
icon_locations = {
    app_name: (200, 230),
    "Applications": (600, 230),
}
format = "UDZO"
filesystem = "HFS+"
