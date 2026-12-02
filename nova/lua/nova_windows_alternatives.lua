-- Convert proposed sentences to word-span alternatives in Nova's existing tree.
-- The native review filter scores the complete context but never displays it.
local M = {}
local sep = "\31"
local function chars(text)
    local out={}
    for _,cp in utf8.codes(text) do
        if cp<0x3400 or cp>0x9fff then return end
        out[#out+1]=utf8.char(cp)
    end
    return out
end

function M.add(blocks, original, proposal, input, kind, corrected, automatic)
    local before,after=chars(original),chars(proposal)
    if not before or not after or #before~=#after or #before*2~=#input then return false end
    local first,last
    for i=1,#before do
        if before[i]~=after[i] or (corrected and input:sub(i*2-1,i*2)~=corrected:sub(i*2-1,i*2)) then
            first,last=first or i,i
        end
    end
    if not first or original==proposal then return false end
    local from,to=(first-1)*2,last*2
    local anchor
    for i,block in ipairs(blocks) do
        if block.stop>from and block.start<to then
            if block.flags:sub(1,1)=="1" or block.text:find("[A-Za-z]") then return false end
            first=math.min(first,block.start//2+1);last=math.max(last,block.stop//2)
            anchor=anchor or i
            if block.flags:find("f",1,true) then anchor=i end
        end
    end
    if not anchor or last-first+1>4 then return false end
    from,to=(first-1)*2,last*2
    return M.push(blocks[anchor],table.concat(after,"",first,last),from,to,kind,corrected,automatic)
end

-- A literal replaces only its own aligned spelling, never redecodes the prefix.
function M.literal(blocks,text,from,to,automatic)
    if not from or not to or to<=from then return false end
    local anchor,pos=nil,from
    for i,block in ipairs(blocks) do
        if block.stop>from and block.start<to then
            if block.flags:sub(1,1)=="1" or block.text:find("[A-Za-z]")
                or utf8.len(block.text)*2~=block.stop-block.start
                or (math.max(from,block.start)-block.start)%2~=0
                or (math.min(to,block.stop)-block.start)%2~=0
                or math.max(from,block.start)~=pos then return false end
            pos=math.min(to,block.stop)
            anchor=anchor or i
            if block.flags:find("f",1,true) then anchor=i end
        end
    end
    if not anchor or pos~=to then return false end
    return M.push(blocks[anchor],text,from,to,"e",nil,automatic)
end

function M.push(block,text,from,to,kind,corrected,automatic)
    if automatic==false and not block.flags:find("f",1,true) then return false end
    for i=6,#block.fields do
        local word,_,b,a=block.fields[i]:match("^([^\31]*)\31([^\31]*)\31(%d+)\31?(%d*)")
        if word==text and tonumber(b)==to and (tonumber(a) or block.start)==from then return false end
    end
    local fields={text,kind,to,from}
    if corrected then fields[5]=corrected end
    if kind=="e" and block.flags:find("f",1,true) then table.insert(block.fields,6,table.concat(fields,sep))
    else block.fields[#block.fields+1]=table.concat(fields,sep) end
    if not block.flags:find("o",1,true) then
        block.fields[1]=block.fields[1]:gsub("a","oa",1);block.flags=block.flags.."o"
    end
    return true
end

function M.serialize(blocks)
    local lines={};for _,block in ipairs(blocks) do lines[#lines+1]=table.concat(block.fields,"\t") end
    return table.concat(lines,"\n")
end
return M
