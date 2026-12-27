"""Integration checks for upstream plugin layouts through the Windows filters."""


def verify(harness):
    globals().update(harness)

    def select(name, kind='shuangpin'):
        reset(name, kind)

    for name in ('zrm', 'flypy', 'mspy', 'sogou', 'abc', 'ziguang', 'pyjj'):
        select(name)
        pairs = {}
        for line in (data/'plugins'/name/'keys.tsv').read_text(encoding='utf-8').splitlines():
            if line and not line.startswith('#'):
                key, syllable = line.split()[:2]
                pairs[syllable] = key
        raw = pairs['ni'] + pairs['hao']
        typ(raw)
        text = commit()
        assert text == '你好', (name, raw, text)
        print('PASS plugin layout', name, flush=True)

    select('flypy')
    enable_plugins(shuangpin_partial=True)
    typ('iifjl')
    text = commit()
    assert text == '吃饭了', text
    print('PASS upstream trailing initial', flush=True)
    select('flypy')
    enable_plugins('last-word-alts')
    typ('nihk')
    assert len(prop('nova_tree').split('\t')) > 5, prop('nova_tree')
    commit()
    print('PASS last-word alternatives', flush=True)

    select('wubi86', 'table')
    typ('wqiv')
    text = commit()
    assert text == '你', text
    print('PASS Wubi table plugin with local filters', flush=True)
