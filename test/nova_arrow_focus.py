"""Synthetic checks for native arrow selection, panel highlights and commits."""
import re


def verify(api):
    r, sid, prop, state, commit, reset, typ = (
        api[k] for k in ("r", "sid", "prop", "state", "commit", "reset", "typ"))
    down, up, refresh = 0xff54, 0xff52, 0xffd1

    def press(key):
        assert commit(key) is None
        state()

    def focus(raw, at, layout="flypy", *, english=True, jianpin=False, typos=False):
        reset(layout)
        r.RimeSetProperty(sid, b"nova_lm_history", b"-")
        r.RimeSetOption(sid, b"english", int(english))
        if jianpin:
            api["enable_plugins"]("sp-jianpin", shuangpin_partial=True)
        if typos:
            api["enable_plugins"](shuangpin_neighbor=True, shuangpin_transpose=True)
        typ(raw)
        r.RimeSetProperty(sid, b"nova_qp_click", str(at).encode())
        press(refresh)

    def panel():
        blocks = [row.split("\t") for row in prop("nova_tree").splitlines()]
        focused = [row for row in blocks if "f" in row[0].split("a")[0]]
        assert len(focused) == 1, blocks
        block = focused[0]
        choices = [value.split("\x1f") for value in block[5:]]
        current = re.search(r"h(\d+)", block[0])
        index = int(current[1]) if current else 0
        if index:
            selected = choices[index - 1]
            assert selected[0] == block[4].split("\x1f")[0], (block, selected)
            assert selected[0] in state()[0], (block, state())
            assert selected[2:4] == [block[2], block[1]], (block, selected)
        return index, [alt[0] for alt in choices]

    private = prop("nova_input_private")
    r.RimeSetProperty(sid, b"nova_input_private", b"1")
    try:
        for layout in ("flypy", "zrm", "mspy", "sogou"):
            for raw, word in (("niaima", "AI"), ("niuiyige", "UI")):
                focus(raw, 4, layout)
                index, first = panel()
                assert index == 0 and first[0] == word and first.count(word) == 1, (layout, first)
                press(down)
                assert panel() == (1, first)
                for _ in range(2):
                    press(0xffffff)
                    assert panel() == (1, first)
                press(down)
                assert panel() == (2, first)
                press(up)
                assert panel() == (1, first)
                arrow = commit()
                assert arrow and word in arrow, (layout, arrow)
                focus(raw, 4, layout)
                press(ord("1"))
                assert commit() == arrow, (layout, raw, arrow)

        # Cross the page boundary in both directions, including a prefix
        # whose chosen span no longer contains the original caret.
        focus("niaima", 4)
        original = state()[0]
        _, first = panel()
        assert len(first) == 6
        for i in range(len(first)):
            press(down)
            assert panel() == (i + 1, first)
        press(down)
        index, second = panel()
        assert index == 1 and "AI" not in second
        for i in reversed(range(len(first) + 1)):
            press(up)
            assert panel() == (i, first)
        assert state()[0] == original
        focus("niaima", 4)
        press(ord("="))
        assert panel() == (0, second)
        press(down)
        assert panel() == (1, second)

        # An alternative mixed segmentation must not overwrite the focus
        # list belonging to the tree that actually reached the panel.
        focus("niuiaima", 4)
        _, first = panel()
        assert first[:2] == ["UI", "AI"], first
        for i in range(2):
            press(down)
            assert panel() == (i + 1, first)

        # Compare against the visible row, even when the model has reordered it.
        # A shorter word can end before the caret or split a multi-character word.
        for raw, at, layout, english in (
            ("womfde", 4, "flypy", False), ("beijing", 3, "quanpin", False),
            ("xian", 4, "quanpin", True), ("woxianma", 6, "quanpin", True),
            ("aima", 2, "flypy", True), ("niapima", 5, "flypy", True),
            ("nicpuma", 5, "flypy", True), ("nigpuma", 5, "flypy", True),
        ):
            focus(raw, at, layout, english=english)
            original = state()[0]
            _, first = panel()
            assert first, (layout, raw)
            for i in range(1, len(first) + 1):
                press(down)
                assert panel() == (i, first), (layout, raw, i, first, panel())
            for i in reversed(range(len(first))):
                press(up)
                assert panel() == (i, first), (layout, raw, i, first, panel())
            assert state()[0] == original, (layout, raw, original, state())

        # Plugins can extend the normal six rows and use one coded syllable
        # for a longer Chinese word, both in isolation and within a sentence.
        for raw, at in (("sj", 1), ("hj", 1), ("wosj", 3), ("sjma", 1)):
            focus(raw, at, english=False, jianpin=True)
            _, first = panel()
            assert len(first) == 9, (raw, first)
            for i in range(1, 10):
                press(down)
                assert panel() == (i, first)
            press(down)
            index, second = panel()
            assert index == 1 and not set(first[6:]).intersection(second)
            press(up)
            assert panel() == (9, first)
            arrow = commit()
            assert first[-1] in arrow, (first, arrow)
            focus(raw, at, english=False, jianpin=True)
            assert (commit(ord("9")) or commit()) == arrow
            focus(raw, at, english=False, jianpin=True)
            press(ord("="))
            assert panel() == (0, second)
            press(down)
            assert panel() == (1, second)
            press(up)
            assert panel() == (9, first)
            press(0xff56)  # PageDown while cycling changes page, not the selected text.
            assert panel() == (0, second) and state()[0] == arrow

        # Use the reviewed entry's actual label and code. A different correction
        # may win after a model reload, so avoid assuming a fixed rank.
        reviewed = 0
        for raw in ("nich", "nihv", "nhic", "wouonhic"):
            focus(raw, len(raw), typos=True)
            base = prop("nova_tree_input")
            fields = next(line.split("\t") for line in prop("nova_tree").splitlines()
                          if "f" in line.split("\t")[0])
            choices = [value.split("\x1f") for value in fields[5:]]
            match = next(((i, alt) for i, alt in enumerate(choices, 1)
                          if len(alt) == 5 and alt[1] in ("s", "n")), None)
            if not match:
                continue
            reviewed += 1
            label, alt = match
            _, first = panel()
            for i in range(1, label + 1):
                press(down)
                assert panel() == (i, first)
            assert prop("nova_tree_input") == alt[4]
            press(up)
            if label == 1 or len(choices[label - 2]) < 5:
                assert prop("nova_tree_input") == base
            press(down)
            assert panel() == (label, first)
            preview = state()[0]
            assert alt[0] in preview and commit() == preview
        assert reviewed, "no reviewed correction reached the focused panel"
    finally:
        r.RimeClearComposition(sid)
        r.RimeSetProperty(sid, b"nova_input_private", private.encode())
    print("PASS arrow focus, highlighted spans, numeric parity, refresh and paging", flush=True)
