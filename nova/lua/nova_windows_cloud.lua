local sep = "\31"
local response_key = 0xffffff

local function parse_tree(tree)
    local blocks = {}
    for line in tree:gmatch("[^\n]+") do
        local fields = {}
        for field in line:gmatch("[^\t]+") do fields[#fields + 1] = field end
        if not fields[5] then return {} end
        local start, stop = tonumber(fields[2]), tonumber(fields[3])
        if not start or not stop or stop <= start then return {} end
        blocks[#blocks + 1] = {
            fields = fields, flags = fields[1]:match("^[^a]*"),
            start = start, stop = stop, text = fields[5]:match("^[^\31]*"),
        }
    end
    return blocks
end

local function available(ctx)
    return ctx:get_option("cloud_pinyin") and not ctx:get_option("ascii_mode")
        and ctx:get_property("nova_cloud_private") ~= "1"

end

local function han_text(text, length)
    if utf8.len(text) ~= length then return false end
    for _, cp in utf8.codes(text) do
        if not ((cp >= 0x3400 and cp <= 0x9fff) or (cp >= 0xf900 and cp <= 0xfaff)
            or (cp >= 0x20000 and cp <= 0x323af)) then return false end
    end
    return true
end

local function characters(text, first, last)
    return text:sub(utf8.offset(text, first + 1), (utf8.offset(text, last + 1) or #text + 1) - 1)
end

-- Decode only replies for the exact current spelling. Offer differences through
-- the native numbered tree alternatives; never replace the local first result.
local function decorate(ctx, blocks)
    local query = ctx:get_property("nova_cloud_query") or ""
    local prefix = ctx.input .. "|"
    local reply = ctx:get_property("nova_cloud_result") or ""
    if query:sub(1, #prefix) ~= prefix or reply:sub(1, #prefix) ~= prefix then return end
    local boundary=reply:find("|",#prefix+1,true)
    if not boundary then return end
    local requested,answered = {},{}
    for a,b,l,r,spelling in query:sub(#prefix+1):gmatch("(%d+):(%d+):(%d+):(%d+):([^;]+)") do
        requested[(spelling:sub(1,1)=="~" and "e" or "p")..a..":"..b..":"..l..":"..r] = spelling
    end
    for a,b,l,r,spelling in reply:sub(#prefix+1,boundary-1):gmatch("(%d+):(%d+):(%d+):(%d+):([^;]+)") do
        answered[(spelling:sub(1,1)=="~" and "e" or "p")..a..":"..b..":"..l..":"..r] = spelling
    end
    local offers, valid = {}, false
    for a,b,l,r,text in reply:sub(boundary+1):gmatch("(%d+):(%d+):(%d+):(%d+):([^\n]+)") do
        -- Chinese and Latin probes can cover identical input coordinates.
        -- Keep their readings distinct instead of letting the later one win.
        local id=(text:sub(1,1)=="~" and "e" or "p")..a..":"..b..":"..l..":"..r
        local matches=requested[id] and requested[id]==answered[id]
        local literal=text:match("^~([A-Za-z]+)$")
        local raw=literal and matches and requested[id]:match("^~([a-z]+)$")
        if raw and literal:lower()==raw then
            local from,to=tonumber(a),tonumber(b)
            local anchor
            for i,block in ipairs(blocks) do
                if block.start==from then anchor=i end
                if block.start>=from and block.stop<=to and block.flags:find("f",1,true) then anchor=i end
            end
            if anchor then offers[#offers+1]={index=anchor,from=from,to=to,text=literal};valid=true end
        elseif matches and requested[id]:sub(1,1)~="~" and han_text(text,(tonumber(r)-tonumber(l))//2) then
            valid=true
            a,b,l = tonumber(a),tonumber(b),tonumber(l)
            local first,last,changed,is_changed = nil,nil,{},{}
            for i,block in ipairs(blocks) do
                if block.start >= a and block.stop <= b then
                    first,last = first or i,i
                    local word=characters(text,(block.start-l)//2,(block.stop-l)//2)
                    if word ~= block.text then changed[#changed+1]=i;is_changed[i]=true end
                end
            end
            -- Keep corrections on native word boundaries. Adjacent changed
            -- blocks can form a short phrase; never join distant changes via
            -- overlapping neighbour expansions into a sentence-sized offer.
            local groups={}
            for _,i in ipairs(changed) do
                local previous=groups[#groups]
                if previous and i==previous[2]+1 and blocks[i].stop-blocks[previous[1]].start<=8 then previous[2]=i
                else groups[#groups+1]={i,i} end
            end
            -- A detached single character may belong to the corrected short
            -- name. Include it without swallowing unrelated neighbouring words.
            for n,group in ipairs(groups) do
                local left,right=group[1],group[2]
                local previous=groups[n-1]
                if left>first and not is_changed[left-1] and (not previous or previous[2]<left-1)
                    and blocks[right].stop-blocks[left-1].start<=8
                    and (blocks[left-1].stop-blocks[left-1].start==2 or blocks[right].stop-blocks[left].start==2) then
                    left=left-1
                end
                if right<last and not is_changed[right+1]
                    and blocks[right+1].stop-blocks[left].start<=8
                    and (blocks[right+1].stop-blocks[right+1].start==2 or blocks[right].stop-blocks[left].start==2) then
                    right=right+1
                end
                group[1],group[2]=left,right
            end
            for _,group in ipairs(groups) do
                local left,right=blocks[group[1]].start,blocks[group[2]].stop
                local word=characters(text,(left-l)//2,(right-l)//2)
                local anchor=group[1]
                for i=group[1],group[2] do
                    if blocks[i].flags:find("f",1,true) then anchor=i break end
                end
                offers[#offers+1]={index=anchor,from=left,to=right,text=word}
            end
        end
    end
    if #offers==0 then ctx:set_property("nova_cloud_display",valid and "identical" or "unusable") return end
    ctx:set_property("nova_cloud_display","shown")
    for _,offer in ipairs(offers) do
        local block=blocks[offer.index]
        -- Put cloud near the top, but retain every local alternative. A cloud
        -- marker lives in the share field, not in the committed text.
        for k=#block.fields,6,-1 do
            local text,_,stop,from=block.fields[k]:match("^([^\31]*)\31([^\31]*)\31(%d+)\31?(%d*)")
            if text==offer.text and tonumber(stop)==offer.to and (tonumber(from) or block.start)==offer.from then
                table.remove(block.fields,k)
            end
        end
        local index=6
        -- Preserve earlier Chinese cloud choices when adding Latin evidence.
        while block.fields[index] and block.fields[index]:match("^[^\31]*\31q\31") do index=index+1 end
        table.insert(block.fields,index,table.concat({offer.text,"q",offer.to,offer.from},sep))
        if not block.flags:find("o",1,true) then block.fields[1]=block.fields[1]:gsub("a","oa",1) end
    end
    local lines={}
    for _,block in ipairs(blocks) do lines[#lines+1]=table.concat(block.fields,"\t") end
    return table.concat(lines,"\n")
end

-- Probe a bounded set of uncertain word spans and their neighbours. These
-- are raw spellings, never expansions of the currently decoded Chinese text.
local function latin_spans(ctx,blocks)
    if not ctx:get_option("english") or ctx:get_option("quanpin") then return {} end
    local raw=ctx:get_property("nova_qp_raw") or ""
    local key=ctx.input.."|"..(ctx:get_property("nova_pins") or "").."|"..(ctx:get_property("nova_cursor") or "")
    if ctx:get_property("nova_latin_cache_key")==key then
        local parts={};for part in (ctx:get_property("nova_latin_cache") or ""):gmatch("[^;]+") do parts[#parts+1]=part end
        return parts
    end
    local map={};for n in (ctx:get_property("nova_qp_map") or ""):gmatch("%d+") do map[#map+1]=tonumber(n) end
    local choices,seen={},{}
    local function add(first,last,score)
        local a,b=blocks[first].start,blocks[last].stop
        for i=first,last do
            if blocks[i].flags:sub(1,1)=="1" or blocks[i].text:find("[%w]") then return end
        end
        local x,y=map[a+1],map[b+1]
        if not x or not y then return end
        local text=raw:sub(x+1,y)
        if #text<4 or #text>24 or not text:match("^[a-z]+$") then return end
        score=score+(#text>=6 and 10 or 0)
        local old=seen[a..":"..b]
        if old then old.score=math.max(old.score,score);return end
        local choice={a=a,b=b,text=text,score=score}
        seen[a..":"..b]=choice;choices[#choices+1]=choice
    end
    for i,block in ipairs(blocks) do
        local share=tonumber(block.fields[5]:match("\31(%d+)"))
        local focused=block.flags:find("f",1,true)
        if not share or share<70 or focused then
            local score=focused and 200 or not share and 100 or 70-share
            if i>1 then add(i-1,i,score) end
            add(i,i,score)
            if i<#blocks then add(i,i+1,score) end
        end
    end
    table.sort(choices,function(a,b)
        if a.score~=b.score then return a.score>b.score end
        if a.a~=b.a then return a.a<b.a end
        return a.b<b.b
    end)
    local parts={}
    for i=1,math.min(3,#choices) do
        local c=choices[i];parts[#parts+1]=table.concat({c.a,c.b,c.a,c.b,"~"..c.text},":")
    end
    ctx:set_property("nova_latin_cache_key",key)
    ctx:set_property("nova_latin_cache",table.concat(parts,";"))
    return parts
end

local function request(ctx, blocks, readings, local_text)
    ctx:set_property("nova_cloud_query", "")
    ctx:set_property("nova_cloud_display", "pending")
    -- Retire the former backslash-only overlay protocol.
    ctx:set_property("nova_cloud_preview", "")
    ctx:set_property("nova_cloud_commit", "")
    if not readings or not available(ctx) or #blocks==0 or not local_text then return end
    local spans,first,last,pos,words={},nil,nil,0,{}
    local function finish()
        if first and last-first>=4 and #spans<4 then spans[#spans+1]={first,last} end
        first,last=nil,nil
    end
    for _,block in ipairs(blocks) do
        if block.start~=pos then return end
        local eligible=block.flags:sub(1,1)~="1" and not block.text:find("[A-Za-z]")
            and utf8.len(block.text)*2==block.stop-block.start
        for at=block.start,block.stop-2,2 do
            if not readings[at] then eligible=false break end
        end
        if eligible then first,last=first or block.start,block.stop else finish() end
        words[#words+1]=block.text
        pos=block.stop
    end
    finish()
    if pos~=#ctx.input or table.concat(words)~=local_text then return end
    local parts={}
    for _,span in ipairs(spans) do
        local syllables={}
        for at=span[1],span[2]-2,2 do syllables[#syllables+1]=readings[at] end
        local spelling=table.concat(syllables,"'")
        if #spelling>=4 then
            parts[#parts+1]=table.concat({span[1],span[2],span[1],span[2],spelling},":")
        end
    end
    for _,part in ipairs(latin_spans(ctx,blocks)) do parts[#parts+1]=part end
    if #parts==0 then return end
    ctx:set_property("nova_cloud_query",ctx.input.."|"..table.concat(parts,";"))
    return decorate(ctx,blocks)
end

local function func(key,env)
    require("nova_windows_acronyms").prepare(key,env.engine.context)
    if key.keycode~=response_key or key:release() then return 2 end
    -- Refresh the real tree so numbers and mouse hit targets use the same data.
    env.engine.context:refresh_non_confirmed_composition()
    return 1
end

local function init(env)
    env.update=env.engine.context.update_notifier:connect(function(ctx)
        if not ctx:is_composing() then
            ctx:set_property("nova_latin_pick", "")
            ctx:set_property("nova_latin_cache_key", "")
            ctx:set_property("nova_latin_cache", "")
        end
    end)
    env.commit=env.engine.context.commit_notifier:connect(function(ctx)
        local ok,err=pcall(require("nova_windows_acronyms").record,ctx)
        if not ok then log.error("nova_windows_acronyms: "..tostring(err)) end
    end)
end
local function fini(env)
    if env.commit then env.commit:disconnect() end
    if env.update then env.update:disconnect() end
end
return { init=init, fini=fini, func=func, request=request, parse_tree=parse_tree }
