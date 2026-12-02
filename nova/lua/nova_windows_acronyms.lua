-- Personal casing memory. Only text committed through this IME is observed.
local M = {}
local counts, checked, by_raw = {}, nil, {}
local function path() return rime_api.get_user_data_dir() .. "/nova_acronyms.txt" end
local function valid(word) return #word >= 2 and #word <= 8 and word:match("^[A-Z]+$") end
local function load(force)
    if not force and checked and os.time()-checked < 3 then return end
    checked=os.time()
    local file=io.open(path(),"r")
    if not file and os.rename(path()..".bak",path()) then file=io.open(path(),"r") end
    counts={};by_raw={}
    if not file then return end
    local n=0
    for line in file:lines() do
        local word,count=line:match("^([A-Za-z]+)\t(%d+)$")
        if word and #word>=2 and #word<=32 and n<1024 then
            counts[word]=math.min(3,tonumber(count));n=n+1
            if counts[word]==3 then by_raw[word:lower()]=word end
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
function M.record(ctx)
    if not ctx:get_option("english") or ctx:get_option("ascii_mode")
        or ctx:get_property("nova_cloud_private")=="1" then return end
    load(true)
    local seen,dirty={},false
    local size=0
    for _ in pairs(counts) do size=size+1 end
    for word in ctx:get_commit_text():gmatch("[A-Za-z0-9_]+") do
        if valid(word) and not seen[word] and (counts[word] or size<1024) then
            seen[word]=true
            if not counts[word] then size=size+1 end
            local n=counts[word] or 0
            if n<3 then counts[word]=n+1;dirty=true end
        end
    end
    local accepted={}
    for word in (ctx:get_property("nova_latin_pick") or ""):gmatch("[A-Za-z]+") do accepted[word]=true end
    for word in ctx:get_commit_text():gmatch("[A-Za-z0-9_]+") do
        if accepted[word] and #word<=32 and (counts[word] or size<1024) then
            if not counts[word] then size=size+1 end
            counts[word]=3;by_raw[word:lower()]=word;dirty=true
        end
    end
    ctx:set_property("nova_latin_pick", "")
    if dirty then
        for word,count in pairs(counts) do if count==3 then by_raw[word:lower()]=word end end
        save()
    end
end
return M
