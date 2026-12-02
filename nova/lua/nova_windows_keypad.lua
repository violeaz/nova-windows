local keypad = require("nova_keypad")
local function func(key, env)
    -- Leave digits to nova_quanpin; converting them to top-row keys selects
    -- candidates, and committing here would end the editable composition.
    if key.keycode>=0xffb0 and key.keycode<=0xffb9 then
        local ctx=env.engine.context
        local seg=ctx:is_composing() and ctx.composition:back()
        -- Literal recognizer input has no candidate selection. Let its editor
        -- insert the digit at the caret; the pinyin converter does not own it.
        if seg and not seg:has_tag("abc") then return keypad.func(key,env) end
        return 2
    end
    return keypad.func(key,env)
end
return {func=func}
