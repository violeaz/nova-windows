"""Synthetic spelling-memory checks for the isolated Windows input harness."""

# The fixture deliberately shares a dictionary prefix with a learned compound.
DICTIONARY = [('lumen', 'lumen'), ('aqz', 'aqz'), ('7Q', '7Q'), ('Qv6', 'Qv6'), ('9Qv2', '9Qv2')]
WORDS = ['Lumen' + chr(81 + i) + chr(118 + i) for i in range(2)]
WORDS += ['lumenqz', 'LumenQv8']


def prepare(user):
    target = user / 'en_dicts/en_custom.dict.yaml'
    target.parent.mkdir(exist_ok=True)
    target.write_text('---\nname: en_custom\nversion: "1"\n...\n' +
                      ''.join(text + '\t' + code + '\n' for text, code in DICTIONARY), encoding='utf-8')


def verify(api, persisted=False):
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
        path = user / 'nova_acronyms.txt'
        return dict(line.split('\t') for line in path.read_text(encoding='utf-8').splitlines()) if path.exists() else {}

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
