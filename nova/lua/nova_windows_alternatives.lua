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
            if (block.flags:sub(1,1)=="1" and not (automatic==false and block.flags:find("f",1,true)))
                or block.text:find("[A-Za-z]")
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

-- A manually requested spelling may cross decoded word boundaries. Only
-- aligned Chinese spans can participate; other pinned words are barriers.
function M.focused_literals(blocks,raw,offsets,cursor,lookup)
    local focus,units=nil,{}
    for _,block in ipairs(blocks) do
        local focused=block.flags:find("f",1,true)
        if focused then focus=block end
        if (block.flags:sub(1,1)~="1" or focused) and chars(block.text)
            and utf8.len(block.text)*2==block.stop-block.start then
            for at=block.start,block.stop-2,2 do units[#units+1]={at,at+2} end
        end
    end
    if not focus then return {} end
    cursor=cursor or focus.stop
    local found,known={},{}
    for i,unit in ipairs(units) do
        local from,a=unit[1],offsets[unit[1]+1]
        if a and from<focus.stop then
            for j=i,#units do
                if j>i and units[j-1][2]~=units[j][1] then break end
                local to=units[j][2]
                local b=offsets[to+1]
                if not b or b-a>32 then break end
                if to>focus.start and b-a>=2 then
                    local code=raw:sub(a+1,b)
                    if code:match("^[a-z0-9]+$") then
                        if known[code]==nil then known[code]=lookup(code) or false end
                        local word=known[code]
                        if word then
                            local rank=from==focus.start and to==focus.stop and 0
                                or to==cursor and 1 or from<cursor and to>=cursor and 2 or 3
                            found[#found+1]={text=word,from=from,to=to,rank=rank,
                                distance=math.abs(from-focus.start)+math.abs(to-focus.stop)}
                        end
                    end
                end
            end
        end
    end
    table.sort(found,function(a,b)
        if a.rank~=b.rank then return a.rank<b.rank end
        if a.distance~=b.distance then return a.distance<b.distance end
        if a.to-a.from~=b.to-b.from then return a.to-a.from>b.to-b.from end
        return a.from<b.from
    end)
    while #found>4 do table.remove(found) end
    return found
end

-- Add spellings to the full list before Nova saves it for arrow cycling and
-- slices it into pages. Never insert into an already numbered focus page.
function M.with_literals(ctx,blocks,focus,tokens,offsets,all)
    if not ctx:get_option("english") or ctx:get_option("quanpin")
        or ctx:get_property("nova_layout_type")=="table" then return all end
    local raw=ctx:get_property("nova_qp_raw") or ""
    if raw=="" then return all end
    local mapped,tree={},{}
    for n in (ctx:get_property("nova_qp_map") or ""):gmatch("%d+") do mapped[#mapped+1]=tonumber(n) end
    for i,block in ipairs(blocks) do
        tree[i]={start=offsets[block.first],stop=offsets[block.last]+#tokens[block.last],
            text=block.text,flags=(block.pinned and "1" or "0")..(i==focus and "f" or "")}
    end
    local remembered=require("nova_windows_acronyms")
    local acronyms=require("nova_windows_mixed").acronyms
    local spelling=require("nova_windows_english")
    local literals=M.focused_literals(tree,raw,mapped,tonumber(ctx:get_property("nova_cursor")),function(code)
        return remembered.get(code) or acronyms[code] or spelling.get(code)
    end)
    if #literals==0 then return all end
    local merged,seen={},{}
    local function add(alt)
        local key=(alt.from or tree[focus].start)..":"..alt.to..":"..alt.text
        if not seen[key] then merged[#merged+1]=alt;seen[key]=true end
    end
    for _,alt in ipairs(literals) do
        alt.share="e"
        add(alt)
    end
    for _,alt in ipairs(all) do add(alt) end
    return merged
end

-- The focused page may have been reordered by the model or extended by
-- plugins. Snapshot the final page and splice it into the decoder's list.
-- Keep approved corrections and full-pinyin rewrites with their input codes.
function M.cycle_line(alt,from)
    local suffix=""
    if alt.code then
        suffix=sep..(alt.correction and "c" or "r")..sep..alt.code
    end
    return string.format("%d:%d:%s%s\n",alt.from or from,alt.to,alt.text,suffix)
end

function M.cycle_index(ctx)
    local index,signature=(ctx:get_property("nova_cycle") or ""):match("^(%d+):(.*)$")
    local cursor=tonumber(ctx:get_property("nova_cursor") or "")
    if cursor and signature==cursor..":"..ctx.input then return tonumber(index) end
end

function M.cycle_list(ctx)
    local list={}
    for a,b,value in (ctx:get_property("nova_cycle_alts") or ""):gmatch("(%d+):(%d+):([^\n]*)\n") do
        local text,mark,code=value:match("^(.-)\31([cr])\31([a-z;]+)$")
        -- The native review already approved these items. Re-scoring the
        -- chosen item against itself would drop it and shift all labels.
        list[#list+1]={from=tonumber(a),to=tonumber(b),text=text or value,
            share=mark,code=code,correction=mark=="c"}
    end
    return list
end

function M.cycle_start(ctx,block,step)
    local visible,seen={},{}
    for _,alt in ipairs(block.alts) do
        if not alt.to or not alt.text then return "",0 end
        local line=M.cycle_line(alt,block.from)
        visible[#visible+1]=line
        seen[line]=true
    end
    if #visible==0 then return "",0 end
    local size=require("nova_sentences").page_size
    local offset=(block.page-1)*size
    local before,after={},{}
    -- A replacement tree with no page marker owns just its visible choices.
    local saved=block.paged and ctx:get_property("nova_focus_alts") or ""
    for line in saved:gmatch("[^\n]+\n") do
        if not seen[line] then
            local group=#before<offset and before or after
            group[#group+1]=line
        end
    end
    -- A hook may append labels 7-9. Keep them on their original page.
    ctx:set_property("nova_cycle_page",(block.page-1) .. ":" .. math.max(0,#visible-size))
    local start=#before
    if start>0 and step<0 then start=start+1 end
    return table.concat(before)..table.concat(visible)..table.concat(after),start
end

-- Zero-based pages, one-based indices. Manual paging while a word is
-- selected changes the view without committing a different alternative.
function M.cycle_page(ctx,count,current,requested)
    local size=require("nova_sentences").page_size
    local extended,extra=0,0
    if current then
        local p,n=(ctx:get_property("nova_cycle_page") or ""):match("^(%d+):(%d+)$")
        extended,extra=tonumber(p) or 0,tonumber(n) or 0
    end
    local pages=math.max(1,math.ceil((count-extra)/size))
    local index=math.max(0,(current or 0)-1)
    if index>=extended*size then index=math.max(extended*size,index-extra) end
    local page=math.min(requested or index//size,pages-1)
    local offset=page*size+(page>extended and extra or 0)
    local last=math.min(count,offset+size+(page==extended and extra or 0))
    return page,pages,offset,last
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
