-- !arena: a flat 1 km arena high above the level, with bhop blocks, long jumps and pillars. again to return to its
-- start
local at = nil
local function Block(x, y, top, w, d, h, look)
    return CreateBox(at + Vector(x, y, top - h / 2), Vector(w, d, h), look)
end
local function Build(from)
    at = from + Vector(0, 0, 30000)
    if not Block(0, 0, 0, 100000, 100000, 200, "grid") then
        at = nil
        return false
    end
    local x = 1500
    for i = 0, 19 do
        Block(x, -2000, 60, 200, 200, 60)
        x += 330 + i * 15
    end -- each gap a little longer
    for i = 0, 9 do
        local gap, y = 300 + i * 50, 2000 + i * 500
        Block(1500, y, 60, 800, 300, 60)
        Block(2300 + gap, y, 60, 800, 300, 60)
    end
    for i = -4, 4 do
        for j = -4, 4 do
            if i ~= 0 or j ~= 0 then
                Block(i * 10000, j * 10000, 2000, 300, 300, 2000, "grid")
            end
        end
    end
    return true
end
AddAdminCommand("arena", function(player)
    local from = player:GetOrigin()
    if not from or (not at and not Build(from)) then
        player:Print("Could not build the arena")
        return
    end
    player:SetOrigin(at + Vector(0, 0, 150))
    player:SetVelocity(Vector())
end, "Build the arena and go there")
