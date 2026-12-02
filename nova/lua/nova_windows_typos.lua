-- Bounded one-edit hypotheses. Inspired by CyIME's distance-based neighbor
-- graph and exact-input-first policy; physical Windows QWERTY geometry here.
local M = {}
local graph = {}
local positions = {}
for row, keys in ipairs({"qwertyuiop", "asdfghjkl;", "zxcvbnm"}) do
    local offset = ({0, 0.25, 0.75})[row]
    for col=1,#keys do positions[keys:sub(col,col)]={col+offset,row} end
end
for key, pos in pairs(positions) do
    local near={}
    for other, at in pairs(positions) do
        local distance=((pos[1]-at[1])^2+(pos[2]-at[2])^2)^0.5
        if key~=other and distance<=1.3 then near[#near+1]={key=other,cost=distance} end
    end
    table.sort(near,function(a,b) if a.cost~=b.cost then return a.cost<b.cost end return a.key<b.key end)
    graph[key]=near
end

function M.query(env, raw, layout, neighbor, transpose)
    if (not neighbor and not transpose) or #raw<2 or #raw>16 or #raw%2~=0
        or not raw:match("^[a-z;]+$") then return {} end
    local cache=raw..":"..layout..":"..tostring(neighbor)..":"..tostring(transpose)
    if env.typo_key==cache then return env.typo_results end
    local tables=require("nova_quanpin")._load()
    local hypotheses, seen={},{}
    local function add(text,cost,kind)
        if text==raw or seen[text] then return end
        local codes={}
        for at=1,#text,2 do
            local syllable=tables.sp[layout][text:sub(at,at+1)]
            if not syllable then return end
            codes[#codes+1]=tables.code[syllable]
        end
        seen[text]=true
        hypotheses[#hypotheses+1]={raw=text,code=table.concat(codes),cost=cost,kind=kind}
    end
    if transpose then
        for at=1,#raw-1 do
            add(raw:sub(1,at-1)..raw:sub(at+1,at+1)..raw:sub(at,at)..raw:sub(at+2),1,"s")
        end
    end
    if neighbor then
        for at=1,#raw do for _,near in ipairs(graph[raw:sub(at,at)] or {}) do
            add(raw:sub(1,at-1)..near.key..raw:sub(at+1),near.cost,"n")
        end end
    end
    table.sort(hypotheses,function(a,b) if a.cost~=b.cost then return a.cost<b.cost end return a.raw<b.raw end)
    local result, words={},{}
    for index,hyp in ipairs(hypotheses) do
        if index>64 then break end
        local seg=Segment(0,#hyp.code);seg.tags=Set{"abc"}
        local translation=env.translator:query(hyp.code,seg)
        local count=0
        if translation then for cand in translation:iter() do
            count=count+1
            if count>3 then break end
            if cand._end==#hyp.code and utf8.len(cand.text)==#hyp.code//2 and not cand.text:find("[A-Za-z]") then
                local score=cand.quality-hyp.cost
                if not words[cand.text] or words[cand.text].score<score then
                    words[cand.text]={text=cand.text,code=hyp.code,kind=hyp.kind,score=score}
                end
            end
        end end
    end
    for _,word in pairs(words) do result[#result+1]=word end
    table.sort(result,function(a,b) if a.score~=b.score then return a.score>b.score end return a.text<b.text end)
    -- Let the context scorer see more than the first dictionary guesses; it
    -- keeps at most four offers after comparing them with the exact input.
    while #result>12 do table.remove(result) end
    env.typo_key,env.typo_results=cache,result
    return result
end
return M
