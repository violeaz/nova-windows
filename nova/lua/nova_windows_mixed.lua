-- Shared English boundaries for double-pinyin conversion and the word tree.
-- The converter supplies its tables, avoiding a require cycle.
local M = {}
local remembered = require("nova_windows_acronyms")
local spelling = require("nova_windows_english")
local acronyms = {
    ai = "AI", api = "API", cpu = "CPU", cuda = "CUDA", fcitx = "fcitx",
    gpu = "GPU", gpt = "GPT", http = "HTTP", https = "HTTPS", ide = "IDE",
    json = "JSON", llm = "LLM", ram = "RAM", sdk = "SDK", sql = "SQL",
    ssd = "SSD", tsf = "TSF", ui = "UI", usb = "USB", url = "URL", vpn = "VPN",
}
M.acronyms = acronyms
local function syllable(tables,name,pair) return tables.sp[name][pair] end
local function pair_kind(code) return code:sub(-1)=="V" and "j" or "s" end
function M.parts(raw, name, tables)
    if #raw > 100 or not raw:match("^[A-Za-z0-9;]+$") then return end
    local paths = { [#raw + 1] = { score = 0, initials = 0, english = false } }
    for i = #raw, 1, -1 do
        local tail = paths[i + 2]
        local pair = syllable(tables, name, raw:sub(i, i + 1))
        if pair and tail then
            paths[i] = { code = tables.code[pair], score = tail.score,
                initials = tail.initials, english = tail.english, next = i + 2 }
        end
        -- Keep abbreviated Chinese around an English word readable as well.
        -- This uses the same initial fallback as the double-pinyin converter.
        local initial=tables.sp_first[name][raw:sub(i,i)]
        if not pair and initial and paths[i+1] then
            tail=paths[i+1]
            paths[i]={code=initial.."V",score=tail.score-0.5,
                initials=tail.initials+1,english=tail.english,next=i+1}
        end
        local number=raw:match("^%d+",i)
        if number and paths[i+#number] then
            tail=paths[i+#number]
            paths[i]={word=number,number=true,score=tail.score,initials=tail.initials,
                english=true,next=i+#number}
        end
        for size = math.min(32,#raw-i+1), 2, -1 do
            local part = raw:sub(i, i + size - 1)
            local lookup=part:lower()
            local invalid_pair=(#part==3 and not syllable(tables,name,part:sub(1,2)))
                or (#part==4 and (not syllable(tables,name,part:sub(1,2))
                    or not syllable(tables,name,part:sub(3,4))))
            -- Only a previously learned whole word claims uppercase input;
            -- otherwise capitals retain their auxiliary-code meaning.
            -- A learned two-letter spelling that is also a complete Chinese
            -- syllable remains contextual in a sentence. Exact mixed phrases
            -- and manual lookup retain the user's confirmed English choice.
            local personal=(#part~=2 or #raw==2 or not syllable(tables,name,lookup)) and remembered.get(lookup)
            local word = personal or (part==lookup and (part ~= "ui" or #raw == 2)
                and (acronyms[part] or spelling.embedded(part,invalid_pair)))
            tail = paths[i + size]
            -- Prefer complete syllable boundaries before rewarding an English
            -- match. An acronym must not consume half a valid Chinese syllable
            -- and leave an extra initial solely to obtain a longer Latin match.
            if word and tail and (not paths[i] or tail.initials < paths[i].initials
                or (tail.initials == paths[i].initials and tail.score + size - 1 > paths[i].score)) then
                paths[i] = { word = word, score = tail.score + size - 1,
                    initials = tail.initials, english = true, next = i + size }
            end
        end
    end
    if not paths[1] or not paths[1].english then return end
    local parts, pos = {}, 1
    while pos <= #raw do
        local part, previous = paths[pos], parts[#parts]
        if part.word then
            parts[#parts + 1] = { word = part.word, number=part.number, start = pos - 1, stop = part.next - 1 }
        elseif previous and previous.code then
            previous.code, previous.stop = previous.code .. part.code, part.next - 1
            previous.units[#previous.units+1]={raw=raw:sub(pos,part.next-1),code=part.code,kind=pair_kind(part.code)}
        else
            parts[#parts + 1] = { code = part.code, start = pos - 1, stop = part.next - 1, units={{raw=raw:sub(pos,part.next-1),code=part.code,kind=pair_kind(part.code)}} }
        end
        pos = part.next
    end
    return parts
end

return M
