-- Keep all three kinds of personal words in nova.userdb. Separate prefixes
-- preserve existing phonetic/auxiliary records without enabling auto-learning.
local M={generation=0,literal="~nova.literal/",mixed="~nova.mixed/"}
local handles,active={},nil
function M.private(ctx)
    return ctx:get_property("nova_input_private")=="1" or ctx:get_property("nova_cloud_private")=="1"
        or ctx:get_property("nova_learn_off")=="1"
end
function M.attach(env)
    local ok,memory=pcall(Memory,env.engine,env.engine.schema,"nova_windows_userdict")
    if ok and memory then
        handles[env]=memory
        M.generation=M.generation+1
    else
        log.error("nova_windows_userdict: cannot open nova.userdb")
    end
    active=handles[env]
end
function M.activate(env) active=handles[env] end
function M.detach(env)
    local old=handles[env];handles[env]=nil
    if active==old then active=select(2,next(handles)) end
    M.generation=M.generation+1
end
function M.query(code,predictive)
    local out={}
    if active and active:user_lookup(code,predictive or false) then
        for entry in active:iter_user() do
            out[#out+1]={code=entry.custom_code,text=entry.text,count=entry.commit_count}
        end
    end
    return out
end
local function write(code,text,count)
    if not active then return false end
    local entry=DictEntry();entry.custom_code=code;entry.text=text
    return active:update_userdict(entry,count,"")
end
local function finish()
    if not active:finish_session() then active:discard_session();return false end
    M.generation=M.generation+1
    return true
end
function M.add(code,text,count)
    if not active or not active:start_session() then return false end
    if not write(code,text,count) then active:discard_session();return false end
    return finish()
end
function M.erase(code,predictive)
    local entries=M.query(code,predictive)
    if #entries==0 or not active:start_session() then return false end
    for _,entry in ipairs(entries) do
        if not write(entry.code,entry.text,-1) then active:discard_session();return false end
    end
    return finish()
end
function M.replace(prefix,code,text,count)
    if not active or not active:start_session() then return false end
    local existing=0
    for _,entry in ipairs(M.query(prefix,true)) do
        if entry.code==code and entry.text==text then existing=entry.count
        elseif not write(entry.code,entry.text,-1) then active:discard_session();return false end
    end
    if existing<count and not write(code,text,count-existing) then active:discard_session();return false end
    return finish()
end
function M.legacy(name)
    local file=io.open(rime_api.get_user_data_dir().."/"..name,"r")
    if not file then return end
    local data=file:read(1024*1024+1);file:close()
    if not data or #data>1024*1024 then return end
    return data
end
-- Import each unchanged legacy snapshot once. Original files remain backups;
-- deleting a migrated entry must not resurrect it on the next engine start.
function M.import(kind,data,rows)
    if not active or not data then return false end
    local hash=2166136261
    for i=1,#data do hash=((hash~data:byte(i))*16777619)&0xffffffff end
    local marker="~nova.meta/"..kind.."/"..string.format("%08x-%d",hash,#data)
    if #M.query(marker,false)>0 then return true end
    if not active:start_session() then return false end
    for _,entry in ipairs(rows) do
        local found=0
        for _,old in ipairs(M.query(entry.code:gsub(" $",""),false)) do
            if old.code==entry.code and old.text==entry.text then found=old.count break end
        end
        if found<entry.count and not write(entry.code,entry.text,entry.count-found) then
            active:discard_session();return false
        end
    end
    if not write(marker.." ",kind,1) then active:discard_session();return false end
    return finish()
end

-- Keep nova_learned's ordering, rejection policy and nova_undo snapshots.
-- The translator's automatic learning stays off. The custom code carries the
-- metadata so the dictionary text remains the actual, user-visible word.
local prefix,marker="~nova.learned/","~nova.meta/learned-v1"
local function learned_code(entry)
    return string.format("%s%s/%d/%d/%d/%d ",prefix,entry.code,entry.time,
        entry.rejected and 1 or 0,entry.picks or 1,entry.serial)
end

function M.learned_table(format)
    local file={entries={}}
    local saved,serial,checked,ready={},0,nil,false
    local function parse(line)
        local e=format.parse(line)
        if not e or not math.tointeger(e.time) or not math.tointeger(e.picks) then return end
        return e
    end
    local function decode(row)
        local code,time,rejected,picks,order=row.code:match("^~nova%.learned/(%l+)/(%d+)/([01])/(%d+)/(%d+) $")
        if not order or #order>16 then return end
        local entry=parse(table.concat({code,row.text,time,rejected,picks},"\t"))
        if entry then
            entry.serial=tonumber(order)
            return entry
        end
    end
    function file:migrated()
        if not ready and active then ready=#M.query(marker,false)>0 end
        return ready or not active
    end
    function file:load(force,rollback)
        if not active then return false end
        local now=os.time()
        if not force and checked and now-checked<format.check_seconds then return false end
        checked=now
        local entries,index={},{}
        local changed=false
        for _,row in ipairs(M.query(prefix,true)) do
            local entry=decode(row)
            if entry then
                serial=math.max(serial,entry.serial)
                index[entry.key]=row
                if not saved[entry.key] or saved[entry.key].code~=row.code then changed=true end
                entries[#entries+1]=entry
            end
        end
        if not rollback and not self:migrated() then
            -- Use the newest valid entry per key. Never modify the original
            -- text backup, even after the user deletes a migrated word.
            local legacy=M.legacy(format.name) or M.legacy(format.name..".bak")
            if legacy then
                for line in legacy:gmatch("[^\r\n]+") do
                    local e=parse(line)
                    if e and not index[e.key] then
                        serial=serial+1
                        e.serial=serial
                        entries[#entries+1]=e
                    end
                end
                local keep,unique={},{}
                for i=#entries,1,-1 do
                    local e=entries[i]
                    if not keep[e.key] then unique[#unique+1]=e;keep[e.key]=true end
                end
                entries=unique
            end
            changed=true
        end
        if not changed and #entries==#self.entries then return false end
        table.sort(entries,function(a,b) return a.serial<b.serial end)
        self.entries,saved=entries,index
        if not rollback and not ready and #entries>0 then self:save() end
        return true
    end
    function file:save()
        if not active or not active:start_session() then checked=nil;return false end
        local index={}
        local function failed()
            active:discard_session()
            checked=nil
            -- Force an index rebuild even when the number of entries did not change.
            self.entries={}
            saved={}
            self:load(true,true)
            return false
        end
        while #self.entries>format.max_entries do table.remove(self.entries,1) end
        for _,entry in ipairs(self.entries) do
            if not entry.serial then
                local old=saved[entry.key]
                if old and entry.rejected then entry.serial=decode(old).serial
                else serial=serial+1;entry.serial=serial end
            end
            index[entry.key]={code=learned_code(entry),text=entry.text}
        end
        for key,old in pairs(saved) do
            if (not index[key] or index[key].code~=old.code) and not write(old.code,old.text,-1) then return failed() end
        end
        for key,row in pairs(index) do
            if (not saved[key] or saved[key].code~=row.code) and not write(row.code,row.text,1) then return failed() end
        end
        if not ready and not write(marker.." ","learned-v1",1) then return failed() end
        if not active:finish_session() then return failed() end
        ready,saved,checked=true,index,os.time()
        return true
    end
    return file
end
return M
