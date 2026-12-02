local keypad = require("nova_keypad")
local function func(key, env)
    -- Leave digits to nova_quanpin; converting them to top-row keys selects
    -- candidates, and committing here would end the editable composition.
    if key.keycode>=0xffb0 and key.keycode<=0xffb9 then return 2 end
    return keypad.func(key,env)
end
return {func=func}
