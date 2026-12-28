-- A crate somewhere near the players. Whoever stays next to it for ten seconds may choose what is in it.
local LOOT = { "Med_Medkit", "Melee_Sledge", "Rifle_MC15" }
local HOLD = 10
local drop = nil

local function Clear()
    if drop then
        drop.zone:Remove()
        drop.crate:Remove()
        drop.light:Remove()
        drop.sign:Remove()
        Cancel(drop.timer)
        drop = nil
    end
end

local function Open(player)
    Clear()
    local items, titles = {}, {}
    for _, name in LOOT do
        local item = FindItem(name)
        if item then
            table.insert(items, item)
            table.insert(titles, GetItemTitle(item))
        end
    end
    player:ShowMenu("Supply drop", titles, function(choice)
        if choice then
            player:Give(items[choice])
        end
    end)
    Everyone:ShowMessage(`{player.name} opened the supply drop`)
end

local function Land(near)
    Clear()
    local at = GetRandomPoint(near:GetOrigin(), 2500)
    if not at then
        return false
    end
    drop = {
        crate = CreateBox(at + Vector(0, 0, 40), Vector(80, 80, 80), "plain"),
        light = CreateLight(at + Vector(0, 0, 200), "ff6633", 8000, 900),
        sign = CreateText("SUPPLY DROP", at + Vector(0, 0, 130), Vector(), "ffcc66", 30),
        zone = CreateZone(at + Vector(0, 0, 90), 300),
        held = 0,
    }
    drop.timer = Every(1, function()
        local player = drop.zone:GetPlayers()[1]
        drop.held = if player then drop.held + 1 else 0
        drop.sign:SetText(if player then tostring(HOLD - drop.held) else "SUPPLY DROP")
        if player and drop.held >= HOLD then
            Open(player)
        end
    end)
    Everyone:ShowMessage("Supply drop")
    return true
end

AddAdminCommand("drop", function(player)
    if not Land(player) then
        player:Print("No room here")
    end
end, "Send a supply drop")

Every(300, function()
    local all = {}
    for _, p in GetPlayers() do
        if p:IsAlive() then
            table.insert(all, p)
        end
    end
    if #all > 0 and not drop then
        Land(Choose(all))
    end
end)
