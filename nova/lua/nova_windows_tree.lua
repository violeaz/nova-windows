local function parse_tree(tree)
    local blocks = {}
    for line in tree:gmatch("[^\n]+") do
        local fields = {}
        for field in line:gmatch("[^\t]+") do fields[#fields + 1] = field end
        if not fields[5] then return {} end
        local start, stop = tonumber(fields[2]), tonumber(fields[3])
        if not start or not stop or stop <= start then return {} end
        blocks[#blocks + 1] = {
            fields = fields, flags = fields[1]:match("^[^a]*"),
            start = start, stop = stop, text = fields[5]:match("^[^\31]*"),
        }
    end
    return blocks
end

return { parse_tree=parse_tree }
