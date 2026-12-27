-- Personal spelling memory, shared by literal Enter input and chosen acronyms.
local M = {}
local store=require("nova_windows_userdict")
local counts, checked, by_raw, generation = {}, nil, {}, -1
local function valid(word)
    return #word>=2 and #word<=32 and word:match("^[A-Za-z0-9]+$") and word:find("[A-Za-z]")
end
local function acronym(word) return #word>=2 and #word<=8 and word:match("^[A-Z]+$") end
local function load(force)
    if not force and generation==store.generation and checked and os.time()-checked<3 then return end
    checked=os.time();generation=store.generation;counts={};by_raw={}
    for _,entry in ipairs(store.query(store.literal,true)) do
        local raw=entry.code:match("^~nova%.literal/([a-z0-9]+) $")
        if raw and valid(entry.text) and entry.text:lower()==raw then
            counts[entry.text]=math.min(3,entry.count)
            if entry.count>=3 and not by_raw[raw] then by_raw[raw]=entry.text end
        end
    end
end
function M.migrate()
    local data=store.legacy("nova_acronyms.txt")
    if not data then return end
    local rows={}
    for line in data:gmatch("[^\r\n]+") do
        local word,count=line:match("^([A-Za-z0-9]+)\t(%d+)$")
        if word and valid(word) and tonumber(count)>0 and #rows<1024 then
            rows[#rows+1]={code=store.literal..word:lower().." ",text=word,count=math.min(3,tonumber(count))}
        end
    end
    store.import("literal-v1",data,rows)
end
function M.get(raw)
    load()
    return by_raw[raw:lower()]
end
local function enabled(ctx)
    return ctx:get_option("english") and not ctx:get_option("ascii_mode")
        and not store.private(ctx)
end
-- Observe the initiating key; a notifier only learns it if the committed text
-- is exactly the original input. Navigation, selection and cancellation cannot
-- turn a decoded Chinese candidate into a literal spelling observation.
function M.prepare(key,ctx)
    if key:release() then return end
    ctx:set_property("nova_literal_choice", "")
    if not ctx:is_composing() then ctx:set_property("nova_memory_deleted", "") end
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
    local seen={}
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
            local count=chosen==3 and 3 or math.min(3,(counts[word] or 0)+1)
            if store.add(store.literal..raw.." ",word,count-(counts[word] or 0)) then
                counts[word]=count
                if count==3 then by_raw[raw]=word end
            end
        end
    end
end
function M.record_literal(ctx,text)
    ctx:set_property("nova_literal_enter","")
    record(ctx,text,true)
end
function M.record(ctx)
    local text=ctx:get_commit_text()
    local literal=text~="" and text==ctx:get_property("nova_literal_enter")
    ctx:set_property("nova_literal_enter","")
    local accepted=require("nova_windows_memory").choices(ctx,text)
    record(ctx,text,literal,accepted)
    ctx:set_property("nova_literal_choice", "")
end
function M.remove(ctx,word)
    if not enabled(ctx) or not valid(word) then return false end
    local changed=store.erase(store.literal..word:lower(),false)
    if changed then load(true) end
    return changed
end
return M
