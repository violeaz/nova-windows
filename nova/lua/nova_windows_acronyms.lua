-- Personal spelling memory, shared by literal Enter input and chosen acronyms.
local M = {}
local counts, checked, by_raw = {}, nil, {}
local function path() return rime_api.get_user_data_dir() .. "/nova_acronyms.txt" end
local function valid(word)
    return #word>=2 and #word<=32 and word:match("^[A-Za-z0-9]+$") and word:find("[A-Za-z]")
end
local function acronym(word) return #word>=2 and #word<=8 and word:match("^[A-Z]+$") end
local function load(force)
    if not force and checked and os.time()-checked < 3 then return end
    checked=os.time()
    local file=io.open(path(),"r")
    if not file and os.rename(path()..".bak",path()) then file=io.open(path(),"r") end
    counts={};by_raw={}
    if not file then return end
    local n=0
    for line in file:lines() do
        local word,count=line:match("^([A-Za-z0-9]+)\t(%d+)$")
        if word and valid(word) and n<1024 then
            counts[word]=math.min(3,tonumber(count));n=n+1
            if counts[word]==3 and not by_raw[word:lower()] then by_raw[word:lower()]=word end
        end
    end
    file:close()
end
local function save()
    local keys={}
    for word in pairs(counts) do keys[#keys+1]=word end
    table.sort(keys)
    local tmp=path()..".tmp"
    local file=io.open(tmp,"w")
    if not file then return end
    for _,word in ipairs(keys) do file:write(word,"\t",counts[word],"\n") end
    file:close()
    if not os.rename(tmp,path()) then
        os.remove(path()..".bak")
        if not os.rename(path(),path()..".bak") then os.remove(tmp) return end
        if not os.rename(tmp,path()) then os.rename(path()..".bak",path()) return end
        os.remove(path()..".bak")
    end
end
function M.get(raw)
    load()
    return by_raw[raw:lower()]
end
local function enabled(ctx)
    return ctx:get_option("english") and not ctx:get_option("ascii_mode")
        and ctx:get_property("nova_cloud_private")~="1"
end
-- Observe the initiating key; a notifier only learns it if the committed text
-- is exactly the original input. Navigation, selection and cancellation cannot
-- turn a decoded Chinese candidate into a literal spelling observation.
function M.prepare(key,ctx)
    if key:release() then return end
    local raw=""
    if (key.keycode==0xff0d or key.keycode==0xff8d) and not key:ctrl()
        and not key:alt() and not key:super() and enabled(ctx) and ctx:is_composing() then
        raw=ctx:get_property("nova_qp_raw") or ""
        if raw=="" then raw=ctx.input end
        if not valid(raw) then raw="" end
    end
    ctx:set_property("nova_literal_enter",raw)
end
local function record(ctx,text,literal,accepted)
    if not enabled(ctx) then return end
    load(true)
    local seen,dirty={},false
    local size=0
    for _ in pairs(counts) do size=size+1 end
    for word in text:gmatch("[A-Za-z0-9_]+") do
        local raw=word:lower()
        local chosen=accepted and accepted[word]
        local eligible=acronym(word) or chosen or (literal and valid(word)
            and not require("nova_windows_english").get(raw))
        if eligible and valid(word) and not by_raw[raw] and not seen[word]
            and (counts[word] or size<1024) then
            seen[word]=true
            if not counts[word] then size=size+1 end
            counts[word]=chosen and 3 or math.min(3,(counts[word] or 0)+1)
            if counts[word]==3 then by_raw[raw]=word end
            dirty=true
        end
    end
    if dirty then save() end
end
function M.record_literal(ctx,text)
    ctx:set_property("nova_literal_enter","")
    record(ctx,text,true)
end
function M.record(ctx)
    local text=ctx:get_commit_text()
    local literal=text~="" and text==ctx:get_property("nova_literal_enter")
    ctx:set_property("nova_literal_enter","")
    local accepted={}
    for word in (ctx:get_property("nova_latin_pick") or ""):gmatch("[A-Za-z0-9]+") do accepted[word]=true end
    ctx:set_property("nova_latin_pick", "")
    record(ctx,text,literal,accepted)
end
return M
