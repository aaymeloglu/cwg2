#!/usr/bin/env python3
"""Dump the PE resource directory of the original CWG2 executable to text.

One-shot reverse-engineering analysis tool. NOT part of CI — the game
executable is gitignored, so CI never runs this. It needs `pefile`, which is
also not a project dependency; install it into a throwaway venv:

    python3 -m venv /tmp/cwg2-re-venv
    /tmp/cwg2-re-venv/bin/pip install pefile
    /tmp/cwg2-re-venv/bin/python re/scripts/dump_resources.py \
        gamefiles/WIN95/Cwg2.exe re/export-resources

The output directory (default re/export-resources/) is gitignored; the
committed artifact is the hand-written findings note re/notes/resources.md.

What it does: walks DIRECTORY_ENTRY_RESOURCE and, per resource, writes one
readable .txt file. Dialog templates (DLGTEMPLATE/EX), menus, string bundles,
and accelerators are parsed into structured text; cursors/icons/bitmaps/version
are inventoried (id + size) only. Each resource is parsed defensively: a parse
failure prints the id and exception and moves on, so one bad resource never
aborts the whole dump.

The three parse_* functions are pure bytes-in/text-out so they can be checked
by eye against a hexdump of a single resource.
"""

import struct
import sys
import os


# --- Resource type ids (RT_*) -------------------------------------------------
RT_CURSOR = 1
RT_BITMAP = 2
RT_ICON = 3
RT_MENU = 4
RT_DIALOG = 5
RT_STRING = 6
RT_ACCELERATOR = 9
RT_GROUP_CURSOR = 12
RT_GROUP_ICON = 14
RT_VERSION = 16

RT_NAMES = {
    RT_CURSOR: "RT_CURSOR",
    RT_BITMAP: "RT_BITMAP",
    RT_ICON: "RT_ICON",
    RT_MENU: "RT_MENU",
    RT_DIALOG: "RT_DIALOG",
    RT_STRING: "RT_STRING",
    RT_ACCELERATOR: "RT_ACCELERATOR",
    RT_GROUP_CURSOR: "RT_GROUP_CURSOR",
    RT_GROUP_ICON: "RT_GROUP_ICON",
    RT_VERSION: "RT_VERSION",
}

# DLGITEMTEMPLATE control-class ordinals (the 0xFFFF-prefixed atom values).
CONTROL_CLASS_ORDINALS = {
    0x0080: "Button",
    0x0081: "Edit",
    0x0082: "Static",
    0x0083: "ListBox",
    0x0084: "ScrollBar",
    0x0085: "ComboBox",
}

# Common window/dialog style bits, decoded for readability.
STYLE_BITS = [
    (0x80000000, "WS_POPUP"),
    (0x40000000, "WS_CHILD"),
    (0x10000000, "WS_VISIBLE"),
    (0x08000000, "WS_DISABLED"),
    (0x00800000, "WS_VSCROLL"),
    (0x00400000, "WS_HSCROLL"),
    (0x00C00000, "WS_CAPTION"),
    (0x00080000, "WS_SYSMENU"),
    (0x00040000, "WS_THICKFRAME"),
    (0x00020000, "WS_MINIMIZEBOX"),
    (0x00010000, "WS_GROUP"),
    (0x00010000, "WS_MAXIMIZEBOX"),
    (0x01000000, "WS_CLIPCHILDREN"),
    (0x02000000, "WS_CLIPSIBLINGS"),
    (0x00010000, "WS_TABSTOP"),
]

# Dialog-specific style bits (DS_*), overlap the low WORD.
DS_SETFONT = 0x40
DS_STYLES = [
    (0x0001, "DS_ABSALIGN"),
    (0x0002, "DS_SYSMODAL"),
    (0x0004, "DS_3DLOOK"),
    (0x0008, "DS_FIXEDSYS"),
    (0x0040, "DS_SETFONT"),
    (0x0080, "DS_MODALFRAME"),
    (0x0800, "DS_CENTER"),
]

# Menu flags (MF_*).
MF_GRAYED = 0x0001
MF_DISABLED = 0x0002
MF_CHECKED = 0x0008
MF_POPUP = 0x0010
MF_MENUBARBREAK = 0x0020
MF_MENUBREAK = 0x0040
MF_END = 0x0080
MF_SEPARATOR_FLAGS = [
    (0x0001, "GRAYED"),
    (0x0002, "DISABLED"),
    (0x0008, "CHECKED"),
    (0x0010, "POPUP"),
    (0x0020, "MENUBARBREAK"),
    (0x0040, "MENUBREAK"),
    (0x0080, "END"),
]

# Accelerator flag bits (ACCEL.fVirt).
ACCEL_FLAGS = [
    (0x01, "FVIRTKEY"),
    (0x02, "FNOINVERT"),
    (0x04, "FSHIFT"),
    (0x08, "FCONTROL"),
    (0x10, "FALT"),
    (0x80, "LAST"),
]


# --- Low-level readers --------------------------------------------------------
class _Reader:
    """A cursor over a resource blob with WORD/DWORD reads and alignment."""

    def __init__(self, data):
        self.data = data
        self.pos = 0

    def eof(self):
        return self.pos >= len(self.data)

    def word(self):
        v = struct.unpack_from("<H", self.data, self.pos)[0]
        self.pos += 2
        return v

    def dword(self):
        v = struct.unpack_from("<I", self.data, self.pos)[0]
        self.pos += 4
        return v

    def align_dword(self):
        self.pos = (self.pos + 3) & ~3

    def sz_or_ord(self):
        """Read a DLGTEMPLATE sz_Or_Ord field.

        Returns ("", None) for empty (0x0000), ("#N", ordinal) for a single
        0xFFFF-prefixed ordinal WORD, or (text, None) for a UTF-16 string.
        """
        first = self.word()
        if first == 0x0000:
            return "", None
        if first == 0xFFFF:
            ordinal = self.word()
            return "#%d" % ordinal, ordinal
        # UTF-16 string; `first` was its first code unit.
        units = [first]
        while True:
            w = self.word()
            if w == 0x0000:
                break
            units.append(w)
        return b"".join(struct.pack("<H", u) for u in units).decode(
            "utf-16-le", "replace"
        ), None

    def utf16z(self):
        """Read a plain NUL-terminated UTF-16 string (menu/font names)."""
        units = []
        while True:
            w = self.word()
            if w == 0x0000:
                break
            units.append(w)
        return b"".join(struct.pack("<H", u) for u in units).decode(
            "utf-16-le", "replace"
        )


def _decode_flags(value, table):
    hits = [name for bit, name in table if value & bit]
    return " | ".join(hits) if hits else "(none)"


# --- Dialog templates ---------------------------------------------------------
def parse_dialog(data):
    """DLGTEMPLATE or DLGTEMPLATEEX -> readable text. Pure bytes-in/text-out."""
    r = _Reader(data)
    out = []

    # DLGTEMPLATEEX begins with dlgVer=0x0001, signature=0xFFFF.
    peek_ver, peek_sig = struct.unpack_from("<HH", data, 0)
    is_ex = peek_ver == 0x0001 and peek_sig == 0xFFFF

    if is_ex:
        out.append("kind: DLGTEMPLATEEX")
        r.word()  # dlgVer
        r.word()  # signature
        r.dword()  # helpID
        ex_style = r.dword()
        style = r.dword()
        cdit = r.word()
    else:
        out.append("kind: DLGTEMPLATE")
        style = r.dword()
        ex_style = r.dword()
        cdit = r.word()

    x = struct.unpack_from("<h", data, r.pos)[0]; r.pos += 2
    y = struct.unpack_from("<h", data, r.pos)[0]; r.pos += 2
    cx = struct.unpack_from("<h", data, r.pos)[0]; r.pos += 2
    cy = struct.unpack_from("<h", data, r.pos)[0]; r.pos += 2

    out.append("style: 0x%08x  [%s]" % (style, _decode_flags(style, DS_STYLES)))
    out.append("exStyle: 0x%08x" % ex_style)
    out.append("rect (dlg units): x=%d y=%d cx=%d cy=%d" % (x, y, cx, cy))

    menu, _ = r.sz_or_ord()
    cls, _ = r.sz_or_ord()
    title = r.utf16z()
    out.append("menu: %s" % (menu or "(none)"))
    out.append("windowClass: %s" % (cls or "(none)"))
    out.append("title: %r" % title)

    has_font = bool(style & DS_SETFONT) or (
        is_ex and (style & 0x40 or style & 0x2000)
    )
    if has_font:
        pt = r.word()
        if is_ex:
            r.word()  # weight
            r.word()  # italic + charset (byte each)
        face = r.utf16z()
        out.append("font: %d pt  %r" % (pt, face))
    out.append("controls: %d" % cdit)
    out.append("")

    for i in range(cdit):
        r.align_dword()
        if r.eof():
            out.append("  [truncated before control %d]" % i)
            break
        if is_ex:
            r.dword()  # helpID
            item_ex_style = r.dword()
            item_style = r.dword()
        else:
            item_style = r.dword()
            item_ex_style = r.dword()
        ix = struct.unpack_from("<h", data, r.pos)[0]; r.pos += 2
        iy = struct.unpack_from("<h", data, r.pos)[0]; r.pos += 2
        icx = struct.unpack_from("<h", data, r.pos)[0]; r.pos += 2
        icy = struct.unpack_from("<h", data, r.pos)[0]; r.pos += 2
        if is_ex:
            item_id = r.dword()
        else:
            item_id = r.word()

        cls_text, cls_ord = r.sz_or_ord()
        if cls_ord is not None:
            class_name = CONTROL_CLASS_ORDINALS.get(
                cls_ord, "ordinal:0x%04x" % cls_ord
            )
        else:
            class_name = cls_text or "(none)"
        text, _ = r.sz_or_ord()

        # Skip creation-data (extraCount bytes; ex uses a WORD count here too).
        extra = r.word()
        if extra:
            r.pos += extra if is_ex else max(extra - 2, 0)
            # For classic templates extraCount includes its own WORD; guard.

        out.append(
            "  [%d] id=0x%04x (%d)  class=%s" % (i, item_id, item_id, class_name)
        )
        out.append(
            "      rect: x=%d y=%d cx=%d cy=%d" % (ix, iy, icx, icy)
        )
        out.append(
            "      style: 0x%08x  exStyle: 0x%08x" % (item_style, item_ex_style)
        )
        out.append("      text: %r" % text)

    return "\n".join(out)


# --- Menus --------------------------------------------------------------------
def parse_menu(data):
    """MENUHEADER + MENUITEMTEMPLATE tree -> readable text."""
    r = _Reader(data)
    out = []

    version = r.word()
    header_size = r.word()
    out.append("menu version: %d  headerSize: %d" % (version, header_size))
    # Standard (version 0) menu: header is 4 bytes then the item tree.
    r.pos = 4 + header_size

    def parse_items(level):
        """Read one sibling list, recursing into popups.

        A POPUP item owns the items that follow it (its children) — even when
        the popup itself carries MF_END. MF_END marks "last sibling at this
        level"; it governs when THIS list ends, not when a popup's subtree does.
        So we always descend into a popup's children before honoring its END.
        """
        indent = "  " * (level + 1)
        while not r.eof():
            flags = r.word()
            if flags & MF_POPUP:
                text = r.utf16z()
                out.append(
                    "%s+ POPUP %r  [%s]"
                    % (indent, text, _decode_flags(flags, MF_SEPARATOR_FLAGS))
                )
                parse_items(level + 1)  # consume this popup's subtree first
            else:
                item_id = r.word()
                text = r.utf16z()
                label = text if text else "(separator)"
                out.append(
                    "%s- id=0x%04x (%d)  %r  [%s]"
                    % (
                        indent,
                        item_id,
                        item_id,
                        label,
                        _decode_flags(flags, MF_SEPARATOR_FLAGS),
                    )
                )
            if flags & MF_END:  # last sibling at this level — return to parent
                return

    parse_items(0)
    return "\n".join(out)


# --- String bundles -----------------------------------------------------------
def parse_strings(data, bundle_id):
    """A 16-entry RT_STRING bundle -> `id<TAB>string` lines.

    Real string id = (bundle_id - 1) * 16 + index. Each entry is a Pascal-style
    UTF-16 run: a WORD length (in characters) then that many UTF-16 code units.
    """
    r = _Reader(data)
    out = []
    base = (bundle_id - 1) * 16
    for index in range(16):
        if r.eof():
            break
        length = r.word()
        if length == 0:
            continue
        units = [r.word() for _ in range(length)]
        text = b"".join(struct.pack("<H", u) for u in units).decode(
            "utf-16-le", "replace"
        )
        out.append("%d\t%s" % (base + index, text))
    return "\n".join(out)


# --- Accelerators -------------------------------------------------------------
def parse_accelerators(data):
    """ACCEL table -> readable text.

    Each RT_ACCELERATOR resource entry is 8 bytes: fFlags(WORD), key(WORD),
    cmd(WORD), padding(WORD). The 0x80 bit of fFlags marks the final entry.
    """
    r = _Reader(data)
    out = []
    guard = 0
    while not r.eof() and guard < 100000:
        guard += 1
        fVirt = r.word()
        key = r.word()
        cmd = r.word()
        r.word()  # padding to 8-byte entry stride
        out.append(
            "cmd=0x%04x (%d)  key=0x%04x  flags=[%s]"
            % (cmd, cmd, key, _decode_flags(fVirt, ACCEL_FLAGS))
        )
        if fVirt & 0x80:  # LAST entry
            break
    return "\n".join(out)


# --- Resource walk ------------------------------------------------------------
def _entry_id(entry):
    """Return (numeric_id_or_None, name_str) for a resource directory entry."""
    if entry.name is not None:
        return None, str(entry.name)
    return entry.id, "%d" % entry.id


def _leaf_bytes(pe, data_entry):
    rva = data_entry.struct.OffsetToData
    size = data_entry.struct.Size
    return pe.get_memory_mapped_image()[rva : rva + size], size


def main(exe_path, out_dir):
    import pefile

    pe = pefile.PE(exe_path)
    if not hasattr(pe, "DIRECTORY_ENTRY_RESOURCE"):
        print("no resource directory in %s" % exe_path)
        return 1

    os.makedirs(out_dir, exist_ok=True)
    counts = {}

    for type_entry in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        type_id = type_entry.id
        type_name = RT_NAMES.get(type_id) or ("TYPE_%s" % type_id)

        for name_entry in type_entry.directory.entries:
            res_id, res_label = _entry_id(name_entry)
            # Each named/id resource has a language sub-directory; take the first.
            lang_entry = name_entry.directory.entries[0]
            try:
                blob, size = _leaf_bytes(pe, lang_entry.data)
            except Exception as exc:  # noqa: BLE001 - loud per-resource failure
                print("FAIL %s id=%s: could not read leaf: %r"
                      % (type_name, res_label, exc))
                continue

            counts[type_name] = counts.get(type_name, 0) + 1

            try:
                if type_id == RT_DIALOG:
                    body = parse_dialog(blob)
                    fname = "dialog_%s.txt" % res_label
                elif type_id == RT_MENU:
                    body = parse_menu(blob)
                    fname = "menu_%s.txt" % res_label
                elif type_id == RT_STRING:
                    body = parse_strings(blob, res_id if res_id else 0)
                    fname = "string_%s.txt" % res_label
                elif type_id == RT_ACCELERATOR:
                    body = parse_accelerators(blob)
                    fname = "accel_%s.txt" % res_label
                else:
                    # Inventory-only resource types.
                    body = "%s id=%s  size=%d bytes" % (
                        type_name, res_label, size)
                    fname = "%s_%s.txt" % (type_name.lower(), res_label)
            except Exception as exc:  # noqa: BLE001 - loud per-resource failure
                print("FAIL %s id=%s: %r" % (type_name, res_label, exc))
                continue

            header = "# %s  id=%s  (%d bytes)\n\n" % (type_name, res_label, size)
            with open(os.path.join(out_dir, fname), "w") as fh:
                fh.write(header + body + "\n")

    print("dumped resources by type:")
    for name in sorted(counts):
        print("  %-16s %d" % (name, counts[name]))
    print("output: %s" % out_dir)
    return 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        print("usage: dump_resources.py <Cwg2.exe> <out_dir>", file=sys.stderr)
        sys.exit(2)
    sys.exit(main(sys.argv[1], sys.argv[2]))
