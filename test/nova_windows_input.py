"""Windows package integration regressions using an isolated user profile.

Run: python test/nova_windows_input.py --package build/package-1.0.6.2
Then run the printed --persist command to verify learning across engine restarts.
No installed IME, registry preferences, or personal dictionaries are changed.
"""
from pathlib import Path
import argparse, atexit, os, sys, time, shutil, ctypes as c

sys.stdout.reconfigure(encoding='utf-8')
sys.stderr.reconfigure(encoding='utf-8')
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--package', type=Path, required=True)
parser.add_argument('--persist', type=Path)
parser.add_argument('--gpu', action='store_true', help='Use Vulkan for the input suite')
parser.add_argument('--model-review', action='store_true')
parser.add_argument('--model-smoothness', action='store_true')
parser.add_argument('--upstream-plugins', action='store_true')
parser.add_argument('--arrow-focus', action='store_true', help='Check focused navigation, paging and commits')
args = parser.parse_args()
stage = args.package.resolve()
root = Path(__file__).resolve().parents[1]
persist = args.persist is not None
user = args.persist.resolve() if persist else root/('build/input-regression-'+str(os.getpid())+'-'+str(time.time_ns()))
print('Isolated profile',user,flush=True)
if not persist:
    shutil.copytree(stage/'nova-data/build',user/'build')
    schema=user/'build/nova.schema.yaml'
    # Only this isolated fixture enables the history-reset hook; all production
    # model scores remain unchanged. Previous test commits must not bias cases.
    schema.write_text(schema.read_text(encoding='utf-8').replace('nova_lm:\n','nova_lm:\n  debug: true\n'),encoding='utf-8')
import nova_literal_words
import nova_learned_migration
if not persist:
    nova_literal_words.prepare(user)
    nova_learned_migration.prepare(user)
dll_search=os.add_dll_directory(str(stage))
dll=stage/'rime.dll'
data=stage/'nova-data'
if args.model_smoothness:
    # Inject the old rejected whole-sentence guess only into a disposable copy,
    # so the shipped model can actually score it instead of just omitting it.
    probe=user/'smoothness-data'
    shutil.copytree(data,probe)
    lua=probe/'lua/nova_windows.lua'
    needle='    for _,cand in ipairs(out) do yield(cand) end'
    replacement='''    if typed(ctx,name)=="hckeai" then
        local probe=tree_utils.parse_tree(ctx:get_property("nova_tree") or "")
        span_alts.push(probe[1],"毫克AI",0,#ctx.input,"e")
        set_tree(ctx,span_alts.serialize(probe))
    end
'''+needle
    source=lua.read_text(encoding='utf-8');assert source.count(needle)==1
    lua.write_text(source.replace(needle,replacement),encoding='utf-8')
    data=probe
r=c.CDLL(str(dll))
class Traits(c.Structure):
    _fields_=[("size",c.c_int),("shared",c.c_char_p),("user",c.c_char_p),("name",c.c_char_p),("code",c.c_char_p),("version",c.c_char_p),("app",c.c_char_p),("modules",c.c_void_p),("level",c.c_int),("logs",c.c_char_p),("prebuilt",c.c_char_p),("staging",c.c_char_p)]
class Commit(c.Structure):
    _fields_=[("size",c.c_int),("text",c.c_char_p)]
class Candidate(c.Structure):
    _fields_=[("text",c.c_char_p),("comment",c.c_char_p),("reserved",c.c_void_p)]
class Composition(c.Structure):
    _fields_=[(x,c.c_int) for x in ("length","cursor","start","end")]+[("preedit",c.c_char_p)]
class Menu(c.Structure):
    _fields_=[(x,c.c_int) for x in ("size","page","last","highlight","count")]+[("candidates",c.POINTER(Candidate)),("keys",c.c_char_p)]
class Context(c.Structure):
    _fields_=[("size", c.c_int),("composition",Composition),("menu",Menu),("preview",c.c_char_p),("labels",c.c_void_p)]
def init(obj):
    obj.size=c.sizeof(obj)-4
    return obj
t=init(Traits())
t.shared=str(data).encode(); t.user=str(user).encode(); t.app=b"rime.nova-test"; t.logs=b""; t.level=2
r.RimeSetup(c.byref(t)); r.RimeInitialize(c.byref(t))
atexit.register(r.RimeFinalize)
r.RimeCreateSession.restype=c.c_size_t
sid=c.c_size_t(r.RimeCreateSession())
atexit.register(r.RimeDestroySession, sid)
assert r.RimeSelectSchema(sid,b"nova")
def prop(key):
    b=c.create_string_buffer(16384); r.RimeGetProperty(sid,key.encode(),b,len(b)); return b.value.decode()
def state():
    o=init(Context())
    if not r.RimeGetContext(sid,c.byref(o)): return []
    texts=[o.menu.candidates[i].text.decode() for i in range(o.menu.count)]
    r.RimeFreeContext(c.byref(o)); return texts
def typ(s):
    for x in s:
        r.RimeProcessKey(sid,ord(x),0)
        state()
def commit(key=32):
    r.RimeProcessKey(sid,key,0)
    o=init(Commit())
    if not r.RimeGetCommit(sid,c.byref(o)): return None
    text=o.text.decode(); r.RimeFreeCommit(c.byref(o)); return text
def enable_plugins(*hooks, shuangpin_partial=False, shuangpin_neighbor=False, shuangpin_transpose=False, single=True):
    def dirs(ids):
        return '\n'.join((data/'plugins'/name).as_posix()+'/' for name in ids).encode()
    keymaps = ['sp-single-letter'] if single else []
    hooks = list(hooks)
    if shuangpin_partial:
        keymaps.append('sp-mixed')
    if shuangpin_neighbor or shuangpin_transpose:
        hooks.append('sp-context-typos')
        path = user/'plugin_settings/sp-context-typos.tsv'
        path.parent.mkdir(exist_ok=True)
        path.write_text(f'neighbor\t{int(shuangpin_neighbor)}\ntranspose\t{int(shuangpin_transpose)}\n',encoding='utf-8')
    r.RimeSetProperty(sid,b'nova_user_lua_dir',(user.as_posix()+'/').encode())
    r.RimeSetProperty(sid,b'nova_keymap_dirs',dirs(keymaps))
    r.RimeSetProperty(sid,b'nova_hooks',dirs(hooks))
    stamp = (tuple(keymaps),tuple(hooks),shuangpin_neighbor,shuangpin_transpose)
    if getattr(enable_plugins, 'stamp', None) != stamp:
        r.RimeSetProperty(sid,b'nova_plugins_gen',str(time.monotonic_ns()).encode())
        enable_plugins.stamp = stamp

def reset(name,kind=''):
    r.RimeClearComposition(sid)
    for layout in ("zrm","flypy","mspy","sogou","quanpin"):
        r.RimeSetOption(sid,layout.encode(),layout==name and layout in ('zrm','quanpin'))
    r.RimeSetProperty(sid,b'nova_layout',name.encode())
    r.RimeSetProperty(sid,b'nova_layout_type',kind.encode())
    r.RimeSetProperty(sid,b'nova_layout_dir',((data/'plugins'/name).as_posix()+'/').encode() if name!='quanpin' else b'')
    r.RimeSetOption(sid,b"english",1)
    enable_plugins()

time.sleep(.3)
if args.upstream_plugins:
    import nova_upstream_plugins
    nova_upstream_plugins.verify(globals())
    sys.exit()
if args.model_review or args.model_smoothness or args.gpu or args.arrow_focus:
    class ModelApi(c.Structure):
        _fields_=[('size',c.c_int),('reload',c.CFUNCTYPE(None,c.c_bool)),('status',c.CFUNCTYPE(c.c_int))]
    class Module(c.Structure):
        _fields_=[('size',c.c_int),('name',c.c_char_p),('init',c.c_void_p),('finalize',c.c_void_p),('api',c.CFUNCTYPE(c.POINTER(ModelApi)))]
    r.RimeFindModule.argtypes=[c.c_char_p];r.RimeFindModule.restype=c.POINTER(Module)
    api=r.RimeFindModule(b'nova_lm').contents.api().contents
    if args.gpu:
        api.reload(True)
        for _ in range(1000):
            if api.status() in (2,3,4): break
            time.sleep(.02)
        assert api.status() == 3, api.status()
if args.arrow_focus:
    for _ in range(1000):
        if api.status() in (2,3,4): break
        time.sleep(.02)
    assert api.status() in (2,3,4), api.status()
    import nova_arrow_focus
    nova_arrow_focus.verify(globals())
    sys.exit()
if args.model_review or args.model_smoothness:
    if args.model_smoothness:
        for _ in range(1000):
            if api.status() in (2,3,4): break
            time.sleep(.02)
        assert api.status() in (2,3,4),api.status()
        for history in ['-','这只小猫','这张照片']:
            reset('flypy');r.RimeSetProperty(sid,b'nova_lm_history',history.encode())
            typ('hckeai')
            diagnostic=prop('nova_windows_review')
            assert state()[0]=='好可爱',state()
            rows=[line.split('\t') for line in diagnostic.splitlines()]
            bad=next(row for row in rows if row[0]=='毫克AI')
            assert float(bad[2])>-999 and bad[3]=='0',bad
            assert '毫克AI' not in state() and '毫克AI' not in prop('nova_tree')
            print('MODEL relative to 好可爱; context=',history,'\n'+diagnostic,flush=True)
        sys.exit()
    for gpu in [False,True,False]:
        api.reload(gpu)
        for _ in range(500):
            actual=api.status()
            if actual not in (0,1): break
            time.sleep(.02)
        assert actual in ((3,4) if gpu else (2,)),actual
        for raw,wanted in [('velivemedo',False),('nich',True)]:
            reset('flypy');r.RimeSetProperty(sid,b'nova_lm_history',b'-')
            enable_plugins(shuangpin_neighbor=True,shuangpin_transpose=True)
            typ(raw)
            assert ('你好\x1fs\x1f' in prop('nova_tree'))==wanted,(gpu,raw,prop('nova_tree'))
            if not wanted: assert '\x1fn\x1f' not in prop('nova_tree')
            r.RimeProcessKey(sid,0xffffff,0);state()
        print('PASS model review reload',gpu,'actual status',actual,flush=True)
    sys.exit()
nova_learned_migration.verify(globals(), persist)
nova_literal_words.verify(globals(), persist)
import nova_mixed_memory
nova_mixed_memory.verify(globals(), persist)
if persist:
    reset('flypy');typ('sb');assert 'SB' in state()
    print('PASS persisted acronym');sys.exit()

for layout in ['zrm','flypy','mspy','sogou','quanpin']:
    for raw in ['a','d','ai','gpu','fcitx','youtube','twitter','codex','rewards','docker','hma','nigpuhk']:
        reset(layout);typ(raw)
        print(layout,raw,prop("nova_tree_input"),state()[:2],repr(prop('nova_qp_raw')),flush=True)
        if raw in ['youtube','twitter','codex','rewards','docker','fcitx']:
            expected={'youtube':'YouTube','twitter':'Twitter','codex':'Codex','docker':'Docker'}.get(raw,raw)
            assert state()[0]==expected,(layout,raw,state())
        if layout!='quanpin' and raw=='gpu': assert state()[0]=='GPU',(layout,state())
        if layout!='quanpin' and raw in ('a','d'): assert state()[0]=={'a':'啊','d':'的'}[raw]
        if layout!='quanpin' and raw=='ai': assert 'AI' in state()
reset('flypy');typ('hma'); assert prop("nova_tree_input")=='hVma'
assert len(state()) and not any('hma'==x for x in state())
assert prop('nova_qp_raw')=='hma'
r.RimeProcessKey(sid,0xff08,0);state();assert prop('nova_qp_raw')=='hm'
typ('a');assert prop('nova_tree_input')=='hVma'
r.RimeSetProperty(sid,b'nova_qp_click',b'1');r.RimeProcessKey(sid,0xffd1,0);typ('a')
assert prop('nova_qp_raw')=='hama'
reset('flypy');typ('hma');assert commit(0xff0d)=='hma'
for raw,expected in [
    ('bahuggingfaceuhdemoxkfawo','把Hugging Face上的模型发我'),
    ('googleyypbyb','Google云拼音'),
]:
    reset('flypy');typ(raw)
    assert state()[0]==expected,(raw,state())
for i in range(3):
    reset('flypy');typ('SB');print('uppercase',i,state(),flush=True)
    assert commit()=='SB'
    if i<2:
        reset('flypy');typ('sb');assert 'SB' not in state()
reset('flypy');typ('sb');print('learned',state(),repr(prop('nova_tree')),flush=True)
assert 'SB' in state()
assert nova_literal_words.spelling_counts(globals()).get('SB') == '3'

# Mouse actions have integer labels beyond the physical number keys.
reset('quanpin');typ('rengongzhineng')
code=prop('nova_tree_input');sep='\x1f'
fields=['0oa0','0',str(len(code)),code,'人工智能'+sep]
fields += [sep.join(['人工智能','',str(len(code)),'0'])]*11
fields += [sep.join(['人工职能','q',str(len(code)),'0'])]
r.RimeSetProperty(sid,b'nova_tree','\t'.join(fields).encode())
r.RimeSetProperty(sid,b'nova_pick',b'12')
assert commit(0xffd1)=='人工职能'

def alternatives():
    choices=[]
    rows=[line.split('\t') for line in prop('nova_tree').splitlines()]
    focused=[f for f in rows if 'f' in f[0].split('a')[0]]
    for fields in focused or rows:
        if focused or 'o' in fields[0].split('a')[0]:
            choices.extend(x.split('\x1f') for x in fields[5:])
    return choices

def fresh(raw, **options):
    reset('flypy');r.RimeSetProperty(sid,b'nova_lm_history',b'-')
    r.RimeSetOption(sid,b'english',options.pop('english',True))
    if options: enable_plugins(**options)
    typ(raw)

# Ambiguous mixed input must not retranslate an unrelated Chinese prefix.
for waiting,manual in [('', ''), ('1', ''), ('', '1'), ('1', '1')]:
    r.RimeSetProperty(sid,b'nova_suggestions_waiting',waiting.encode())
    r.RimeSetProperty(sid,b'nova_suggestions_manual',manual.encode())
    fresh('hckeai');assert state()[0]=='好可爱',state()
    assert '毫克AI' not in state() and '毫克AI' not in prop('nova_tree')
    assert not any(a[1]=='e' for a in alternatives()),(waiting,manual,alternatives())
    # Manual lookup bypasses the idle gate, at only the requested word/span.
    r.RimeSetProperty(sid,b'nova_cursor',b'6');r.RimeProcessKey(sid,0xffd1,0);state()
    choices=alternatives();literal=next(a for a in choices if a[:2]==['AI','e'])
    assert literal[2:4]==['6','4'],literal
r.RimeSetProperty(sid,b'nova_suggestions_waiting',b'1')
r.RimeSetProperty(sid,b'nova_suggestions_manual',b'1')
fresh('hckeai');r.RimeSetProperty(sid,b'nova_cursor',b'6');r.RimeProcessKey(sid,0xffd1,0);state()
label=next(i+1 for i,a in enumerate(alternatives()) if a[:2]==['AI','e'])
selected=commit(ord(str(label)))
assert (selected or state()[0])=='好可AI',(selected,state())
if selected is None:
    typ('ma');assert state()[0].startswith('好可AI'),state()

for raw,literal in [('ai','AI'),('ui','UI')]:
    for waiting,manual in [('1',''),('','1')]:
        r.RimeSetProperty(sid,b'nova_suggestions_waiting',waiting.encode())
        r.RimeSetProperty(sid,b'nova_suggestions_manual',manual.encode())
        fresh(raw);assert literal not in state() and not any(a[0]==literal for a in alternatives())
        r.RimeSetProperty(sid,b'nova_cursor',b'2');r.RimeProcessKey(sid,0xffd1,0);state()
        assert any(a[:2]==[literal,'e'] for a in alternatives())
r.RimeSetProperty(sid,b'nova_suggestions_waiting',b'')
r.RimeSetProperty(sid,b'nova_suggestions_manual',b'')
print('PASS mixed acronym span/context, shared idle gate and manual-only lookup',flush=True)

# Four-letter dictionary words with an invalid double-pinyin pair must not
# disappear inside Chinese input; valid Chinese make/time remain unchanged.
for enabled in [0,1]:
    for word in ['fork','merge']:
        raw='ni'+word+'wode'
        fresh(raw,shuangpin_partial=enabled,shuangpin_neighbor=enabled,shuangpin_transpose=enabled)
        first=state()[0];assert word in first,state()
        typ('ma');assert word in state()[0],state()
        for _ in range(2): r.RimeProcessKey(sid,0xff08,0);state()
        assert state()[0]==first
        assert commit()==first
for raw,first in [('make','马克'),('time','提么')]:
    fresh(raw);assert state()[0]==first,(raw,state())
fresh('apisvrbfldjquivemegv');assert state()[0].startswith('API虽然'),state()
print('PASS embedded fork, continued typing/backspace/Space and ambiguous short words',flush=True)

# English runs retain native Chinese word boundaries, actual internal spans,
# and a raw-code mapping even when the English last letter could take the next
# Chinese initial (fork + yi) or has odd length (merge).
def tree_rows():
    return [line.split('\t') for line in prop('nova_tree').splitlines()]
def check_mixed(raw, expected, english):
    assert state()[0]==expected,(raw,state())
    rows=tree_rows();mapping=list(map(int,prop('nova_qp_map').split(',')))
    assert ''.join(row[4].split('\x1f')[0] for row in rows)==expected,rows
    assert len(rows)>=4,rows
    stop=0
    for row in rows:
        start,end=int(row[1]),int(row[2])
        assert start==stop and start<end,rows
        assert end-start==len(row[3]),row
        stop=end
    assert stop==len(mapping)-1 and mapping[-1]==len(raw),(rows,mapping)
    word=next(row for row in rows if row[4].split('\x1f')[0]==english)
    assert raw[mapping[int(word[1])]:mapping[int(word[2])]]==english,(word,mapping)
    return rows
for raw,expected,word in [
    ('ngrhwoforkyigezijiysma','能让我fork一个自己用吗','fork'),
    ('niveddmadzmwmerge','你这代码都没merge','merge'),
]:
    for enabled in [0,1]:
        fresh(raw,shuangpin_partial=enabled,shuangpin_neighbor=enabled,shuangpin_transpose=enabled)
        check_mixed(raw,expected,word)
        for _ in range(3):
            r.RimeProcessKey(sid,0xffffff,0);state();check_mixed(raw,expected,word)
        assert commit()==expected
    fresh(raw);assert commit(0xff0d)==raw
# Choosing a Chinese word on either side of English keeps the English block.
# 1.0.6 advances after selecting a whole block. Click back to edit at the old boundary.
for click in [False,True]:
    raw='ngrhwoforkyigezijiysma';fresh(raw)
    r.RimeSetProperty(sid,b'nova_cursor',b'20');r.RimeProcessKey(sid,0xffd1,0);state()
    chosen='子集' if click else '字迹'
    choice=next(i+1 for i,a in enumerate(alternatives()) if a[0]==chosen)
    if click:
        r.RimeSetProperty(sid,b'nova_pick',str(choice).encode());assert commit(0xffd1) is None
    else: assert commit(ord(str(choice))) is None
    assert state()[0]=='能让我fork一个'+chosen+'用吗',state()
    assert prop('nova_cursor')=='24' and prop('nova_qp_caret')=='22:24'
    r.RimeSetProperty(sid,b'nova_qp_click',b'18');r.RimeProcessKey(sid,0xffd1,0);state()
    typ('ma');assert prop('nova_qp_raw')=='ngrhwoforkyigezijimaysma'
    for _ in range(2):r.RimeProcessKey(sid,0xff08,0);state()
    check_mixed(raw,'能让我fork一个'+chosen+'用吗','fork')
    assert commit()=='能让我fork一个'+chosen+'用吗'
fresh('niwodeforkyigeziji');original=state()[0]
r.RimeSetProperty(sid,b'nova_qp_click',b'11');r.RimeProcessKey(sid,0xffd1,0);state()
r.RimeProcessKey(sid,0xff08,0);state();assert prop('nova_qp_raw')=='niwodeforkigeziji'
typ('y');check_mixed('niwodeforkyigeziji',original,'fork')
# Literal keypad numbers remain editable; top-row digits still select words.
for layout in ['zrm','flypy','mspy','sogou','quanpin']:
    for english_enabled in [0,1]:
        reset(layout);r.RimeSetOption(sid,b'english',english_enabled);typ('ni')
        for digit in range(10):assert commit(0xffb0+digit) is None
        assert prop('nova_qp_raw')=='ni0123456789'
        assert state()[0]=='你0123456789',state()
        r.RimeProcessKey(sid,0xff08,0);state()
        assert prop('nova_qp_raw')=='ni012345678'
        typ('ma');assert state()[0]=='你012345678吗',state()
        r.RimeSetProperty(sid,b'nova_qp_click',b'3');r.RimeProcessKey(sid,0xffd1,0);state()
        assert commit(0xffb5) is None
        assert prop('nova_qp_raw')=='ni0512345678ma'
        assert commit(0xff0d)=='ni0512345678ma'
        reset(layout);typ('ni');assert commit(0xffb7) is None
        typ('ma');assert commit()=='你7吗'
print('PASS keypad editable digits: all layouts, English on/off, middle insertion, backspace, Enter and Space',flush=True)
for raw,word in [('um','什么'),('zm','怎么'),('kp','可怕'),('ywt','有问题')]:
    fresh(raw);before=state()[:1]
    reset('flypy');enable_plugins('sp-jianpin',shuangpin_partial=True);typ(raw)
    assert word in state(),(raw,state())
    assert word==state()[0] or word in [x[0] for x in alternatives()],(raw,prop('nova_tree'))
    assert prop('nova_qp_raw')==raw
    print('abbreviation',raw,before,'->',state()[:5],flush=True)
reset('flypy');enable_plugins('sp-jianpin',shuangpin_partial=True);typ('ywt')
label=next(i+1 for i,alt in enumerate(alternatives()) if alt[0]=='有问题')
assert commit(ord(str(label)))=='有问题'
for name in ['mspy','sogou']:
    reset(name);enable_plugins(shuangpin_partial=True);typ('m;')
    assert prop('nova_qp_raw')=='m;' and prop('nova_tree_input')=='my',(name,prop('nova_tree_input'))

# Lowercase ui supplies a literal alternative at its own span. Uppercase
# letters retain their original auxiliary-code role, including Shift keysyms.
fresh('ui');assert state()[0]=='是' and 'UI' in state()
label=next(i+1 for i,a in enumerate(alternatives()) if a[:2]==['UI','e'])
assert commit(ord(str(label)))=='UI'
fresh('niuiyzwfti');original=state()[0]
fresh('niuiyzwfti')
assert not any('UI' in a[0] for a in alternatives())
r.RimeSetProperty(sid,b'nova_cursor',b'4');r.RimeProcessKey(sid,0xffd1,0);state()
label=next(i+1 for i,a in enumerate(alternatives()) if 'UI' in a[0])
assert commit(ord(str(label))) is None
assert state()[0]=='你UI有问题',state()
for _ in range(3):
    r.RimeProcessKey(sid,0xffffff,0);assert state()[0]=='你UI有问题'
assert '\x1fq\x1f' not in prop('nova_tree')
typ('ma');assert state()[0].startswith('你UI')
r.RimeProcessKey(sid,0xff08,0);state();r.RimeProcessKey(sid,0xff08,0);state()
assert state()[0]=='你UI有问题'
# Mouse selection can target the later ui without rewriting the earlier one.
fresh('niuiuiyzwfti')
r.RimeSetProperty(sid,b'nova_cursor',b'6');r.RimeProcessKey(sid,0xffd1,0);state()
choices=alternatives();label=next(i+1 for i,a in enumerate(choices) if 'UI' in a[0] and int(a[2])==6)
r.RimeSetProperty(sid,b'nova_pick',str(label).encode());assert commit(0xffd1) is None
assert state()[0].count('UI')==1 and state()[0].endswith('UI有问题'),state()
fresh('niuiyzwfti',english=0);assert not any('UI' in a[0] for a in alternatives())
fresh('')
for ch in 'niUIyzwfti':
    r.RimeProcessKey(sid,ord(ch),1 if ch.isupper() else 0);state()
assert 'UI' not in state()[0] and prop('nova_tree').startswith('1'),prop('nova_tree')
reset('flypy');typ('UI');assert commit()=='UI'
fresh('niuiyzwfti');assert commit()==original

started=time.perf_counter()
for raw,option,marker in [('nihv','shuangpin_neighbor','n'),('nich','shuangpin_transpose','s'),('nhic','shuangpin_transpose','s')]:
    fresh(raw);original=state()[0]
    assert not any(len(a)>1 and a[1] in ('n','s') for a in alternatives())
    fresh(raw,**{option:1})
    assert state()[0]==original and prop('nova_qp_raw')==raw
    choices=alternatives()
    assert any(a[:2]==['你好',marker] for a in choices),(raw,choices)
    assert next(a[4] for a in choices if a[:2]==['你好',marker])=='nihk'
    assert all(a[1] not in ({'n','s'}-{marker}) for a in choices)
    for _ in range(3): r.RimeProcessKey(sid,0xffffff,0);state()
    assert commit()==original  # corrections never silently replace Space
    fresh(raw,**{option:1})
    label=next(i+1 for i,a in enumerate(alternatives()) if a[:2]==['你好',marker])
    if raw=='nhic':
        r.RimeSetProperty(sid,b'nova_pick',str(label).encode());assert commit(0xffd1)=='你好'
    else: assert commit(ord(str(label)))=='你好'
    assert any(code.startswith('~nova.learned/nihk/') and text=='你好' for code,text,_ in nova_literal_words.user_entries(globals()))
    fresh(raw);assert '你好' not in state(),(raw,state())
print('PASS independent neighbor/transposition, numeric/click acceptance, corrected-code learning; elapsed',round(time.perf_counter()-started,3),flush=True)
# The reported sentences must not be flooded by whole-sentence guesses or
# contextually poor substitutions. Do not assert an exact local first sentence:
# its ordinary dictionary/context ranking remains unchanged.
for raw in ['wogjjtlojihddwycgd','velivemedo','apisvrbfldjquivemegv','bfldjquivemeg','bungvijpys']:
    fresh(raw,shuangpin_partial=1);original=state()[0]
    fresh(raw,shuangpin_partial=1,shuangpin_neighbor=1,shuangpin_transpose=1)
    assert state()[0]==original,(raw,original,state())
    choices=alternatives()
    assert not any(a[0] in ('不囊','不嫩','不崩') or '就UI' in a[0] for a in choices),(raw,choices)
    assert not any(a[1] in ('n','s','j','e') and len(a[0])>4 for a in choices),(raw,choices)
    if raw in ('velivemedo','bungvijpys','apisvrbfldjquivemegv'):
        assert not any(a[1] in ('n','s','e') for a in choices),(raw,choices)
    for _ in range(3):
        r.RimeProcessKey(sid,0xffffff,0);state()
        assert not any(a[1] in ('n','s','j','e') and len(a[0])>4 for a in alternatives())
    print('context review',raw,original,choices,flush=True)
# A cross-syllable transposition in a sentence changes the local word and code;
# it does not commit the sentence or replace the prefix, and can be edited.
fresh('wouonhic',shuangpin_transpose=1)
label=next(i+1 for i,a in enumerate(alternatives()) if a[0]=='你好' and a[1]=='s')
alt=alternatives()[label-1];assert alt[2:5]==['8','4','wouonihk'],alt
assert commit(ord(str(label))) is None
assert state()[0]=='我说你好',state()
typ('ma');assert state()[0].startswith('我说你好'),state()
assert commit().startswith('我说你好')
print('PASS word-span corrections, screenshot regressions, context rejection and continued typing',flush=True)
for raw,expected in [('youtube','YouTube'),('fcitx','fcitx'),('a','啊'),('d','的')]:
    fresh(raw,shuangpin_partial=1,shuangpin_neighbor=1,shuangpin_transpose=1)
    assert state()[0]==expected,(raw,state())

print(f'Restart check: python test/nova_windows_input.py --package "{stage}" --persist "{user}"')
