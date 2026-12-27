-- Confirmed mixed spelling preferences. Keep the upstream Chinese dictionary
-- and its syllable/auxiliary-code format unchanged.
local M = {}
local store=require("nova_windows_userdict")
local entries,checked,generation,cached={},{},-1,0
local function raw_of(ctx)
    local raw=ctx:get_property("nova_qp_raw") or ""
    return raw~="" and raw or ctx.input
end
local function key_of(ctx)
    local raw=raw_of(ctx)
    if #raw>100 or not raw:match("^[a-z0-9;]+$") then return end
    local layout=require("nova_layout").resolve(ctx)
    if layout.kind~="shuangpin" or not layout.id:match("^[%w._%-]+$") then return end
    return layout.id.."\t"..raw,raw
end
local function enabled(ctx)
    return ctx:get_option("english") and not ctx:get_option("ascii_mode")
end
local function writable(ctx)
    return enabled(ctx) and not store.private(ctx)
end
local function parse(payload,length)
    local parts,signature,pos={},{},0
    for field in payload:gmatch("[^\t]+") do
        local stop,chosen,text=field:match("^(%d+):([01]):(.+)$")
        stop=tonumber(stop)
        if not stop or stop<=pos or stop>length or text:find("%c")
            or not utf8.len(text) or utf8.len(text)>100 then return end
        parts[#parts+1]={start=pos,stop=stop,chosen=chosen=="1",text=text}
        signature[#signature+1]=stop..":"..text
        pos=stop
    end
    if pos~=length then return end
    return parts,table.concat(signature,"\t")
end
local function prefix(key) return store.mixed..key:gsub("\t","/").."/" end
local function encode(key,parts)
    local spans,text={},{}
    for _,part in ipairs(parts) do
        spans[#spans+1]=part.stop.."."..utf8.len(part.text).."."..(part.chosen and "1" or "0")
        text[#text+1]=part.text
    end
    return prefix(key)..table.concat(spans,",").." ",table.concat(text)
end
local function decode(entry)
    local layout,raw,spans=entry.code:match("^~nova%.mixed/([%w._%-]+)/([a-z0-9;]+)/([%d%.,]+) $")
    if not layout or #raw>100 or not utf8.len(entry.text) then return end
    local payload,at={},1
    for span in spans:gmatch("[^,]+") do
        local stop,length,chosen=span:match("^(%d+)%.(%d+)%.([01])$")
        if not stop then return end
        length=tonumber(length)
        local a,b=utf8.offset(entry.text,at),utf8.offset(entry.text,at+length)
        if not a or not b or length<1 then return end
        payload[#payload+1]=stop..":"..chosen..":"..entry.text:sub(a,b-1)
        at=at+length
    end
    if at~=utf8.len(entry.text)+1 then return end
    local parts,signature=parse(table.concat(payload,"\t"),#raw)
    if not parts then return end
    return layout.."\t"..raw,{count=math.min(3,entry.count),parts=parts,signature=signature}
end
local function load(key,force)
    if generation~=store.generation then entries={};checked={};cached=0;generation=store.generation end
    if not force and checked[key] and os.time()-checked[key]<3 then return end
    if not checked[key] then cached=cached+1 end
    if cached>512 then entries={};checked={};cached=1 end
    checked[key]=os.time();entries[key]=nil
    -- An exact input prefix lookup scales with this phrase, not the size of
    -- the user's entire Chinese/English dictionary.
    for _,entry in ipairs(store.query(prefix(key),true)) do
        local found,value=decode(entry)
        if found==key and (not entries[key] or entries[key].count<value.count) then entries[key]=value end
    end
end
function M.migrate()
    local data=store.legacy("nova_mixed_words.txt")
    if not data then return end
    local rows={}
    for line in data:gmatch("[^\r\n]+") do
        local layout,raw,count,payload=line:match("^(%w+)\t([a-z0-9;]+)\t([123])\t(.+)$")
        if layout and #raw<=100 and #rows<512 then
            local parts=parse(payload,#raw)
            if parts then
                local code,text=encode(layout.."\t"..raw,parts)
                rows[#rows+1]={code=code,text=text,count=tonumber(count)}
            end
        end
    end
    store.import("mixed-v1",data,rows)
end

-- Read the final tree at commit time, not a stale list of earlier clicks.
function M.snapshot(ctx,text)
    local raw,offsets=raw_of(ctx),{}
    for n in (ctx:get_property("nova_qp_map") or ""):gmatch("%d+") do offsets[#offsets+1]=tonumber(n) end
    local parts,shown,pos={}, {},0
    for line in (ctx:get_property("nova_tree") or ""):gmatch("[^\n]+") do
        local flags,a,b,_,word=line:match("^([^\t]+)\t(%d+)\t(%d+)\t([^\t]+)\t([^\31\t]*)")
        a,b=tonumber(a),tonumber(b)
        if not a or a~=pos or b<=a or not offsets[a+1] or not offsets[b+1]
            or offsets[b+1]<=offsets[a+1] or word=="" then return end
        parts[#parts+1]={start=offsets[a+1],stop=offsets[b+1],chosen=flags:sub(1,1)=="1",text=word}
        shown[#shown+1]=word;pos=b
    end
    if pos~=#ctx.input or offsets[pos+1]~=#raw or table.concat(shown)~=text then return end
    return parts,raw
end

function M.choices(ctx,text)
    local chosen={}
    if not writable(ctx) then return chosen end
    local parts,raw=M.snapshot(ctx,text)
    for _,part in ipairs(parts or {}) do
        if part.chosen and part.text:lower()==raw:sub(part.start+1,part.stop):lower() then chosen[part.text]=3 end
    end
    local choice=ctx:get_property("nova_literal_choice") or ""
    if choice~="" and text==choice and raw_of(ctx):lower()==choice:lower() then chosen[choice]=3 end
    return chosen
end

function M.record(ctx)
    if not writable(ctx) or ctx:get_property("nova_memory_deleted")=="1" then return end
    local key,raw=key_of(ctx)
    if not key then return end
    local text=ctx:get_commit_text()
    local parts=M.snapshot(ctx,text)
    if not parts then return end
    local payload,selected,han={},false,false
    for _,part in ipairs(parts) do
        selected=selected or part.chosen
        payload[#payload+1]=part.stop..":"..(part.chosen and "1" or "0")..":"..part.text
    end
    if not selected then return end
    for _,cp in utf8.codes(text) do if cp>=0x3400 and cp<=0x9fff then han=true break end end
    load(key,true)
    if not han or not text:find("[A-Za-z]") then
        if entries[key] then store.erase(prefix(key),true);load(key,true) end
        return
    end
    payload=table.concat(payload,"\t")
    local valid,signature=parse(payload,#raw)
    if not valid then return end
    local old=entries[key]
    local count=old and old.signature==signature and math.min(3,old.count+1) or 1
    local code,word=encode(key,valid)
    store.replace(prefix(key),code,word,count)
    load(key,true)
end

function M.recall(ctx,blocks)
    if not enabled(ctx) then return end
    local key=key_of(ctx)
    if not key then return end
    load(key)
    local entry=entries[key]
    if not entry or entry.count<1 then return end
    local offsets={}
    local index=0
    for n in (ctx:get_property("nova_qp_map") or ""):gmatch("%d+") do
        n=tonumber(n);offsets[n]=offsets[n] or index;index=index+1
    end
    local cursor=tonumber(ctx:get_property("nova_cursor"))
    local tree,text={},{}
    for _,part in ipairs(entry.parts) do
        local a,b=offsets[part.start],offsets[part.stop]
        if not a or not b or b<=a then return end
        local flags=part.chosen and "0w" or "0"
        if cursor and a<cursor and cursor<=b then flags=flags.."f" end
        local fields={flags.."a0",a,b,ctx.input:sub(a+1,b),part.text.."\31"}
        for _,block in ipairs(blocks) do
            if block.start==a and block.stop==b then
                if block.text~=part.text then fields[#fields+1]=table.concat({block.text,"",b,a},"\31") end
                for i=6,#block.fields do fields[#fields+1]=block.fields[i] end
            end
        end
        tree[#tree+1]={start=a,stop=b,text=part.text,fields=fields}
        text[#text+1]=part.text
    end
    return table.concat(text),tree
end

function M.remove(ctx)
    if not writable(ctx) then return false end
    local key=key_of(ctx)
    if not key then return false end
    load(key,true)
    if not entries[key] then return false end
    local removed=store.erase(prefix(key),true)
    load(key,true)
    if removed then ctx:set_property("nova_memory_deleted","1") end
    return removed
end
return M
