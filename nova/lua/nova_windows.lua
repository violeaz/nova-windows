-- Windows additions to the shared Nova schema. All offsets in nova_tree are
-- in the internal Ziranma input, even when the user types another layout.
local quanpin = require("nova_quanpin")
local sentences = require("nova_sentences")
local tree_utils = require("nova_windows_tree")
local remembered = require("nova_windows_acronyms")
local english = require("nova_english")
local spelling = require("nova_windows_english")
local english_extra = { youtube=true, twitter=true, codex=true, docker=true }
local function english_word(raw) return spelling.get(raw) or english_extra[raw] or english.has(raw) end

local acronyms = require("nova_windows_mixed").acronyms
local sep = "\31"
local span_alts = require("nova_windows_alternatives")

local function layout(ctx)
    return quanpin.active_layout(ctx)
end

local function typed(ctx, name)
    local raw=ctx:get_property("nova_qp_raw") or ""
    return raw~="" and raw or ctx.input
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
    local units=quanpin._tokenize(raw,"",false,layout,nil,false,true)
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
                local_blocks=tree_utils.parse_tree(tree)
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
    -- An explicit choice wins over automatic English segmentation.
    for _,block in ipairs(blocks) do
        if block.flags:sub(1,1)=="1" then
            local kept=false
            for _,part in ipairs(rendered) do
                if part.start==block.start and part.stop==block.stop and part.text==block.text then kept=true break end
            end
            if not kept then return end
        end
    end
    return table.concat(out), strong, rendered
end

local function translate_placeholder(_, seg, env)
    local ctx = env.engine.context
    if ctx:get_property("nova_layout_type") == "table" then return end
    if seg.start ~= 0 or seg._end ~= #ctx.input or not seg:has_tag("abc") then return end
    local name = layout(ctx)
    local raw = typed(ctx, name)
    if raw:find("%d")
        or (ctx:get_option("english") and (remembered.get(raw) or english_word(raw)
            or (not ctx:get_option("quanpin") and mixed_parts(raw, name, env.engine.context)))) then
        -- The upstream sentences filter drops this type. It keeps the filter
        -- chain alive on an otherwise empty menu for a literal.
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
    if env.engine.context:get_property("nova_layout_type") == "table" then
        for cand in input:iter() do yield(cand) end
        return
    end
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
        if first then yield(first) end
        for cand in iter, translation do yield(cand) end
        return
    end

    local tree = ctx:get_property("nova_tree_input") == ctx.input and ctx:get_property("nova_tree") or ""
    local blocks = tree_utils.parse_tree(tree)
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
    -- A speculative mixed_tree() can also serialize its own focus list. Only
    -- publish that list if the corresponding tree becomes the active result.
    local saved_focus=tonumber(ctx:get_property("nova_cursor")) and (ctx:get_property("nova_focus_alts") or "")
    local suggestion, promote, kind, mixed
    if not (first and first.type == "nova_phrase") then
        if not ctx:get_option("quanpin") or typed(ctx,name):find("%d") then
            local raw = typed(ctx, name)
            if ctx:get_option("english") or raw:find("%d") then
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
    if not preserve then
        local learned,parts=require("nova_windows_memory").recall(ctx,blocks)
        if learned then suggestion,promote,kind,mixed=learned,true,"nova_phrase",parts end
    end
    -- All optional Windows additions share one gate. Explicit word focus is a
    -- manual request and remains available while automatic suggestions are off.
    local automatic=ctx:get_property("nova_suggestions_waiting")~="1"
        and ctx:get_property("nova_suggestions_manual")~="1"
    local focused=false
    for _,block in ipairs(blocks) do
        if block.flags:find("f",1,true) then focused=true break end
    end
    local cycling=span_alts.cycle_index(ctx)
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
            if offer and not focused and #blocks>0 then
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
    if saved_focus and not (promote and mixed and suggestion)
        and ctx:get_property("nova_focus_alts")~=saved_focus then
        ctx:set_property("nova_focus_alts",saved_focus)
    end
    -- Re-anchor plugin proposals after the final mixed/learned segmentation.
    -- Only the native review filter can keep or discard these alternatives.
    local proposals=ctx:get_property("nova_review_proposals") or ""
    if offer and not cycling and not preserve and proposals~="" and out[1] and not english_word(typed(ctx,name)) then
        local tree=tree_utils.parse_tree(ctx:get_property("nova_tree") or "")
        local changed=false
        for marker,code,word in proposals:gmatch("([ns])\t([a-z;]+)\t([^\n]+)") do
            if span_alts.add(tree,out[1].text,word,ctx.input,marker,code,automatic) then changed=true end
        end
        if changed then set_tree(ctx,span_alts.serialize(tree)) end
    end
    -- Focused spellings are already paginated in nova_sentences. Keep the
    -- overview-only UI hint and the reverse lookup for recalled English here.
    if offer and ctx:get_option("english") and not ctx:get_option("quanpin") then
        local raw=typed(ctx,name)
        local offsets={}
        for offset in (ctx:get_property("nova_qp_map") or ""):gmatch("%d+") do offsets[#offsets+1]=tonumber(offset) end
        local tree=tree_utils.parse_tree(ctx:get_property("nova_tree") or "")
        local changed=false
        -- A recalled English spelling must remain reversible through the
        -- same native Chinese dictionary used before the preference existed.
        for _,block in ipairs(tree) do
            -- Returning to the original mixed spelling may rebuild a bare
            -- English block. Restore its Chinese alternatives on that row.
            if block.flags:find("f",1,true) and (not cycling or (cycling==0 and #block.fields==5))
                and block.text:find("[A-Za-z]") then
                local code=ctx.input:sub(block.start+1,block.stop)
                local segment=Segment(0,#code);segment.tags=Set { "abc" }
                local choices=env.translator:query(code,segment)
                local offered,examined=0,0
                if choices then for cand in choices:iter() do
                    if cand._end==#code and not cand.text:find("[A-Za-z]")
                        and span_alts.push(block,cand.text,block.start,block.stop,"",nil,false) then
                        changed=true;offered=offered+1
                    end
                    examined=examined+1
                    if offered>=6 or examined>=16 then break end
                end end
            end
        end
        for _,block in ipairs(tree) do
            if not focused and block.flags:sub(1,1)~="1" and not block.text:find("[A-Za-z]")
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
    for _,cand in ipairs(out) do yield(cand) end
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
