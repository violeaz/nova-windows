-- Run from the repository root with Lua 5.4 or later.
-- Optional first argument: directory containing nova_windows_mixed.lua.
package.path = (arg[1] or "nova/lua") .. "/?.lua;" .. package.path
local learned={}
package.preload.nova_windows_acronyms = function()
    return { get = function(raw) return learned[raw] end }
end
package.preload.nova_windows_english = function()
    return { embedded = function() return nil end }
end
local mixed = require("nova_windows_mixed")

-- Synthetic syllables isolate boundary selection from language-model output.
for _, raw in ipairs({ "abcdef", "ghijkl", "mnopqr" }) do
    for key in pairs(mixed.acronyms) do mixed.acronyms[key] = nil end
    local literal, suffix = raw:sub(1, 3), raw:sub(5, 6)
    mixed.acronyms[literal] = literal:upper()
    local tables = { sp = { test = {} }, sp_first = { test = { z = "z" } }, code = {} }
    for i = 1, #raw, 2 do
        local pair, syllable = raw:sub(i, i + 1), "syllable" .. i
        tables.sp.test[pair], tables.code[syllable] = syllable, pair
    end
    for i = 1, #raw do
        local letter = raw:sub(i, i)
        tables.sp_first.test[letter] = letter
    end

    -- Taking three letters from three complete pairs adds an unnecessary
    -- initial. The decoder should retain the all-syllable interpretation.
    assert(mixed.parts(raw, "test", tables) == nil)
    assert(mixed.parts("z" .. raw, "test", tables) == nil)

    -- Literal input still works when its surrounding boundaries are valid,
    -- and genuine abbreviated input remains available.
    for _, input in ipairs({ literal, literal .. suffix, suffix .. literal .. suffix,
                             literal .. "z" .. suffix }) do
        local parts = assert(mixed.parts(input, "test", tables))
        local cursor, words = 0, 0
        for _, part in ipairs(parts) do
            assert(part.start == cursor and part.stop > part.start)
            if part.word then
                assert(part.word == literal:upper())
                assert(input:sub(part.start + 1, part.stop) == literal)
                words = words + 1
            else
                local codes = {}
                for _, unit in ipairs(part.units) do codes[#codes + 1] = unit.code end
                assert(table.concat(codes) == part.code)
            end
            cursor = part.stop
        end
        assert(cursor == #input and words == 1)
    end
end
for key in pairs(mixed.acronyms) do mixed.acronyms[key]=nil end
for _,pair in ipairs({"ab","gh","mn"}) do
    learned[pair]=pair:upper()
    local tables={sp={test={[pair]="first",zz="last"}},sp_first={test={}},code={first=pair,last="zz"}}
    assert(mixed.parts(pair,"test",tables)[1].word==pair:upper())
    assert(mixed.parts(pair.."zz","test",tables)==nil)
    assert(mixed.parts("zz"..pair.."zz","test",tables)==nil)
    assert(mixed.parts("zz"..pair:upper().."zz","test",tables)==nil)
    tables.sp.test[pair]=nil
    assert(mixed.parts("zz"..pair.."zz","test",tables)[2].word==pair:upper())
end
print("PASS synthetic syllable boundaries and literal spans")
