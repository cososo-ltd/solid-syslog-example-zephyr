"""The application's version, as app/VERSION states it."""

import pathlib
import re

VERSION_FILE = pathlib.Path(__file__).resolve().parent.parent / "app" / "VERSION"


def stated():
    """The version as Zephyr gives it to the application: major, minor and
    patch level, and the extra version after a hyphen where there is one."""
    fields = dict(re.findall(r"^(\w+)\s*=\s*(\S*)\s*$", VERSION_FILE.read_text(encoding="ascii"), re.MULTILINE))
    version = f"{fields['VERSION_MAJOR']}.{fields['VERSION_MINOR']}.{fields['PATCHLEVEL']}"
    extra = fields.get("EXTRAVERSION", "")
    return f"{version}-{extra}" if extra else version
