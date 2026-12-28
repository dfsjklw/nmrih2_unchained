-- A tour of what server scripts can do. Type !demo in chat for the commands. Edit or delete anything here; !reload
-- applies changes.

local data = LoadData() -- this script's own saved table, kept between maps
local checkpoints = {} -- player id -> Vector
local running = {} -- player id -> true during a timed !run

local function Remember(key, value)
    data[key] = value
    SaveData(data)
end
local function Number(text, normal, least, most)
    return Clamp(tonumber(text) or normal, least, most)
end

-- ---- events ----
On("map_start", function()
    Log("showcase running on " .. GetMap())
end)

On("player_connect", function(e)
    local key = "visits " .. e.player.steamid
    Remember(key, (data[key] or 0) + 1)
    e.player:Print(`Visit #{data[key]}. Type !demo`)
end)
On("player_disconnect", function(e)
    if not e.player then
        return
    end
    checkpoints[e.player.id] = nil
    running[e.player.id] = nil
end)
On("player_say", function(e)
    if string.lower(e.text) == "gg" then
        PrintToAll(e.player.name .. " says good game!")
    end
    return false -- true would hide the line from everybody
end)

-- ---- commands ----
AddCommand("demo", function(player)
    player:Print("!info  !cp  !tp  !up [cm]  !run [seconds]  !best  !kills  !leap  !look")
    if player.admin then
        player:Print(
            "Admin: !lowgrav [seconds]  !countdown [seconds]  !horde [how many] [kind]  !wipe  !vampire  !doors  !lamp"
        )
    end
end)

AddCommand("info", function(player)
    player:Print(`{GetMap()}, {#GetPlayers()} playing, gravity {GetSetting("sv_gravity")}`)
end)

-- Checkpoints
AddCommand("cp", function(player)
    local at = player:GetOrigin()
    if not at then
        return
    end
    checkpoints[player.id] = at
    player:Print(`Checkpoint at {at}`)
end)
AddCommand("tp", function(player)
    if checkpoints[player.id] then
        player:SetOrigin(checkpoints[player.id])
    else
        player:Print("No checkpoint, use !cp")
    end
end)
AddCommand("up", function(player, args)
    local at = player:GetOrigin()
    if at then
        player:SetOrigin(at + Vector(0, 0, Number(args, 150, 0, 250)))
    end
end)

-- Adds up the distance covered, ten times a second, and keeps the record
AddCommand("run", function(player, args)
    if running[player.id] then
        player:Print("Already running")
        return
    end
    local last = player:GetOrigin()
    if not last then
        return
    end
    local seconds, covered, began, timer = Number(args, 10, 3, 60), 0, GetTime(), nil
    running[player.id] = true
    player:Print(`Go! {seconds} seconds`)
    timer = Every(0.1, function()
        local at = player:GetOrigin()
        if not at then
            Cancel(timer)
            running[player.id] = nil
            return
        end
        local step = (at - last):Length2D()
        last = at
        if step < 500 then
            covered += step
        end -- more than that is a teleport
        local took = GetTime() - began
        if took < seconds then
            return
        end
        Cancel(timer)
        running[player.id] = nil
        local speed = covered / 100 / took
        player:Print(string.format("%.1f m, %.1f m/s on average", covered / 100, speed))
        if speed > (data.best or -1) then
            data.best = speed
            Remember("best by", player.name)
            PrintToAll(string.format("New record: %s with %.1f m/s", player.name, speed))
        end
    end)
end)
AddCommand("best", function(player)
    player:Print(
        if data.best then string.format("%s, %.1f m/s", data["best by"], data.best) else "No record yet, try !run"
    )
end)

-- Changes a mod's setting for a while. It saves the old value first, so the value comes back even if the map ends
-- meanwhile
local function RestoreGravity()
    if not data.gravity then
        return
    end
    SetSetting("sv_gravity", data.gravity)
    Remember("gravity", nil)
end
RestoreGravity()
AddAdminCommand("lowgrav", function(player, args)
    if data.gravity then
        player:Print("Already on")
        return
    end
    local now = GetSetting("sv_gravity")
    if not now then
        player:Print("Needs Source Movement")
        return
    end
    local seconds = Number(args, 15, 3, 120)
    Remember("gravity", now)
    SetSetting("sv_gravity", 200)
    PrintToAll(`Low gravity for {seconds} seconds`)
    After(seconds, function()
        RestoreGravity()
        PrintToAll("Gravity is back")
    end)
end)

AddAdminCommand("countdown", function(player, args)
    local left, timer = Number(args, 5, 1, 30) // 1, nil
    timer = Every(1, function()
        PrintToAll(if left > 0 then left .. "..." else "Go!")
        if left <= 0 then
            Cancel(timer)
        end
        left -= 1
    end)
end)

-- ---- zombies ----
local kills, vampire = {}, false
On("zombie_death", function(e)
    if not IsPlayer(e.attacker) then
        return
    end
    local id = e.attacker.id
    kills[id] = (kills[id] or 0) + 1
    if kills[id] % 25 == 0 then
        PrintToAll(`{e.attacker.name} has {kills[id]} kills`)
    end
end)
On("zombie_hurt", function(e)
    if vampire and IsPlayer(e.attacker) then
        e.attacker:Heal(e.damage * 0.1)
    end
end)
On("player_hurt", function(e)
    if vampire then
        e.damage *= 1.5
    end -- true would block it
end)
AddCommand("kills", function(player)
    player:Print(`{kills[player.id] or 0} kills`)
end)
AddCommand("leap", function(player)
    local ahead = player:GetForward()
    if ahead then
        player:SetVelocity(ahead * 700 + Vector(0, 0, 450))
    end
end)
AddAdminCommand("horde", function(player, args)
    local words = string.split(args, " ")
    local count, kind = Number(words[1], 5, 1, 30) // 1, words[2] or "any"
    local at, ahead = player:GetOrigin(), player:GetForward()
    if not at or not ahead then
        return
    end
    ahead = Vector(ahead.x, ahead.y, 0)
    local spawned = 0
    for i = 0, count - 1 do
        if SpawnZombie(kind, at + ahead * 800 + Vector((i % 6 - 2.5) * 120, i // 6 * 120, 20)) then
            spawned += 1
        end
    end
    player:Print(if spawned > 0 then spawned .. " on their way" else "Kinds: any walker runner shambler crawler")
end)
-- What you look at, by the name the game has for it: a start for GetProperties, GetFunctions and HookFunction
AddCommand("look", function(player)
    local aim = player:GetAim()
    if not aim or not aim.entity then
        player:Print("Nothing there")
        return
    end
    player:Print(
        `{aim.entity:GetClass()}{if aim.bone ~= "" then ", " .. aim.bone else ""}, {string.format(
            "%.1f m",
            aim.at:Distance(player:GetOrigin()) / 100
        )}`
    )
end)
AddAdminCommand("doors", function(player)
    local at = player:GetOrigin()
    if not at then
        return
    end
    local doors = GetDoorsNear(at, 1500)
    for _, door in doors do
        door:Unlock(player)
        door:Open(player)
    end
    player:Print(#doors .. " doors open")
end)
AddAdminCommand("lamp", function(player)
    local at = player:GetOrigin()
    if not at then
        return
    end
    local lamp = CreateLight(at + Vector(0, 0, 120), "ffb060", 20000, 1500)
    if lamp then
        lamp:SetLifeSpan(30)
    end
end)
AddAdminCommand("wipe", function(player)
    player:Print(KillAllZombies() .. " gone")
end)
AddAdminCommand("vampire", function()
    vampire = not vampire
    PrintToAll("Vampire mode " .. (if vampire then "on" else "off"))
end)
