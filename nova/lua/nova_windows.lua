-- Windows additions to the shared Nova schema. All offsets in nova_tree are
-- in the internal Ziranma input, even when the user types another layout.
local quanpin = require("nova_quanpin")
local sentences = require("nova_sentences")
local cloud = require("nova_windows_cloud")
local remembered = require("nova_windows_acronyms")
local english = require("nova_english")
local spelling = require("nova_windows_english")
local english_extra = { youtube=true, twitter=true, codex=true, docker=true }
local function english_word(raw) return spelling.get(raw) or english_extra[raw] or english.has(raw) end

local single = {
    a = "啊", b = "不", c = "才", d = "的", e = "呃", f = "发", g = "个",
    h = "好", i = "吃", j = "就", k = "可", l = "了", m = "吗", n = "你",
    o = "哦", p = "怕", q = "去", r = "人", s = "三", t = "他", u = "是",
    v = "这", w = "我", x = "想", y = "有", z = "在",
}
local acronyms = require("nova_windows_mixed").acronyms
local sp_layouts = { "flypy", "mspy", "sogou" }
local sep = "\31"
local span_alts = require("nova_windows_alternatives")

local function layout(ctx)
    for _, name in ipairs(sp_layouts) do
        if ctx:get_option(name) then return name end
    end
    return "zrm"
end

local function typed(ctx, name)
    local raw=ctx:get_property("nova_qp_raw") or ""
    return raw~="" and raw or ctx.input
end


local function cloud_readings(ctx)
    local code = ctx.input
    if not ctx:get_option("cloud_pinyin") or #code < 2 or #code > 96 then return end
    local tables, readings = quanpin._load(), {}
    local name = layout(ctx)
    if ctx:get_option("quanpin") then
        local raw = ctx:get_property("nova_qp_raw") or ""
        if not raw:match("^[a-z'0-9]+$") then return end
        local units = quanpin._tokenize(raw, "", false, "quanpin", nil, false, true)
        local at = 0
        for _, unit in ipairs(units) do
            if unit.kind == "s" and #unit.code == 2 and code:sub(at + 1, at + 2) == unit.code then
                readings[at] = unit.syl or unit.raw
            end
            at = at + #unit.code
        end
        if at ~= #code then return end
    else
        local units = quanpin._tokenize(typed(ctx,name), "", false, name, nil, false, true, ctx:get_option("shuangpin_partial"), ctx:get_option("english"))
        local at=0
        for _,unit in ipairs(units) do
            if unit.kind=="s" and #unit.code==2 and code:sub(at+1,at+2)==unit.code then
                readings[at]=unit.syl or tables.inv[unit.code]
            end
            at=at+#unit.code
        end
        if at~=#code then return end
    end
    return readings
end

local function tree_line(code, text, alt)
    local fields = { alt and "0oa0" or "0a0", "0", tostring(#code), code, text .. sep }
    if alt then fields[6] = alt .. sep .. sep .. #code end
    return table.concat(fields, "\t")
end

-- The presentation tree carries the extra candidates. Give the local decoder
-- its own tree back on the next refresh so its freeze/learning logic sees the
-- same input it would have seen without the overlay.
local function set_tree(ctx, tree)
    local current=ctx:get_property("nova_tree") or ""
    if ctx:get_property("nova_windows_tree")~=current then
        ctx:set_property("nova_windows_base", current)
    end
    ctx:set_property("nova_windows_tree", tree)
    ctx:set_property("nova_tree", tree)
    ctx:set_property("nova_tree_input", ctx.input)
end

local function base_filter(input, env)
    local ctx = env.engine.context
    local previous = ctx:get_property("nova_windows_tree")
    if previous and previous ~= "" and ctx:get_property("nova_tree") == previous then
        ctx:set_property("nova_tree", ctx:get_property("nova_windows_base") or "")
    end
    ctx:set_property("nova_windows_tree", "")
    ctx:set_property("nova_windows_base", "")
    if (ctx:get_property("nova_flush") or "") ~= "" then require("nova_picked").has("", true) end
    sentences.func(input, env)
end

local function translate(env, code)
    local seg = Segment(0, #code)
    seg.tags = Set { "abc" }
    local tr = env.translator:query(code, seg)
    if tr then
        for cand in tr:iter() do
            if cand._end == #code then return cand.text,cand end
            break
        end
    end
end

-- Walk from syllable boundaries, allowing an acronym to shift the alignment
-- of everything after it. Require the remaining keys to form complete syllables.
local function mixed_parts(raw,name,ctx)
    if not raw:find("%d") or (not ctx:get_option("quanpin") and ctx:get_option("english")) then
        return require("nova_windows_mixed").parts(raw,name,quanpin._load())
    end
    local parts,at={},0
    local layout=ctx:get_option("quanpin") and "quanpin" or name
    local units=quanpin._tokenize(raw,"",false,layout,nil,ctx:get_option("quanpin_partial"),true,
        ctx:get_option("shuangpin_partial"),ctx:get_option("english"))
    for _,unit in ipairs(units) do
        local previous=parts[#parts]
        if unit.kind=="n" then
            if previous and previous.number then previous.word=previous.word..unit.raw;previous.stop=at+#unit.raw
            else parts[#parts+1]={word=unit.raw,number=true,start=at,stop=at+#unit.raw} end
        elseif unit.kind=="e" then
            if previous and previous.literal then previous.word=previous.word..unit.raw;previous.stop=at+#unit.raw
            else parts[#parts+1]={word=unit.raw,literal=true,start=at,stop=at+#unit.raw} end
        elseif previous and previous.code then previous.code=previous.code..unit.code;previous.stop=at+#unit.raw
        else parts[#parts+1]={code=unit.code,start=at,stop=at+#unit.raw} end
        at=at+#unit.raw
    end
    for _,part in ipairs(parts) do
        if part.literal then part.word=remembered.get(part.word) or spelling.get(part.word) or part.word end
    end
    return parts
end

local function mixed_candidate(env, raw, name, blocks)
    local parts = mixed_parts(raw, name, env.engine.context)
    if not parts then return end
    local ctx, raw_offsets, offsets = env.engine.context, {}, {}
    for offset in (ctx:get_property("nova_qp_map") or ""):gmatch("%d+") do
        local n=tonumber(offset)
        offsets[n]=offsets[n] or #raw_offsets
        raw_offsets[#raw_offsets+1]=n
    end
    local out, strong, rendered = {}, false, {}
    for _, part in ipairs(parts) do
        local a,b=offsets[part.start],offsets[part.stop]
        if not a or not b or b<=a then return end
        if part.word then
            if part.number or part.word:find("%d") or part.stop-part.start>=3 then strong=true end
            if part.word == "AI" then
                for _, block in ipairs(blocks) do
                    if #parts>1 and block.start==a and block.stop==b and block.text=="艾" then strong=true end
                end
            end
            out[#out+1]=part.word
            local flags=remembered.get(raw:sub(part.start+1,part.stop))==part.word and "0w" or "0"
            local cursor=tonumber(ctx:get_property("nova_cursor") or "")
            if cursor and a<cursor and cursor<=b then flags=flags.."f" end
            local fields={flags.."a0",a,b,ctx.input:sub(a+1,b),part.word..sep}
            for _,block in ipairs(blocks) do
                if block.start==a and block.stop==b and block.text==part.word then fields=block.fields break end
            end
            rendered[#rendered+1]={start=a,stop=b,text=part.word,fields=fields}
        else
            local local_words, local_blocks, pos = {}, {}, a
            for _, block in ipairs(blocks) do
                if block.start==pos and block.stop<=b and not block.flags:find("t",1,true)
                    and not block.text:find("[a-zA-Z]") then
                    local_words[#local_words+1],pos=block.text,block.stop
                    local_blocks[#local_blocks+1]=block
                end
            end
            if pos~=b then
                local text,cand=translate(env,part.code)
                if not text then return end
                local tree=sentences.mixed_tree(env,part.code,cand,a)
                if not tree then return end
                local_blocks=cloud.parse_tree(tree)
                local_words={text}
            end
            out[#out+1]=table.concat(local_words)
            for _,block in ipairs(local_blocks) do
                for j=#block.fields,6,-1 do
                    local _,_,stop,from=block.fields[j]:match("^([^\31]*)\31([^\31]*)\31(%d+)\31?(%d*)")
                    if stop and (tonumber(stop)>b or (tonumber(from) or block.start)<a) then table.remove(block.fields,j) end
                end
                rendered[#rendered+1]=block
            end
        end
    end
    return table.concat(out), strong, rendered
end

local function translate_placeholder(_, seg, env)
    local ctx = env.engine.context
    if seg.start ~= 0 or seg._end ~= #ctx.input or not seg:has_tag("abc") then return end
    local name = layout(ctx)
    local raw = typed(ctx, name)
    if raw:find("%d") or (not ctx:get_option("quanpin") and single[raw])
        or (ctx:get_option("english") and (remembered.get(raw) or english_word(raw)
            or (not ctx:get_option("quanpin") and mixed_parts(raw, name, env.engine.context)))) then
        -- The upstream sentences filter drops this type. It keeps the filter
        -- chain alive on an otherwise empty menu, e.g. standalone "d".
        local cand = Candidate("english", 0, seg._end, raw, "")
        cand.quality = -101
        yield(cand)
    end
end

local function init(env)
    sentences.init(env)
    env.enabled = env.engine.schema.config:get_bool("nova_tree/enabled")
end

local function filter(input, env)
    local ctx = env.engine.context
    local direct=ctx:get_property("nova_direct_commit") or ""
    local prefix=ctx.input.."|"
    if ctx.input~="" and direct:sub(1,#prefix)==prefix and #direct>#prefix then
        yield(Candidate("nova_choice",0,#ctx.input,direct:sub(#prefix+1),""))
        return
    end
    local seg = not ctx.composition:empty() and ctx.composition:back() or nil
    local iter, translation = input:iter()
    local first = iter(translation)
    if not seg or seg._start ~= 0 or seg._end ~= #ctx.input or not seg:has_tag("abc")
        or ctx:get_option("ascii_mode") or not env.enabled then
        cloud.request(ctx, {})
        if first then yield(first) end
        for cand in iter, translation do yield(cand) end
        return
    end

    local tree = ctx:get_property("nova_tree_input") == ctx.input and ctx:get_property("nova_tree") or ""
    local blocks = cloud.parse_tree(tree)
    local picked = require("nova_picked")
    local decoded, aligned = {}, ctx.input:match("^%l+$") and #ctx.input % 2 == 0
    for _, block in ipairs(blocks) do
        aligned = aligned and utf8.len(block.text) * 2 == block.stop - block.start
        decoded[#decoded + 1] = { first = block.start // 2 + 1, last = block.stop // 2,
            text = block.text, pinned = block.flags:sub(1, 1) == "1", fields = block.fields, flags = block.flags }
    end
    -- Group matching decoded text only; never turn a homophone into a learned word.
    if aligned then
        local lines = {}
        local cursor = tonumber(ctx:get_property("nova_cursor") or "")
        for _, block in ipairs(sentences.merge_picked(decoded)) do
            local from, stop = (block.first - 1) * 2, block.last * 2
            local fields = block.fields
            if not fields or tonumber(fields[2]) ~= from or tonumber(fields[3]) ~= stop then
                local flags = (block.flags or "0"):gsub("[ofw]", "")
                if cursor and from < cursor and cursor <= stop then flags = flags .. "f" end
                fields = { flags .. "a0", from, stop, ctx.input:sub(from + 1, stop), block.text .. sep }
            end
            if picked.has(block.text) and not fields[1]:match("^[^a]*"):find("w", 1, true) then
                fields[1] = fields[1]:gsub("a", "wa", 1)
            end
            lines[#lines + 1] = table.concat(fields, "\t")
        end
        local learned_tree = table.concat(lines, "\n")
        if learned_tree ~= tree then
            set_tree(ctx, learned_tree)
            blocks = cloud.parse_tree(learned_tree)
        end
    end
    local preserve = false
    for _, block in ipairs(blocks) do
        if block.flags:sub(1, 1) == "1" then preserve = true break end
    end
    local text = first and first.text
    local canonical = ctx:get_option("english") and spelling.get(typed(ctx,layout(ctx)))
    if canonical and first and text==typed(ctx,layout(ctx)) and text~=canonical then
        first=Candidate("english",0,#ctx.input,canonical,"")
        text=canonical
        set_tree(ctx,tree_line(ctx.input,canonical))
    end
    local complete = first and first._end == #ctx.input and not text:find("[a-zA-Z]")
    local name = layout(ctx)
    local suggestion, promote, kind, mixed
    if not (first and first.type == "nova_phrase") then
        if not ctx:get_option("quanpin") or typed(ctx,name):find("%d") then
            local raw = typed(ctx, name)
            suggestion = not preserve and single[raw]
            if suggestion then
                promote, kind = true, "nova_single"
            elseif ctx:get_option("english") or raw:find("%d") then
                suggestion, promote, mixed = mixed_candidate(env, raw, name, blocks)
                if suggestion then promote, kind = promote or not complete, "nova_mixed" end
                if suggestion and (raw ~= "ai" and raw ~= "ui" and acronyms[raw]
                    or suggestion:find("GPU",1,true) or suggestion:find("CPU",1,true)
                    or suggestion:find("fcitx",1,true)) then promote=true end
                if not suggestion and #raw >= 3 and english_word(raw) then
                    suggestion, kind = spelling.get(raw) or raw, "english"
                    -- A full English word should not be hidden behind a broken
                    -- Chinese sentence. Keep genuine Chinese words as first.
                    local segment=Segment(0,#ctx.input); segment.tags=Set { "abc" }
                    local tr=env.translator:query(ctx.input,segment)
                    local word=false
                    if tr then for cand in tr:iter() do
                        word=cand._end==#ctx.input and cand.type~="sentence"
                            and not cand.text:find("[a-zA-Z]")
                        break
                    end end
                    promote=not complete or (#raw>=5 and not word)
                end
            end
        elseif ctx:get_option("english") then
            suggestion,kind=remembered.get(typed(ctx,name)),"nova_mixed"
        end
        local whole=ctx:get_option("english") and not preserve and remembered.get(typed(ctx,name))
        if whole and #typed(ctx,name)>=3 then
            suggestion,promote,kind,mixed=whole,true,"nova_mixed",nil
        end
    end
    -- All optional Windows additions share one gate. Explicit word focus is a
    -- manual request and remains available while automatic suggestions are off.
    local automatic=ctx:get_property("nova_suggestions_waiting")~="1"
        and ctx:get_property("nova_suggestions_manual")~="1"
    local focused=false
    for _,block in ipairs(blocks) do
        if block.flags:find("f",1,true) then focused=true break end
    end
    local offer=automatic or focused
    local out={}
    if suggestion and (suggestion ~= text or (mixed and promote)
        or (promote and remembered.get(typed(ctx,name))==suggestion)) then
        local candidate = Candidate(kind, 0, #ctx.input, suggestion, "")
        if promote then
            local line=tree_line(ctx.input, suggestion, complete and text or nil)
            if mixed then
                local lines={}
                for _,part in ipairs(mixed) do lines[#lines+1]=table.concat(part.fields,"\t") end
                line=table.concat(lines,"\n")
            end
            if remembered.get(typed(ctx,name))==suggestion and not line:match("^[^a]*"):find("w",1,true) then line=line:gsub("a","wa",1) end
            set_tree(ctx,line)
            out[#out+1]=candidate
        elseif first then
            local changed,whole=false,false
            if offer and #blocks>0 then
                if mixed then
                    for _,part in ipairs(mixed) do
                        if part.text:find("[A-Za-z]") then
                            local a,b=part.start,part.stop
                            if span_alts.literal(blocks,part.text,a,b,automatic) then
                                changed=true;whole=a==0 and b==#ctx.input
                            end
                        end
                    end
                else
                    changed=span_alts.literal(blocks,suggestion,0,#ctx.input,automatic)
                    whole=changed
                end
                if changed then set_tree(ctx,span_alts.serialize(blocks)) end
            end
            out[#out+1]=first
            if whole then out[#out+1]=candidate end
            first = nil
        end
    end
    if first then out[#out+1]=first end
    -- The host releases this gate after typing has stopped. Native candidates,
    -- the first result and cloud replies continue to update while it is closed.
    local abbreviated={}
    if offer and not preserve and not ctx:get_option("quanpin") and ctx:get_option("shuangpin_partial")
        and ctx.input:find("V",1,true) and out[1] and not out[1].text:find("[A-Za-z]") then
        local tree=cloud.parse_tree(ctx:get_property("nova_tree") or "")
        local offered=0
        for cand in iter,translation do
            abbreviated[#abbreviated+1]=cand
            if cand._end==#ctx.input and span_alts.add(tree,out[1].text,cand.text,ctx.input,"j",nil,automatic) then offered=offered+1 end
            if #abbreviated>=8 or offered>=4 then break end
        end
        if offered>0 then set_tree(ctx,span_alts.serialize(tree)) end
    end
    if offer and not preserve and not ctx:get_option("quanpin") and not english_word(typed(ctx,name)) then
        local tree=cloud.parse_tree(ctx:get_property("nova_tree") or "")
        if #tree>0 and out[1] then
            local corrections=require("nova_windows_typos").query(env,typed(ctx,name),name,
                ctx:get_option("shuangpin_neighbor"),ctx:get_option("shuangpin_transpose"))
            local changed=false
            for _,alt in ipairs(corrections) do
                if span_alts.add(tree,out[1].text,alt.text,ctx.input,alt.kind,alt.code,automatic) then changed=true end
            end
            if changed then set_tree(ctx,span_alts.serialize(tree)) end
        end
    end
    -- Literal ui is a single-span alternative. Context review decides whether
    -- to show it in the overview; focusing the word always permits lookup.
    if offer and ctx:get_option("english") and not ctx:get_option("quanpin") then
        local raw=typed(ctx,name)
        local offsets={}
        for offset in (ctx:get_property("nova_qp_map") or ""):gmatch("%d+") do offsets[#offsets+1]=tonumber(offset) end
        local tree=cloud.parse_tree(ctx:get_property("nova_tree") or "")
        local changed=false
        for _,block in ipairs(tree) do
            if block.flags:sub(1,1)~="1" and not block.text:find("[A-Za-z]")
                and utf8.len(block.text)*2==block.stop-block.start then
                for at=block.start,block.stop-2,2 do
                    local a,b=offsets[at+1],offsets[at+3]
                    if a and b and raw:sub(a+1,b)=="ui" and ctx.input:sub(at+1,at+2)=="ui" then
                        if span_alts.push(block,"UI",at,at+2,"e",nil,automatic) then changed=true end
                    end
                end
            end
        end
        if changed then set_tree(ctx,span_alts.serialize(tree)) end
    end
    local current=ctx:get_property("nova_tree") or ""
    local cloud_tree=cloud.request(ctx,cloud.parse_tree(current),cloud_readings(ctx),out[1] and out[1].text)
    if cloud_tree then set_tree(ctx,cloud_tree) end
    for _,cand in ipairs(out) do yield(cand) end
    for _,cand in ipairs(abbreviated) do if cand.text~=suggestion then yield(cand) end end
    for cand in iter,translation do
        if cand.text~=suggestion then yield(cand) end
    end
end

return {
    base = { init = sentences.init, func = base_filter, fini = sentences.fini },
    translator = { func = translate_placeholder },
    init = init,
    fini = sentences.fini,
    func = filter,
}
