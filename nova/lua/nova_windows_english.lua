-- Preserve dictionary spelling rather than discarding casing on lookup.
local M = {}
local words
local function load()
    if words then return end
    words={}
    for _,name in ipairs({'en.dict.yaml','en_ext.dict.yaml','en_custom.dict.yaml'}) do
        local file
        for _,dir in ipairs({rime_api.get_user_data_dir(),rime_api.get_shared_data_dir()}) do
            file=io.open(dir..'/en_dicts/'..name,'r')
            if file then break end
        end
        if file then
            local body=false
            for line in file:lines() do
                if not body then body=line:match('^%.%.%.%s*$')~=nil
                elseif line:sub(1,1)~='#' then
                    local text,code=line:match('^([^\t]+)\t([^\t]+)')
                    if text and code:match('^[A-Za-z]+$')
                        and text:gsub('[^A-Za-z]',''):lower()==code:lower() then
                        words[code:lower()]=text
                    end
                end
            end
            file:close()
        end
    end
    -- Names missing from the bundled word lists.
    words.huggingface=words.huggingface or 'Hugging Face'
    words.docker='Docker'
    words.fcitx='fcitx'
end
function M.get(raw) load();return words[raw:lower()] end
-- Four-letter words are also eligible if they cannot form two exact syllables
-- in the active layout (fork's rk, for example). Keep ambiguous make/time out.
function M.embedded(raw, invalid_pair)
    if #raw<5 and not (#raw==4 and invalid_pair) then return end
    local word=M.get(raw)
    -- Do not consume the next Chinese initial as an acronym's plural suffix
    -- (API + svr must remain API + 虽然, rather than APIs + 转).
    if #raw==4 and word~=raw then return end
    return word
end
return M
