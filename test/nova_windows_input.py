"""Windows package integration regressions using an isolated user profile.

Run: python test/nova_windows_input.py --package build/package-1.0.5.4-custom-cloudpinyin-0.1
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
parser.add_argument('--model-review', action='store_true')
parser.add_argument('--model-smoothness', action='store_true')
args = parser.parse_args()
stage = args.package.resolve()
root = Path(__file__).resolve().parents[1]
persist = args.persist is not None
user = args.persist.resolve() if persist else root/('build/input-regression-'+str(os.getpid())+'-'+str(time.time_ns()))
if not persist:
    shutil.copytree(stage/'nova-data/build',user/'build')
    schema=user/'build/nova.schema.yaml'
    # Only this isolated fixture enables the history-reset hook; all production
    # model scores remain unchanged. Previous test commits must not bias cases.
    schema.write_text(schema.read_text(encoding='utf-8').replace('nova_lm:\n','nova_lm:\n  debug: true\n'),encoding='utf-8')
import nova_literal_words
if not persist: nova_literal_words.prepare(user)
dll_search=os.add_dll_directory(str(stage))
dll=stage/'rime.dll'
data=stage/'nova-data'
if args.model_smoothness:
    # Inject the old rejected whole-sentence guess only into a disposable copy,
    # so the shipped model can actually score it instead of just omitting it.
    probe=user/'smoothness-data'
    shutil.copytree(data,probe)
    lua=probe/'lua/nova_windows.lua'
    needle='    local current=ctx:get_property("nova_tree") or ""\n    local cloud_tree='
    replacement='''    if typed(ctx,name)=="hckeai" then
        local probe=cloud.parse_tree(ctx:get_property("nova_tree") or "")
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
assert not r.RimeGetOption(sid,b"cloud_pinyin"), "Cloud must default off"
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
def reset(name):
    r.RimeClearComposition(sid)
    for layout in ("zrm","flypy","mspy","sogou","quanpin"):
        r.RimeSetOption(sid,layout.encode(),layout==name)
    r.RimeSetOption(sid,b"english",1)
    r.RimeSetOption(sid,b"cloud_pinyin",0)
    for option in ('shuangpin_partial','shuangpin_neighbor','shuangpin_transpose'):
        r.RimeSetOption(sid,option.encode(),0)

time.sleep(.3)
if args.model_review or args.model_smoothness:
    class ModelApi(c.Structure):
        _fields_=[('size',c.c_int),('reload',c.CFUNCTYPE(None,c.c_bool)),('status',c.CFUNCTYPE(c.c_int))]
    class Module(c.Structure):
        _fields_=[('size',c.c_int),('name',c.c_char_p),('init',c.c_void_p),('finalize',c.c_void_p),('api',c.CFUNCTYPE(c.POINTER(ModelApi)))]
    r.RimeFindModule.argtypes=[c.c_char_p];r.RimeFindModule.restype=c.POINTER(Module)
    api=r.RimeFindModule(b'nova_lm').contents.api().contents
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
            r.RimeSetOption(sid,b'shuangpin_neighbor',1);r.RimeSetOption(sid,b'shuangpin_transpose',1)
            typ(raw)
            assert ('你好\x1fs\x1f' in prop('nova_tree'))==wanted,(gpu,raw,prop('nova_tree'))
            if not wanted: assert '\x1fn\x1f' not in prop('nova_tree')
            r.RimeProcessKey(sid,0xffffff,0);state()
        print('PASS model review reload',gpu,'actual status',actual,flush=True)
    sys.exit()
nova_literal_words.verify(globals(), persist)
if persist:
    reset('flypy');typ('sb');assert 'SB' in state()
    reset('quanpin');typ('heyiwei');assert state()[0]=='何意味'
    reset('quanpin');r.RimeSetProperty(sid,b'nova_lm_history',b'-');typ('zhejuhuashiheyiwei');print('restart context',state(),prop('nova_tree'),flush=True)
    assert state()[0]=='这句话是何意味'
    if 'warudo\t3' in (user/'nova_acronyms.txt').read_text(encoding='utf-8'):
        reset('flypy');typ('yzwftinijqzdwarudolimmxqaa');assert 'warudo' in state()[0],state()
    print('PASS persisted acronym, cloud Latin word and learned phrase');sys.exit()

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
# A cloud result received after focusing a word stays visible across refreshes.
reset('flypy');r.RimeSetOption(sid,b'cloud_pinyin',1);typ('xtbk')
original=state()[0];correction='雪饼' if original!='雪饼' else '雪冰'
query=prop('nova_cloud_query');assert query
r.RimeSetProperty(sid,b'nova_cursor',b'4');r.RimeProcessKey(sid,0xffd1,0);state()
assert prop('nova_cloud_query')==query
span=query.split('|',1)[1].split(';')[0].rsplit(':',1)[0]
r.RimeSetProperty(sid,b'nova_cloud_result',(query+'|'+span+':'+correction+'\n').encode())
for _ in range(6):
    r.RimeProcessKey(sid,0xffffff,0);state()
    assert '\x1fq\x1f' in prop('nova_tree') and 'f' in prop('nova_tree').split('\t')[0],(original,correction,query,prop('nova_cloud_query'),prop('nova_tree'))
assert commit(ord('1'))==correction
for i in range(3):
    reset('flypy');typ('SB');print('uppercase',i,state(),flush=True)
    assert commit()=='SB'
    if i<2:
        reset('flypy');typ('sb');assert 'SB' not in state()
reset('flypy');typ('sb');print('learned',state(),repr(prop('nova_tree')),flush=True)
assert 'SB' in state()
assert 'SB\t3' in (user/'nova_acronyms.txt').read_text()

# The user's Xiaohé example should query the full reading regardless of the
# local confidence flags, even if its locally decoded characters are wrong.
reset('flypy');r.RimeSetOption(sid,b'cloud_pinyin',1);typ('ykvirflk')
query=prop('nova_cloud_query');assert query.split(';')[0].endswith(":ying'zhi'ren'ling"),query
original=state()[0];span=query.split('|',1)[1].split(';')[0].rsplit(':',1)[0]
r.RimeSetProperty(sid,b'nova_cloud_result',(query+'|'+span+':影之刃零\n').encode())
r.RimeProcessKey(sid,0xffffff,0);assert state()[0]==original
if original!='影之刃零': assert '\x1fq\x1f' in prop('nova_tree')

def offer():
    reset('quanpin');r.RimeSetProperty(sid,b'nova_cloud_result',b'');r.RimeSetOption(sid,b'cloud_pinyin',1)
    typ('heyiwei');original=state()[0];query=prop('nova_cloud_query')
    print('cloud query',query,original,flush=True)
    assert query
    span=query.split('|',1)[1].split(';')[0].rsplit(':',1)[0]
    r.RimeSetProperty(sid,b'nova_cloud_result',(query+'|'+span+':何意味\n').encode())
    r.RimeProcessKey(sid,0xffffff,0);state()
    assert state()[0]==original,(original,state())
    assert '\x1fq\x1f' in prop('nova_tree'),prop('nova_tree')
    return original

# Local delay must not hide a cloud reply, or alter its Space-local behavior.
r.RimeSetProperty(sid,b'nova_suggestions_waiting',b'1')
r.RimeSetProperty(sid,b'nova_suggestions_manual',b'1')
local=offer();assert commit()==local
r.RimeSetProperty(sid,b'nova_suggestions_waiting',b'')
r.RimeSetProperty(sid,b'nova_suggestions_manual',b'')

# A reply for a previous spelling must not survive subsequent editing.
offer();typ('a');assert '\x1fq\x1f' not in prop('nova_tree')
reset('quanpin');r.RimeSetOption(sid,b'cloud_pinyin',1)
r.RimeSetProperty(sid,b'nova_cloud_private',b'1');typ('heyiwei')
assert not prop('nova_cloud_query')
r.RimeSetProperty(sid,b'nova_cloud_private',b'')

# A partial correction uses its original position, keeps the local first
# result, and cannot rewrite a manually selected part in a later request.
reset('quanpin');r.RimeSetOption(sid,b'cloud_pinyin',1)
typ('jintiantianqihenhaowomenqugongyuansanbu')
local=state()[0];query=prop('nova_cloud_query');assert query and '气' in local
correction=local.replace('气','汽',1)
span=query.split('|',1)[1].split(';')[0].rsplit(':',1)[0]
r.RimeSetProperty(sid,b'nova_cloud_result',(query+'|'+span+':'+correction+'\n').encode())
r.RimeProcessKey(sid,0xffffff,0);assert state()[0]==local
label=0;choice=None
for line in prop('nova_tree').splitlines():
    fields=line.split('\t')
    if 'o' not in fields[0].split('a')[0]: continue
    for alt in fields[5:]:
        label+=1;parts=alt.split('\x1f')
        if len(parts)>=4 and parts[1]=='q':
            choice=(label,parts[0],int(parts[3]),int(parts[2]))
assert choice,prop('nova_tree')
label,word,start,stop=choice
assert word==correction[start//2:stop//2] and stop<len(prop('nova_tree_input'))
# Focus the end of a correction crossing multiple local blocks. The offer
# must move to the visible focused block without changing its replacement span.
r.RimeSetProperty(sid,b'nova_cursor',str(stop).encode());r.RimeProcessKey(sid,0xffd1,0);state()
focused=[line.split('\t') for line in prop('nova_tree').splitlines() if 'f' in line.split('\t')[0].split('a')[0]]
assert len(focused)==1,prop('nova_tree')
cloud_choice=focused[0][5].split('\x1f')
assert cloud_choice==[word,'q',str(stop),str(start)],prop('nova_tree')
label=1
r.RimeSetProperty(sid,b'nova_pick',str(label).encode());assert commit(0xffd1) is None
assert word in state()[0]
query=prop('nova_cloud_query')
if query:
    for span in query.split('|',1)[1].split(';'):
        left,right=map(int,span.split(':')[:2])
        assert right<=start or left>=stop,(choice,query)
r.RimeClearComposition(sid)
assert not (user/'nova_picked.txt').exists() or word not in (user/'nova_picked.txt').read_text(encoding='utf-8')

# Separated changes stay at their native positions, including overview mode.
# Synthetic substitutions exercise spans without teaching specific sentences.
reset('quanpin');r.RimeSetOption(sid,b'cloud_pinyin',1)
typ('jintiantianqihenhaowomenqugongyuansanbu')
local=state()[0];query=prop('nova_cloud_query')
span=query.split('|',1)[1].split(';')[0].rsplit(':',1)[0]
changed=''.join('甲' if i in (1,6,11) else char for i,char in enumerate(local))
# A changed auxiliary-query set (e.g. word focus) must not invalidate the
# identical Chinese span in the response already on screen.
answered_query=query+';0:4:0:4:~unused'
r.RimeSetProperty(sid,b'nova_cloud_result',(answered_query+'|'+span+':'+changed+'\n').encode())
for _ in range(3):
    r.RimeProcessKey(sid,0xffffff,0);state()
    corrections=[]
    for row in (line.split('\t') for line in prop('nova_tree').splitlines()):
        assert 'f' not in row[0].split('a')[0],row
        for value in row[5:]:
            alt=value.split('\x1f')
            if len(alt)>=4 and alt[1]=='q':
                assert 'o' in row[0].split('a')[0],row
                start,stop=int(alt[3]),int(alt[2])
                assert alt[0]==changed[start//2:stop//2] and stop-start<=8,alt
                corrections.append((start,stop))
    assert len(corrections)>=2,prop('nova_tree')
    assert all(a[1]<=b[0] for a,b in zip(corrections,corrections[1:])),corrections
assert state()[0]==local and commit()==local
print('PASS unfocused localized cloud spans, nonoverlap, auxiliary-query refresh and Space local',flush=True)

original=offer();assert commit()==original
assert not (user/'nova_picked.txt').exists() or '何意味' not in (user/'nova_picked.txt').read_text(encoding='utf-8')
original=offer();assert commit(0xffb7) is None
assert prop('nova_qp_raw')=='heyiwei7' and state()[0]==original+'7',(prop('nova_qp_raw'),state(),original,prop('nova_tree'))
assert commit()==original+'7'
offer();commit(ord('\\'));assert '何意味' not in (user/'nova_picked.txt').read_text(encoding='utf-8') if (user/'nova_picked.txt').exists() else True
offer();r.RimeClearComposition(sid)
offer();result=commit(ord('1'));print('cloud numbered commit',result,flush=True);assert result=='何意味'
assert '何意味' in (user/'nova_picked.txt').read_text(encoding='utf-8')
for raw,expected in [('heyiwei','何意味'),('zhejuhuashiheyiwei','这句话是何意味'),('woheyiweipengyouquchifan','我和一位朋友去吃饭')]:
    reset('quanpin');r.RimeSetProperty(sid,b'nova_lm_history',b'-');typ(raw)
    assert state()[0]==expected,(raw,state())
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
    for key,value in options.items(): r.RimeSetOption(sid,key.encode(),value)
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
# The focused raw caret remains at that word; insert/delete there, then commit.
for click in [False,True]:
    raw='ngrhwoforkyigezijiysma';fresh(raw)
    r.RimeSetProperty(sid,b'nova_cursor',b'20');r.RimeProcessKey(sid,0xffd1,0);state()
    chosen='子集' if click else '字迹'
    choice=next(i+1 for i,a in enumerate(alternatives()) if a[0]==chosen)
    if click:
        r.RimeSetProperty(sid,b'nova_pick',str(choice).encode());assert commit(0xffd1) is None
    else: assert commit(ord(str(choice))) is None
    assert state()[0]=='能让我fork一个'+chosen+'用吗',state()
    typ('ma');assert prop('nova_qp_raw')=='ngrhwoforkyigezijimaysma'
    for _ in range(2):r.RimeProcessKey(sid,0xff08,0);state()
    check_mixed(raw,'能让我fork一个'+chosen+'用吗','fork')
    assert commit()=='能让我fork一个'+chosen+'用吗'
fresh('niwodeforkyigeziji');original=state()[0]
r.RimeSetProperty(sid,b'nova_qp_click',b'11');r.RimeProcessKey(sid,0xffd1,0);state()
r.RimeProcessKey(sid,0xff08,0);state();assert prop('nova_qp_raw')=='niwodeforkigeziji'
typ('y');check_mixed('niwodeforkyigeziji',original,'fork')
# The cloud receives syllables only from a Chinese span, after the exact literal
# boundary. It cannot send the English letters as Chinese pinyin.
fresh('keyiforkheyiww',cloud_pinyin=1)
query=prop('nova_cloud_query');assert "he'yi'wei" in query and 'fork' not in query.split('|')[-1],query
assert any(span.startswith('10:16:') for span in query.split('|')[1].split(';')),query
print('PASS mixed word blocks, raw boundaries, numeric/click choice, middle edit and cloud span',flush=True)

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
# No local entry is used to discover the screenshot's Latin word. Requests carry
# exact raw spans, replies remain optional, and only explicit committed choices
# enter the user's dictionary. A search suffix cannot become a word candidate.
raw='yzwftinijqzdwarudolimmxqaa'
fresh(raw,cloud_pinyin=1);original=state()[0];query=prop('nova_cloud_query')
assert 'warudo' not in original.lower() and ':~warudo' in query,(state(),query)
span=next(x.rsplit(':',1)[0] for x in query.split('|')[1].split(';') if x.endswith(':~warudo'))
for bad in ['~warudodownload','~warudo下载','~unrelated']:
    r.RimeSetProperty(sid,b'nova_cloud_result',(query+'|'+span+':'+bad+'\n').encode())
    r.RimeProcessKey(sid,0xffffff,0);state();assert not any(a[1]=='q' for a in alternatives()),prop('nova_tree')
r.RimeSetProperty(sid,b'nova_cloud_result',(query+'|'+span+':~warudo\n').encode())
r.RimeProcessKey(sid,0xffffff,0);state();assert state()[0]==original
assert any(a[:2]==['warudo','q'] for a in alternatives()),prop('nova_tree')
assert commit()==original
fresh(raw,cloud_pinyin=1);query=prop('nova_cloud_query')
r.RimeSetProperty(sid,b'nova_cloud_result',(query+'|'+span+':~warudo\n').encode());r.RimeProcessKey(sid,0xffffff,0);state()
label=next(i+1 for i,a in enumerate(alternatives()) if a[:2]==['warudo','q'])
assert commit(ord(str(label))) is None
assert state()[0]=='有问题你就在warudo里面修啊',state()
typ('ma');assert 'warudo' in state()[0]
assert 'warudo' in commit()
assert 'warudo\t3' in (user/'nova_acronyms.txt').read_text(encoding='utf-8')
fresh(raw);assert 'warudo' in state()[0] and '\x1fq\x1f' not in prop('nova_tree')
print('PASS Latin cloud raw spans, exact-match/suffix guards, local Space, selection and committed learning',flush=True)

for raw,word in [('um','什么'),('zm','怎么'),('kp','可怕'),('ywt','有问题')]:
    fresh(raw);before=state()[0]
    fresh(raw,shuangpin_partial=1)
    assert word in state(),(raw,state())
    assert word==state()[0] or word in [x[0] for x in alternatives()],(raw,prop('nova_tree'))
    assert prop('nova_qp_raw')==raw
    print('abbreviation',raw,before,'->',state()[:5],flush=True)
fresh('ywt',shuangpin_partial=1)
label=next(i+1 for i,alt in enumerate(alternatives()) if alt[0]=='有问题')
assert commit(ord(str(label)))=='有问题'
for name in ['mspy','sogou']:
    reset(name);r.RimeSetOption(sid,b'shuangpin_partial',1);typ('m;')
    assert prop('nova_qp_raw')=='m;' and prop('nova_tree_input')=='my',(name,prop('nova_tree_input'))

# Lowercase ui supplies a literal alternative at its own span. Uppercase
# letters retain their original auxiliary-code role, including Shift keysyms.
fresh('ui');assert state()[0]=='是' and 'UI' in state()
assert commit(ord('1'))=='UI'
fresh('niuiyzwfti');original=state()[0]
fresh('niuiyzwfti',cloud_pinyin=1)
assert not any('UI' in a[0] for a in alternatives())
r.RimeSetProperty(sid,b'nova_cursor',b'4');r.RimeProcessKey(sid,0xffd1,0);state()
label=next(i+1 for i,a in enumerate(alternatives()) if 'UI' in a[0])
assert commit(ord(str(label))) is None
assert state()[0]=='你UI有问题',state()
query=prop('nova_cloud_query');assert query.split(';')[0].endswith(":you'wen'ti"),query
for _ in range(3):
    r.RimeProcessKey(sid,0xffffff,0);assert state()[0]=='你UI有问题'
assert '\x1fq\x1f' not in prop('nova_tree')
typ('ma');assert state()[0].startswith('你UI')
r.RimeProcessKey(sid,0xff08,0);state();r.RimeProcessKey(sid,0xff08,0);state()
assert state()[0]=='你UI有问题'
prefix,request=query.split('|');span=request.split(';')[0].rsplit(':',1)[0]
for cloud_text,display in [('有问题','identical'),('又问题','shown'),('问题','unusable')]:
    r.RimeSetProperty(sid,b'nova_cloud_result',(query+'|'+span+':'+cloud_text+'\n').encode())
    r.RimeProcessKey(sid,0xffffff,0);state()
    assert prop('nova_cloud_display')==display,(display,prop('nova_cloud_display'))
    assert state()[0]=='你UI有问题'
    for line in prop('nova_tree').splitlines():
        if 'UI' in line: assert '\x1fq\x1f' not in line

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
    picked=(user/'nova_picked.txt').read_text(encoding='utf-8')
    assert '你好' in picked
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
print('PASS abbreviations, lowercase UI, uppercase auxiliary codes, mixed cloud spans and display reasons',flush=True)
print('PASS cloud numbered selection, Space local, acronym learning and context',user)

print(f'Restart check: python test/nova_windows_input.py --package "{stage}" --persist "{user}"')
