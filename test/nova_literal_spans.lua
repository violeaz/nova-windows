package.path=(arg[1] or "nova/lua").."/?.lua;"..package.path
local alts=require("nova_windows_alternatives")
local function block(from,to,text,flags)
    return {start=from,stop=to,text=text,flags=flags,
        fields={flags.."a0",from,to,"",text.."\31"}}
end
local function lookup(code) if code=="fay" then return "FaY" end end
local offsets={0,0,2,2,4,4,5,5,7}
local function query(blocks,raw)
    return alts.focused_literals(blocks,raw or "nifayma",offsets,6,lookup)
end
for _,flags in ipairs({"0f","1f"}) do
    local blocks={block(0,4,"甲乙","0"),block(4,8,"丙丁",flags)}
    local list=query(blocks)
    assert(#list==1 and list[1].text=="FaY" and list[1].from==2 and list[1].to==6)
    assert(alts.literal(blocks,"FaY",2,6,false))
    assert(blocks[2].fields[6]==table.concat({"FaY","e",6,2},"\31"))
    assert(#blocks[1].fields==5)
end
assert(#query({block(0,4,"甲乙","1"),block(4,8,"丙丁","0f")})==0)
assert(#query({block(0,4,"甲乙","0"),block(4,8,"丙丁","0")})==0)
assert(#query({block(0,4,"AB","0"),block(4,8,"丙丁","0f")})==0)
assert(#query({block(0,2,"甲","0"),block(4,8,"丙丁","0f")})==0)
assert(#query({block(0,4,"甲乙","0"),block(4,8,"丙丁","0f")},"niFaYma")==0)
local repeated={block(0,4,"FaY","1"),block(4,8,"甲乙","0"),block(8,12,"丙丁","0f")}
local list=alts.focused_literals(repeated,"faylifayma",{0,0,2,2,3,3,5,5,7,7,8,8,10},10,lookup)
assert(#list==1 and list[1].from==6 and list[1].to==10)
-- Lookup and replacement have no short-word-specific length branch. Exercise
-- the entire accepted range, including acronyms and alphanumeric spellings.
for _,length in ipairs({2,3,4,8,16,32}) do
    local code=("qv"..string.rep("lumen",7)):sub(1,length)
    for _,digits in ipairs({false,true}) do
        local rawword=digits and code:sub(1,-2).."7" or code
        local spelling=code:sub(1,1):upper()..rawword:sub(2)
        local offsets,pos={0},0
        local chunks={"ni"}
        for letter in rawword:gmatch(".") do chunks[#chunks+1]=letter end
        chunks[#chunks+1]="ma"
        for _,chunk in ipairs(chunks) do
            offsets[#offsets+1]=pos;pos=pos+#chunk;offsets[#offsets+1]=pos
        end
        local stop=2+length*2
        local blocks={block(0,4,"甲乙","0"),block(4,stop+2,string.rep("丙",length),"0f")}
        local matches=alts.focused_literals(blocks,"ni"..rawword.."ma",offsets,stop,
            function(key) if key==rawword then return spelling end end)
        assert(#matches==1 and matches[1].text==spelling and matches[1].from==2 and matches[1].to==stop)
        assert(alts.literal(blocks,spelling,2,stop,false))
    end
end
print("PASS manual literal spans: crossing blocks, repeated words, focus, pins and boundaries")
