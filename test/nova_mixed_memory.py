"""Confirmed selection and restart checks using synthetic dictionary spellings."""
from nova_literal_words import MEMORY_WORD as WORD, user_entries, spelling_counts


def verify(api, persisted=False):
    r, sid, prop, state, commit, user = (api[k] for k in ('r', 'sid', 'prop', 'state', 'commit', 'user'))
    raw = WORD.lower() + 'li' + WORD.lower() + 'ma'
    def records():
        result = []
        for code, text, count in user_entries(api):
            if not code.startswith('~nova.mixed/'): continue
            _, layout, keys, spans = code.rstrip().split('/')
            row, start = [layout, keys, str(min(3, int(count)))], 0
            for span in spans.split(','):
                stop, length, chosen = map(int, span.split('.'))
                row.append(f'{stop}:{chosen}:' + text[start:start+length])
                start += length
            result.append(row)
        return result

    def entry():
        return next((row for row in records() if row[:2] == ['flypy', raw]), None)

    def counts():
        return spelling_counts(api)

    def fresh(value=raw, layout='flypy'):
        api['reset'](layout)
        r.RimeSetProperty(sid, b'nova_lm_history', b'-')
        api['typ'](value)

    def focus(at):
        r.RimeSetProperty(sid, b'nova_qp_click', str(at).encode())
        r.RimeProcessKey(sid, 0xffd1, 0)
        state()

    def choose_word(a, b):
        focus(b)
        offsets = list(map(int, prop('nova_qp_map').split(',')))
        row = next(line.split('\t') for line in prop('nova_tree').splitlines()
                   if 'f' in line.split('\t')[0].split('a')[0])
        choices = [(i + 1, value.split('\x1f')) for i, value in enumerate(row[5:])]
        label, _ = next((i, v) for i, v in choices if v[:2] == [WORD, 'e']
                        and (offsets[int(v[3])], offsets[int(v[2])]) == (a, b))
        r.RimeSetProperty(sid, b'nova_pick', str(label).encode())
        assert commit(0xffd1) is None

    # Legacy spellings and mixed preferences are imported into the same Rime
    # user dictionary, once. Original files stay unchanged as rollback copies.
    assert counts().get('ArchiveQv') == '3' and counts().get('StoredQv') == '2', counts()
    assert (user / 'nova_acronyms.txt').read_text(encoding='utf-8') == 'ArchiveQv\t3\nStoredQv\t2\n'
    assert (user / 'nova_mixed_words.txt').read_text(encoding='utf-8') == 'flypy\tqvni\t3\t2:1:Qv\t4:0:你\n'
    fresh('archiveqv'); assert state()[0] == 'ArchiveQv', state()
    fresh('qvni'); assert state()[0] == 'Qv你', state()

    if not persisted:
        for action in ('cancel', 'literal', 'private'):
            fresh()
            if action == 'private':
                for key in (b'nova_input_private', b'nova_cloud_private'):
                    r.RimeSetProperty(sid, key, b'1')
            choose_word(0, 3); choose_word(5, 8)
            if action == 'cancel': r.RimeClearComposition(sid)
            else: assert commit(0xff0d if action == 'literal' else 32)
            assert entry() is None and WORD not in counts(), (action, records(), counts())
            for key in (b'nova_input_private', b'nova_cloud_private'):
                r.RimeSetProperty(sid, key, b'')

        fresh()
        choose_word(0, 3); choose_word(5, 8)
        expected = state()[0]
        assert commit() == expected
        assert counts().get(WORD) == '3', counts()
        row = entry()
        assert row and row[2] == '1', row
        fresh()
        assert state()[0] == expected, state()
    else:
        row = entry()
        assert row and row[2] == '1' and counts().get(WORD) == '3', (row, counts())
        expected = ''.join(field.split(':', 2)[2] for field in row[3:])
        fresh()

    assert state()[0] == expected, (state(), expected)
    assert len(prop('nova_tree').splitlines()) > 1
    assert sum('w' in line.split('a')[0] for line in prop('nova_tree').splitlines()) >= 2
    for _ in range(2):
        r.RimeProcessKey(sid, 0xffffff, 0)
        assert state()[0] == expected
    assert commit() == expected
    # Ordinary Chinese decoding, different input, and explicit corrections
    # continue to use the native path rather than a substring phrase override.
    fresh('ni' + WORD.lower() + 'ma')
    assert WORD in state()[0] and state()[0] != expected
    fresh('nidehaopg')
    assert WORD not in state()[0]
    fresh(raw)
    focus(3)
    row = next(line.split('\t') for line in prop('nova_tree').splitlines()
               if 'f' in line.split('\t')[0].split('a')[0])
    label, replacement = next((i + 1, value.split('\x1f')[0]) for i, value in enumerate(row[5:])
                              if len(value.split('\x1f')[0]) == 2
                              and all('\u3400' <= ch <= '\u9fff' for ch in value.split('\x1f')[0]))
    r.RimeSetProperty(sid, b'nova_pick', str(label).encode())
    assert commit(0xffd1) is None
    assert state()[0].startswith(replacement), state()
    r.RimeClearComposition(sid)

    if persisted:
        fresh()
        focus(3)
        assert commit(0xffff) is None  # Plain Delete edits; no preference deletion.
        assert entry() is not None
        fresh()
        focus(3)
        r.RimeProcessKey(sid, 0xffff, 1)  # Shift+Delete removes the personal choice.
        state()
        assert entry() is None and WORD not in counts(), (records(), counts())
        fresh('archiveqv'); focus(len('archiveqv'))
        r.RimeProcessKey(sid, 0xffff, 1); state()
        assert 'ArchiveQv' not in counts()
        assert r.RimeSelectSchema(sid, b'nova')
        assert 'ArchiveQv' not in counts() and counts().get('StoredQv') == '2', counts()
        assert (user / 'nova_acronyms.txt').read_text(encoding='utf-8') == 'ArchiveQv\t3\nStoredQv\t2\n'
    r.RimeClearComposition(sid)
    print('PASS mixed memory: one confirmed selection, literal Enter threshold, case, layout, cancellation, privacy, correction and restart=' + str(persisted), flush=True)
