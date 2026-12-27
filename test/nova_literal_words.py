"""Synthetic spelling-memory checks for the isolated Windows input harness."""

# The fixture deliberately shares a dictionary prefix with a learned compound.
DICTIONARY = [('lumen', 'lumen'), ('aqz', 'aqz'), ('7Q', '7Q'), ('Qv6', 'Qv6'), ('9Qv2', '9Qv2')]
FOCUSED_WORD = 'FaY'
MEMORY_WORD = 'KaY'
WORDS = ['Lumen' + chr(81 + i) + chr(118 + i) for i in range(2)]
WORDS += ['lumenqz', 'LumenQv8']


def prepare(user):
    target = user / 'en_dicts/en_custom.dict.yaml'
    target.parent.mkdir(exist_ok=True)
    target.write_text('---\nname: en_custom\nversion: "1"\n...\n' +
                      ''.join(text + '\t' + code + '\n' for text, code in
                              DICTIONARY + [(word, word.lower()) for word in (FOCUSED_WORD, MEMORY_WORD)]), encoding='utf-8')
    (user / 'nova_acronyms.txt').write_text('ArchiveQv\t3\nStoredQv\t2\n', encoding='utf-8')
    (user / 'nova_mixed_words.txt').write_text('flypy\tqvni\t3\t2:1:Qv\t4:0:你\n', encoding='utf-8')
    probe = user / 'lua/nova_test_userdict.lua'
    probe.parent.mkdir(exist_ok=True)
    probe.write_text('''local function init(env)
    env.memory=Memory(env.engine,env.engine.schema,"nova_windows_userdict")
end
local function func(key,env)
    if key.keycode~=0xffd2 or key:release() then return 2 end
    local rows={}
    if env.memory:user_lookup("~nova.",true) then
        for entry in env.memory:iter_user() do
            rows[#rows+1]=entry.custom_code.."\\t"..entry.text.."\\t"..entry.commit_count
        end
    end
    env.engine.context:set_property("nova_test_userdict",table.concat(rows,"\\n"))
    return 1
end
return {init=init,func=func}
''', encoding='utf-8')
    schema = user / 'build/nova.schema.yaml'
    schema.write_text(schema.read_text(encoding='utf-8').replace('  processors:\n',
                      '  processors:\n    - "lua_processor@*nova_test_userdict"\n', 1), encoding='utf-8')


def user_entries(api):
    api['r'].RimeProcessKey(api['sid'], 0xffd2, 0)
    return [line.split('\t') for line in api['prop']('nova_test_userdict').splitlines()]


def spelling_counts(api):
    return {text: str(min(3, int(count))) for code, text, count in user_entries(api)
            if code.startswith('~nova.literal/')}


def verify_focused(api):
    r, sid = api['r'], api['sid']
    prop, state, reset, commit = (api[k] for k in ('prop', 'state', 'reset', 'commit'))
    private = {key: prop(key) for key in ('nova_input_private', 'nova_cloud_private')}
    for key in private: r.RimeSetProperty(sid, key.encode(), b'1')

    def fresh(raw, layout, enabled=True):
        reset(layout)
        r.RimeSetProperty(sid, b'nova_lm_history', b'-')
        r.RimeSetOption(sid, b'english', enabled)
        api['typ'](raw)

    def focus(at):
        r.RimeSetProperty(sid, b'nova_qp_click', str(at).encode())
        r.RimeProcessKey(sid, 0xffd1, 0)
        state()

    # The same dictionary spelling is manually available inside a sentence,
    # without changing the automatic Chinese result or waiting for its timer.
    for layout in ('flypy', 'zrm', 'mspy', 'sogou'):
        for prefix in ('', 'ni'):
            raw = prefix + FOCUSED_WORD.lower() + 'dema'
            for mode, waiting, manual in [('number', '', ''), ('click', '1', ''), ('arrow', '', '1')]:
                r.RimeSetProperty(sid, b'nova_suggestions_waiting', waiting.encode())
                r.RimeSetProperty(sid, b'nova_suggestions_manual', manual.encode())
                fresh(raw, layout)
                original = state()[0]
                assert FOCUSED_WORD not in original and FOCUSED_WORD + '\x1fe' not in prop('nova_tree')
                focus(len(prefix) + len(FOCUSED_WORD))
                rows = [line.split('\t') for line in prop('nova_tree').splitlines()]
                block = next((row for row in rows if 'f' in row[0].split('a')[0]), None)
                assert block, (layout,raw,mode,prop('nova_cursor'),prop('nova_qp_map'),prop('nova_qp_raw'),rows)
                alt = block[5].split('\x1f')
                assert alt == [FOCUSED_WORD, 'e', block[2], block[1]], (layout, raw, block)
                offsets = list(map(int, prop('nova_qp_map').split(',')))
                assert (offsets[int(alt[3])], offsets[int(alt[2])]) == (len(prefix), len(prefix) + len(FOCUSED_WORD))
                assert state()[0] == original
                expected = ''.join(FOCUSED_WORD if row is block else row[4].split('\x1f')[0] for row in rows)
                if mode == 'click':
                    r.RimeSetProperty(sid, b'nova_pick', b'1')
                key = {'number': ord('1'), 'click': 0xffd1, 'arrow': 0xff54}[mode]
                assert commit(key) is None
                assert state()[0] == expected, (layout, mode, state(), expected)
                assert prop('nova_qp_raw') == raw
                for _ in range(2):
                    r.RimeProcessKey(sid, 0xffffff, 0)
                    assert state()[0] == expected
                assert '\x1fq\x1f' not in prop('nova_tree')
                assert commit() == expected

            fresh(raw, layout)
            original = state()[0]
            focus(len(prefix) + len(FOCUSED_WORD))
            assert commit() == original
            fresh(raw, layout, False)
            focus(len(prefix) + len(FOCUSED_WORD))
            assert FOCUSED_WORD + '\x1fe' not in prop('nova_tree')
    for key in (b'nova_suggestions_waiting', b'nova_suggestions_manual'):
        r.RimeSetProperty(sid, key, b'')
    r.RimeClearComposition(sid)
    for key, value in private.items(): r.RimeSetProperty(sid, key.encode(), value.encode())
    print('PASS focused spelling: local lookup, casing, spans, gates, number/click/arrow, refresh and Space', flush=True)


def verify(api, persisted=False):
    verify_focused(api)
    verify_compounds(api)
    r, sid, user = (api[k] for k in ('r', 'sid', 'user'))
    prop, state, reset, commit = (api[k] for k in ('prop', 'state', 'reset', 'commit'))

    def fresh(raw, layout='flypy'):
        reset(layout)
        r.RimeSetProperty(sid, b'nova_lm_history', b'-')
        for letter in raw:
            key = 0xffb0 + int(letter) if letter.isdigit() else ord(letter)
            r.RimeProcessKey(sid, key, 0)
            state()

    def records():
        return spelling_counts(api)

    def word_rows():
        return [line.split('\t') for line in prop('nova_tree').splitlines()]

    def word_block(word, raw):
        rows = [row for row in word_rows() if row[4].split('\x1f')[0] == word]
        assert len(rows) == 1, (word, prop('nova_tree'))
        row = rows[0]
        offsets = list(map(int, prop('nova_qp_map').split(',')))
        assert raw[offsets[int(row[1])]:offsets[int(row[2])]].lower() == word.lower(), row
        return row

    if not persisted:
        for word in WORDS:
            for count in range(1, 4):
                fresh(word)
                actual = commit(0xff0d)
                assert actual == word, (word, count, actual, prop('nova_qp_raw'))
                assert records().get(word) == str(count), records()
                if count < 3:
                    fresh(word.lower())
                    assert not any('w' in row[0].split('a')[0] and row[4].split('\x1f')[0] == word for row in word_rows())

        # Decoded commits, cancellation, private input and disabled mixing do
        # not learn an unchosen literal word. Known spellings stay canonical.
        baseline = records()
        for mode in ('space', 'cancel', 'private', 'disabled', 'known'):
            for _ in range(3):
                reset('flypy')
                for key in (b'nova_input_private', b'nova_cloud_private'):
                    r.RimeSetProperty(sid, key, b'1' if mode == 'private' else b'')
                if mode == 'disabled': r.RimeSetOption(sid, b'english', 0)
                api['typ']('Lumen' if mode == 'known' else 'LumenXq')
                if mode == 'cancel': r.RimeClearComposition(sid)
                else: assert commit(32 if mode == 'space' else 0xff0d)
            assert records() == baseline, (mode, records())
        for key in (b'nova_input_private', b'nova_cloud_private'):
            r.RimeSetProperty(sid, key, b'')

    for word in WORDS:
        assert records().get(word) == '3', records()
        for layout in ('flypy', 'zrm', 'mspy', 'sogou', 'quanpin'):
            fresh(word.lower(), layout)
            assert state()[0] == word, (layout, word, state())
            assert commit() == word
        # Mixed case is accepted only for a learned span, so auxiliary capitals
        # on an unrelated Chinese span remain covered by the existing suite.
        for middle in (word.lower(), word[0].lower() + word[1:]):
            raw = 'ni' + middle + 'ma'
            fresh(raw)
            assert word in state()[0], state()
            assert 'w' in word_block(word, raw)[0].split('a')[0]
            before = state()[0]
            r.RimeProcessKey(sid, 0xffffff, 0)
            assert state()[0] == before
            assert commit() == before

    for word, _ in DICTIONARY:
        raw = 'ni' + word.lower() + 'ma'
        fresh(raw)
        word_block(word, raw)
        shown = state()[0]
        assert word in shown and commit() == shown

    for word in WORDS + [word for word, _ in DICTIONARY]:
        raw = 'ni' + word.lower() + 'li' + word.lower() + 'ma'
        fresh(raw)
        rows = [row for row in word_rows() if row[4].split('\x1f')[0] == word]
        offsets = list(map(int, prop('nova_qp_map').split(',')))
        assert len(rows) == 2, (word, prop('nova_tree'))
        for row in rows:
            assert raw[offsets[int(row[1])]:offsets[int(row[2])]] == word.lower(), row
        shown = state()[0]
        assert shown.count(word) == 2 and commit() == shown

    fresh(WORDS[0].lower())
    r.RimeSetProperty(sid, b'nova_qp_click', b'2')
    r.RimeProcessKey(sid, 0xffd1, 0)
    r.RimeProcessKey(sid, ord('x'), 0); state()
    raw = WORDS[0].lower()
    assert prop('nova_qp_raw') == raw[:2] + 'x' + raw[2:]
    r.RimeProcessKey(sid, 0xff08, 0); state()
    assert prop('nova_qp_raw') == raw and state()[0] == WORDS[0]
    r.RimeClearComposition(sid)
    print('PASS literal words: three commits, case, complete spans, digits, privacy, editing and restart=' + str(persisted), flush=True)


def verify_compounds(api):
    r, sid, prop, state, commit = (api[k] for k in ('r', 'sid', 'prop', 'state', 'commit'))
    private = {key: prop(key) for key in ('nova_input_private', 'nova_cloud_private')}
    for key in private: r.RimeSetProperty(sid, key.encode(), b'1')

    def fresh(raw, layout='flypy'):
        api['reset'](layout)
        r.RimeSetProperty(sid, b'nova_lm_history', b'-')
        api['typ'](raw)

    def focus(at):
        r.RimeSetProperty(sid, b'nova_qp_click', str(at).encode())
        r.RimeProcessKey(sid, 0xffd1, 0)
        state()

    def choose(from_raw, to_raw, mode):
        focus(to_raw)
        offsets = list(map(int, prop('nova_qp_map').split(',')))
        row = next(line.split('\t') for line in prop('nova_tree').splitlines()
                   if 'f' in line.split('\t')[0].split('a')[0])
        matches = [(i + 1, field.split('\x1f')) for i, field in enumerate(row[5:])
                   if field.split('\x1f')[:2] == [FOCUSED_WORD, 'e']]
        label, alt = next((i, a) for i, a in matches
                          if (offsets[int(a[3])], offsets[int(a[2])]) == (from_raw, to_raw))
        if mode == 'click': r.RimeSetProperty(sid, b'nova_pick', str(label).encode())
        if mode == 'arrow': assert label == 1, row
        key = ord(str(label)) if mode == 'number' else 0xffd1 if mode == 'click' else 0xff54
        assert commit(key) is None
        if mode == 'arrow':
            state()
            highlighted = next(line.split('\t') for line in prop('nova_tree').splitlines()
                               if 'f' in line.split('\t')[0] and 'h1' in line.split('\t')[0])
            assert highlighted[4].split('\x1f')[0] == highlighted[5].split('\x1f')[0] == FOCUSED_WORD
            assert highlighted[1:3] == [alt[3], alt[2]]
        return alt

    for layout in ('flypy', 'zrm', 'mspy', 'sogou'):
        for mode in ('number', 'click', 'arrow'):
            raw = FOCUSED_WORD.lower() + 'li' + FOCUSED_WORD.lower() + 'ma'
            fresh(raw, layout)
            choose(0, 3, mode)
            first_pin = prop('nova_pins').splitlines()[0]
            # Simulate a previously chosen final Chinese syllable, so both
            # sides of the next replacement have an explicit user selection.
            end = len(prop('nova_qp_map').split(',')) - 1
            tail_pin = f'{end-2}:{end}:ma:h:吗'
            r.RimeSetProperty(sid, b'nova_pins', (prop('nova_pins') + tail_pin + '\n').encode())
            choose(5, 8, mode)
            assert state()[0].count(FOCUSED_WORD) == 2 and state()[0].endswith('吗'), state()
            assert first_pin in prop('nova_pins').splitlines() and tail_pin in prop('nova_pins').splitlines()
            before = state()[0]
            r.RimeProcessKey(sid, 0xffffff, 0)
            assert state()[0] == before and prop('nova_qp_raw') == raw
            assert commit() == before

        fresh('ni' + FOCUSED_WORD.lower() + 'ma', layout)
        r.RimeSetProperty(sid, b'nova_pins', '2:6:fayV:h:发育\n'.encode())
        r.RimeSetProperty(sid, b'nova_pins_end', b'8')
        choose(2, 5, 'number')
        assert FOCUSED_WORD in state()[0], state()

    # Controlled segmentation exercises replacement starting inside a block
    # before the focus, and ending inside it, through the real key processor.
    for mode in ('number', 'click', 'arrow'):
        fresh('ni' + FOCUSED_WORD.lower() + 'dema')
        focus(5)
        tree = '0a0\t0\t4\tnifa\t拟发\x1f\n0foa0\t4\t8\tyVde\t言的\x1f\t' + FOCUSED_WORD + '\x1fe\x1f6\x1f2\n0a0\t8\t10\tma\t吗\x1f'
        r.RimeSetProperty(sid, b'nova_tree', tree.encode())
        r.RimeSetProperty(sid, b'nova_focus_alts', ('2:6:' + FOCUSED_WORD + '\n').encode())
        r.RimeSetProperty(sid, b'nova_cycle', b'')
        if mode == 'click': r.RimeSetProperty(sid, b'nova_pick', b'1')
        assert commit({'number': ord('1'), 'click': 0xffd1, 'arrow': 0xff54}[mode]) is None
        assert state()[0].startswith('拟' + FOCUSED_WORD), (mode, state(), prop('nova_pins'))
        assert '0:2:ni:s:拟' in prop('nova_pins')
    r.RimeClearComposition(sid)
    for key, value in private.items(): r.RimeSetProperty(sid, key.encode(), value.encode())
    print('PASS compound literals: repeated spans, pinned neighbors and cross-block prefix preservation', flush=True)
