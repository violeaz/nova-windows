"""Synthetic Chinese, spelling and mixed-memory checks in a disposable Rime profile."""

from nova_literal_words import user_entries


LEGACY = (
    "qklj\t晴岚\t1\t0\n"          # An older record without a selection count.
    "yjze\t岩泽\t2\t0\t1\n"
    "qklj\t晴岚\t3\t0\t2\n"      # The newest record wins.
)


def prepare(user):
    """Run after nova_literal_words.prepare and before the first Rime session."""
    (user / "nova_learned.txt").write_text(LEGACY, encoding="utf-8")
    probe = user / "lua/nova_test_learned.lua"
    probe.write_text('''local function func(key, env)
    if key.keycode ~= 0xffd3 or key:release() then return 2 end
    local ctx = env.engine.context
    local learned, undo = require("nova_learned"), require("nova_undo")
    local action = ctx:get_property("nova_test_learned_op")
    learned.refresh()
    if action == "exercise" then
        assert(learned.active("qklj", "晴岚"))
        learned.put("qklj", "晴岚")
        assert(learned.reject("qklj", "晴岚"))
        assert(learned.remove("yjze", "岩泽"))
        -- A rollback must restore the rejection flag, pick count and order.
        undo.begin(env)
        learned.put("qklj", "晴岚")
        learned.put("qklj", "青岚")
        assert(learned.active("qklj", "晴岚") and learned.active("qklj", "青岚"))
        undo.committed()
        assert(undo.undo(env) == 1)
    end
    local rows = learned.lookup("qklj")
    assert(rows and #rows == 1 and rows[1].text == "晴岚")
    assert(rows[1].rejected and rows[1].picks == 3)
    assert(not learned.has("yjze", "岩泽"))
    ctx:set_property("nova_test_learned_result", action)
    return 1
end
return {func=func}
''', encoding="utf-8")
    schema = user / "build/nova.schema.yaml"
    raw = schema.read_text(encoding="utf-8")
    assert raw.count("  processors:\n") == 1
    schema.write_text(raw.replace("  processors:\n",
                      '  processors:\n    - "lua_processor@*nova_test_learned"\n', 1), encoding="utf-8")


def verify(api, persisted=False):
    r, sid, user = (api[key] for key in ("r", "sid", "user"))
    r.RimeClearComposition(sid)
    action = "reopen" if persisted else "exercise"
    r.RimeSetProperty(sid, b"nova_test_learned_op", action.encode())
    r.RimeSetProperty(sid, b"nova_test_learned_result", b"")
    r.RimeProcessKey(sid, 0xffd3, 0)
    assert api["prop"]("nova_test_learned_result") == action

    # The independent Memory reader must find all three kinds in one database.
    rows = user_entries(api)
    chinese = [(code, text) for code, text, _ in rows
               if code.startswith("~nova.learned/") and text in ("晴岚", "岩泽", "青岚")]
    assert len(chinese) == 1 and chinese[0][1] == "晴岚", chinese
    assert chinese[0][0].startswith("~nova.learned/qklj/") and "/1/3/" in chinese[0][0], chinese
    assert any(code.startswith("~nova.literal/") and text == "StoredQv" for code, text, _ in rows)
    assert any(code.startswith("~nova.mixed/flypy/qvni/") and text == "Qv你" for code, text, _ in rows)
    assert (user / "nova_learned.txt").read_text(encoding="utf-8") == LEGACY
    print(f"PASS shared user dictionary migration, rejection, undo and deletion, restart={persisted}", flush=True)
