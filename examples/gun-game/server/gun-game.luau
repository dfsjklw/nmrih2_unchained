-- Every few kills take your weapon and give you the next one. First through the whole ladder wins.
local ladder = {}
for _, name in require("ladder") do
    local item = FindItem(name)
    if item then
        table.insert(ladder, item)
    else
        Log("no item called " .. name)
    end
end

local function Show(player)
    local d = player.data
    player:SetHudBox("back", 0.5, 0.08, 460, 56, "0a0303", 0.7)
    player:SetHudText("level", `{d.level}/{#ladder}   {GetItemTitle(ladder[d.level])}   {d.kills}/{GetSetting("Kills")}`, 0.5, 0.08, 1.2, "ffcc66")
end

local function Arm(player)
    player:ClearItems()
    player:Give(ladder[player.data.level])
    After(1, function()
        local ammo = player:IsConnected() and player:GetAmmoType()
        if ammo then
            player:GiveAmmo(ammo, 90)
        end
    end)
    Show(player)
end

local function Start(player)
    player.data.level = 1
    player.data.kills = 0
    if player:IsAlive() then
        Arm(player)
    end
end

On("player_spawn", function(e)
    local player = e.player
    if not player.data.level then
        player.data.level, player.data.kills = 1, 0
    end
    After(2, function()
        if player:IsConnected() and player:IsAlive() then
            Arm(player)
        end
    end)
end)

On("zombie_death", function(e)
    local player = e.attacker
    if not player or not IsPlayer(player) or not player.data.level then
        return
    end
    local d = player.data
    d.kills += 1
    if d.kills < GetSetting("Kills") then
        Show(player)
        return
    end
    d.kills = 0
    d.level += 1
    if d.level <= #ladder then
        Arm(player)
        return
    end
    Everyone:ShowMessage(`{player.name} wins`, 5, "ffcc66")
    for _, p in GetPlayers() do
        Start(p)
    end
end)

AddAdminCommand("gungame", function()
    for _, p in GetPlayers() do
        Start(p)
    end
end, "Start Gun Game again")
