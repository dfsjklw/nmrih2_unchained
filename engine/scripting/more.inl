// The third part of the chunk that prelude.inl starts: what makes bigger mods easier, and what a server script puts on
// the screens and into the worlds of the players who joined. Their side of that is screen.inl.
R"lua(
-- ---- waiting, modules and other help ----
local loaded = {}
-- What lib\name.luau in the mod's folder returns. It runs once for every script that asks.
function require(name)
    local l = loaded[name]
    if not l then
        l = { value = nil, done = false }
        local fn = N.library(name)
        loaded[name] = l
        l.value = fn()
        l.done = true
    elseif not l.done then
        error("require: " .. name .. " needs itself", 0)
    end
    return l.value
end
local function step(co, ...)
    local ok, seconds = coroutine.resume(co, ...)
    if not ok then
        fault(seconds)
    elseif coroutine.status(co) == "suspended" then
        After(tonumber(seconds) or 0, function()
            step(co)
        end)
    end
end
-- Runs fn at once. Inside it, Wait(seconds) lets everything else go on for a while.
function Async(fn, ...)
    need(fn, "Async")
    step(coroutine.create(fn), ...)
end
function Wait(seconds)
    if not coroutine.isyieldable() then
        error("Wait: only inside Async(function() ... end)", 0)
    end
    return coroutine.yield(seconds)
end
function Off(name, fn)
    local i = hooks[name] and table.find(hooks[name], fn)
    if i then
        table.remove(hooks[name], i)
    end
    return i ~= nil
end
-- "give \"fire axe\" 2" as { "give", "fire axe", "2" }
function SplitArgs(text)
    local r, at = {}, 1
    text = tostring(text)
    while true do
        at = string.match(text, "^%s*()", at)
        if at > #text then
            return r
        end
        local word, after = string.match(text, '^"([^"]*)"?()', at)
        if not word then
            word, after = string.match(text, "^(%S+)()", at)
        end
        table.insert(r, word)
        at = after
    end
end
function FindItem(text)
    local n = N.text(0, "find " .. tostring(text))
    return if n and n ~= "" then n else nil
end
function Remap(n, fromA, toA, fromB, toB)
    return if toA == fromA then fromB else fromB + (n - fromA) / (toA - fromA) * (toB - fromB)
end
function Approach(n, to, step)
    return if n < to then math.min(n + step, to) else math.max(n - step, to)
end
function AngleDifference(a, b)
    return (a - b + 180) % 360 - 180
end

function Character:SetMaxHealth(n)
    return self:SetAttribute("MaxHealth", n)
end
function Zombie:SetHealth(n)
    if n > self:GetMaxHealth() then
        self:SetAttribute("MaxHealth", n)
    end
    return self:SetAttribute("Health", n)
end
-- What makes the thing in this place of the backpack go. Ammo is a number there and no thing. nil for body armour.
local function discard(p, i)
    local b = bag(p)
    local thing = b:Call("GetWeightedBackpackEntryItem", i - 1)
    if thing then
        return function()
            p:Call("DestroyItem", thing)
        end
    end
    local d = b:Call("GetWeightedBackpackEntryDescriptor", i - 1)
    local r = d and helper("KItemDescriptorStatics.GetDescriptorFragment_AmmoBox", { Descriptor = d })
    local box = type(r) == "table" and r.OutFragment
    local kind = type(box) == "table" and box.Type
    return if kind and kind ~= ""
        then function()
            p:TakeAmmo(kind, p:GetAmmo(kind))
        end
        else nil
end
-- Destroys the item. True when they had it.
function Player:RemoveItem(name)
    local i = table.find(self:GetItems(), name)
    local go = i and discard(self, i)
    if go then
        go()
    end
    return go ~= nil
end
function Player:ClearItems()
    local l = {}
    for i = 1, #self:GetItems() do
        local go = discard(self, i)
        if go then
            table.insert(l, go)
        end
    end
    for _, go in l do
        go()
    end
    return #l
end

-- ---- zones: who is inside ----
local Zone = { __index = {} }
local zones, looking = {}, false
function Zone.__index:Contains(v)
    if self.radius then
        return (v - self.a):Length() <= self.radius
    end
    local a, b = self.a, self.b
    return v.x >= a.x and v.y >= a.y and v.z >= a.z and v.x <= b.x and v.y <= b.y and v.z <= b.z
end
function Zone.__index:GetPlayers()
    local r = {}
    for _, p in GetPlayers() do
        if p:IsAlive() and self:Contains(p:GetOrigin()) then
            table.insert(r, p)
        end
    end
    return r
end
function Zone.__index:OnEnter(fn)
    need(fn, "OnEnter")
    self.enter = fn
    return self
end
function Zone.__index:OnLeave(fn)
    need(fn, "OnLeave")
    self.leave = fn
    return self
end
function Zone.__index:Remove()
    zones[self] = nil
end
table.freeze(Zone.__index)
table.freeze(Zone)
-- Between two corners, or around a point when b is a number. Players count from their middle, looked at ten times a second.
function CreateZone(a, b)
    local z
    if type(b) == "number" then
        z = { a = a, radius = b, inside = {} }
    else
        z = {
            a = Vector(math.min(a.x, b.x), math.min(a.y, b.y), math.min(a.z, b.z)),
            b = Vector(math.max(a.x, b.x), math.max(a.y, b.y), math.max(a.z, b.z)),
            inside = {},
        }
    end
    setmetatable(z, Zone)
    zones[z] = true
    if not looking then
        looking = true
        Every(0.1, function()
            local spots = {}
            for _, p in GetPlayers() do
                if p:IsAlive() then
                    table.insert(spots, { p, p:GetOrigin() })
                end
            end
            for zone in table.clone(zones) do
                local now = {}
                for _, s in spots do
                    local p = s[1]
                    if s[2] and zone:Contains(s[2]) then
                        now[p.id] = p
                        if not zone.inside[p.id] and zone.enter then
                            run(zone.enter, p)
                        end
                    end
                end
                for id, p in zone.inside do
                    if not now[id] and zone.leave then
                        run(zone.leave, p)
                    end
                end
                zone.inside = now
            end
        end)
    end
    return z
end
)lua"
    R"lua(
-- ---- screens and worlds of others ----
local showing
function ShowMessage(text, seconds, color)
    SetHudText("\1message", text, 0.5, 0.3, 1.7, color or "ffffff")
    Cancel(showing)
    showing = After(seconds or 3, function()
        SetHudText("\1message", nil)
    end)
end

local far = N.kick ~= nil -- a script of the server
local both = N.shared -- each side makes its own things
local ready, queue = {}, {}
local stays, shown = {}, {} -- for those who join later
local boxes, things, nextKey = {}, {}, 0
local NIL = "\1nil"

local function call(...)
    local t = { ... }
    for i = 1, select("#", ...) do
        if t[i] == nil then
            t[i] = NIL
        end
    end
    return t
end
-- With a key, a later one takes the place of one that has not gone out yet.
local function put(id, key, what)
    local q = queue[id]
    if not q then
        q = { list = {}, at = {} }
        queue[id] = q
    end
    local i = key and q.at[key]
    if i then
        q.list[i] = what
    elseif #q.list < 2000 then
        table.insert(q.list, what)
        if key then
            q.at[key] = #q.list
        end
    end
end
local function all(key, what)
    if far then
        for id in ready do
            put(id, key, what)
        end
    end
end
local function flush()
    for id, q in queue do
        if not ready[id] then
            continue
        end
        queue[id] = nil
        local text = ""
        for _, what in q.list do
            local ok, line = pcall(ToJson, what)
            if ok and #line < 7000 then
                if #text + #line > 7000 then
                    N.mail(id, "\2" .. text)
                    text = ""
                end
                text ..= line .. "\n"
            end
        end
        if text ~= "" then
            N.mail(id, "\2" .. text)
        end
    end
end
local function hosting()
    for _, p in GetPlayers() do
        if p.host then
            return p
        end
    end
    return nil
end

-- Everyone:SetHudText(...) and player:SetHudText(...) are SetHudText(...) on their screens, and so on.
local Everyone_ = {}
local function hud(name)
    return "hud:" .. name
end
local function once()
    return nil
end
for name, spec in
    {
        SetHudText = { SetHudText, hud },
        SetHudBox = { SetHudBox, hud },
        SetHudImage = { SetHudImage, hud },
        RemoveHud = { RemoveHud, hud },
        ShowMessage = { ShowMessage, once },
        PlaySound = { PlaySound, once },
        CreateEffect = { CreateEffect, once },
    }
do
    local fn, keyOf = spec[1], spec[2]
    local function remote(...)
        local what, key = call(name, ...), keyOf((...))
        if key then
            what[2] = N.name .. ":" .. what[2]
        end
        return key, what
    end
    Player[name] = function(self, ...)
        if self.host or not far then
            fn(...)
        else
            put(self.id, remote(...))
        end
    end
    Everyone_[name] = function(_, ...)
        if not far or hosting() then
            fn(...)
        end
        local key, what = remote(...)
        if key then
            stays[key] = if name == "RemoveHud" or what[3] == NIL then nil else what
        end
        all(key, what)
    end
end
function Everyone_:Print(text)
    PrintToAll(text)
end
function Everyone_:Send(text)
    SendToAll(text)
end
-- fn(player, choice) for each of them
function Everyone_:ShowMenu(title, items, fn)
    need(fn, "ShowMenu")
    for _, p in GetPlayers() do
        p:ShowMenu(title, items, function(choice)
            fn(p, choice)
        end)
    end
end
function Everyone_:CloseMenu()
    for _, p in GetPlayers() do
        p:CloseMenu()
    end
end
function Everyone_:Fade(...)
    for _, p in GetPlayers() do
        p:Fade(...)
    end
end
Everyone = table.freeze(Everyone_)

if far and not both then
    local function also(name, fn, lasting)
        return function(...)
            local what = call(name, ...)
            if lasting then
                stays[name] = what
            end
            all(if lasting then name else nil, what)
            return fn(...)
        end
    end
    PlaySound = also("PlaySound", PlaySound)
    CreateEffect = also("CreateEffect", CreateEffect)
    SetFog = also("SetFog", SetFog, true)
    SetSun = also("SetSun", SetSun, true)
    local function makes(name, fn)
        return function(...)
            local o = fn(...)
            if o then
                nextKey += 1
                local key = N.name .. "#" .. nextKey
                local map = if getmetatable(o) == Box then boxes else things
                map[o.id] = key
                shown[key] = { make = call("make", key, name, ...), calls = {}, n = nextKey }
                all(nil, shown[key].make)
            end
            return o
        end
    end
    CreateBox = makes("CreateBox", CreateBox)
    CreateLight = makes("CreateLight", CreateLight)
    CreateSpotLight = makes("CreateSpotLight", CreateSpotLight)
    CreateText = makes("CreateText", CreateText)
    CreateDecal = makes("CreateDecal", CreateDecal)
end
local function keyOf(o)
    return (if getmetatable(o) == Box then boxes else things)[o.id]
end
local function follow(class, name)
    local fn = class[name]
    class[name] = function(self, ...)
        local key = keyOf(self)
        if key and shown[key] then
            local what = call("do", key, name, ...)
            shown[key].calls[name] = what
            all(key .. name, what)
        end
        return fn(self, ...)
    end
end
-- For what CreateText and CreateLight made.
function Entity:SetText(text)
    self:Get("RootComponent"):Call("K2_SetText", tostring(text))
end
function Entity:SetLight(color, intensity)
    local c = self:Get("RootComponent")
    if color then
        c:Call("SetLightColor", color, true)
    end
    if intensity then
        c:Call("SetIntensity", intensity)
    end
end
for _, name in { "SetOrigin", "SetAngles", "SetSolid" } do
    follow(Box, name)
end
for _, name in { "SetOrigin", "SetAngles", "SetSolid", "SetVisible", "SetScale", "SetMaterial", "SetTint", "SetText", "SetLight" } do
    follow(Entity, name)
end
for _, class in { Box, Entity } do
    local fn = class.Remove
    class.Remove = function(self)
        local key = keyOf(self)
        if key and shown[key] then
            shown[key] = nil
            all(nil, call("drop", key))
        end
        return fn(self)
    end
end
function Box:_stick(...)
    return Entity.AttachTo(self, ...)
end
-- On a player, for everybody else to see.
local wear = Box.AttachTo
function Box:AttachTo(who, bone, offset, pitch, yaw, roll)
    local key = keyOf(self)
    local state = key and shown[key] and IsPlayer(who) and who:GetState()
    if state then
        local what = call("wear", key, state:Get("PlayerId"), bone, offset, pitch or 0, yaw or 0, roll or 0)
        shown[key].calls.wear = what
        all(key .. "wear", what)
    end
    return wear(self, who, bone, offset, pitch, yaw, roll)
end

)lua"
    R"lua(
-- ---- what they answer ----
local pressed = {}
-- fn(player, down) for this key of any player. Ignores keys while they type or use a menu.
function OnKey(key, fn)
    need(fn, "OnKey")
    local fresh = not pressed[key]
    pressed[key] = pressed[key] or {}
    table.insert(pressed[key], fn)
    if not fresh then
        return
    end
    BindKey(key, function(down)
        local p = if far then hosting() else GetPlayers()[1]
        if p then
            for _, f in pressed[key] do
                run(f, p, down)
            end
        end
    end)
    stays["key:" .. key] = call("key", key)
    all(nil, stays["key:" .. key])
end
local menus = 0
function Player:ShowMenu(title, items, fn)
    need(fn, "ShowMenu")
    if self.host or not far then
        ShowMenu(title, items, fn)
        return
    end
    menus += 1
    local l = {}
    for _, t in items do
        table.insert(l, tostring(t))
    end
    asked[self.id] = { fn = fn, n = #l, id = menus }
    put(self.id, "menu", call("menu", N.name, menus, tostring(title), l))
end
function Player:CloseMenu()
    if self.host or not far then
        CloseMenu()
    elseif asked[self.id] then
        put(self.id, "menu", call("closemenu"))
        asked[self.id] = nil
    end
end
local grids = {}
function Player:ShowGrid(groups, fn)
    need(fn, "ShowGrid")
    if self.host or not far then
        ShowGrid(groups, fn)
        return
    end
    local out, sizes = {}, {}
    for _, g in groups do
        local l = {}
        for _, i in g.items do
            local name = if type(i) == "string" then i elseif i.item then i.item else i.name
            table.insert(l, { item = name, text = if type(i) == "table" and i.item then i.text else GetItemTitle(name) })
        end
        table.insert(sizes, #l)
        table.insert(out, { title = tostring(g.title), slots = g.slots or 0, items = if #l > 0 then l else NIL })
    end
    menus += 1
    grids[self.id] = { fn = fn, id = menus, sizes = sizes }
    put(self.id, "grid", call("grid", N.name, menus, out))
end
function Player:CloseGrid()
    if self.host or not far then
        CloseGrid()
    elseif grids[self.id] then
        put(self.id, "grid", call("closegrid"))
        grids[self.id] = nil
    end
end
local function whole(n, most)
    return type(n) == "number" and n >= 1 and n <= most and n % 1 == 0
end
-- The player's computer wrote this, so check all of it.
local function answered(id, text)
    local ok, a = pcall(FromJson, text)
    local p = GetPlayer(id)
    if not ok or type(a) ~= "table" or not p then
        return
    end
    if a[1] == "key" and type(a[2]) == "string" then
        for _, fn in pressed[a[2]] or {} do
            run(fn, p, a[3] == true)
        end
    elseif a[1] == "menu" and a[2] == N.name then
        local m = asked[id]
        if m and m.id == a[3] then
            asked[id] = nil
            run(m.fn, if whole(a[4], m.n) then a[4] else nil)
        end
    elseif a[1] == "grid" and a[2] == N.name then
        local g = grids[id]
        if g and g.id == a[3] then
            if whole(a[4], #g.sizes) and whole(a[5], g.sizes[a[4]]) then
                run(g.fn, a[4], a[5])
            else
                grids[id] = nil
                run(g.fn, nil)
            end
        end
    end
end
function SendToServer(text)
    return N.answer(tostring(text))
end

-- Everybody gets the menu. fn(winner, counts) when all have chosen or time is up; winner is nil when nobody chose.
-- Gives a function that calls it off.
function StartVote(title, options, seconds, fn)
    need(fn, "StartVote")
    options = table.clone(options)
    local votes, open, timer = {}, true, nil
    local function close()
        open = false
        Cancel(timer)
        for _, p in GetPlayers() do
            if votes[p.id] == nil then
                p:CloseMenu()
            end
        end
    end
    local function finish()
        if not open then
            return
        end
        close()
        local counts, best = table.create(#options, 0), nil
        for _, n in votes do
            if n > 0 then
                counts[n] += 1
            end
        end
        for n, c in counts do
            if c > 0 and (not best or c > counts[best]) then
                best = n
            end
        end
        fn(best, counts)
    end
    timer = After(seconds or 20, finish)
    for _, p in GetPlayers() do
        local id = p.id
        p:ShowMenu(title, options, function(choice)
            if not open then
                return
            end
            votes[id] = choice or 0
            for _, q in GetPlayers() do
                if votes[q.id] == nil then
                    return
                end
            end
            finish()
        end)
    end
    return function()
        if open then
            close()
        end
    end
end

local tick, fire, death = H.tick, H.fire, H.death
function H.death(name, id, ...)
    death(name, id, ...)
    if id < 0 then
        stash[id] = nil
    end
end
function H.tick()
    tick()
    if far then
        flush()
    end
end
function H.fire(name, id, text)
    if far then
        if name == "screen" then
            answered(id, text)
            return false
        elseif name == "player_ready" and id ~= 1 then
            ready[id] = true
            for key, what in stays do
                put(id, key, what)
            end
            local l = {}
            for _, s in shown do
                table.insert(l, s)
            end
            table.sort(l, function(a, b)
                return a.n < b.n
            end)
            for _, s in l do
                put(id, nil, s.make)
                for _, what in s.calls do
                    put(id, nil, what)
                end
            end
        end
    end
    local r = fire(name, id, text)
    if name == "player_disconnect" then
        ready[id], queue[id], asked[id], grids[id], stash[id] = nil, nil, nil, nil, nil
    end
    return r
end
for _, c in { Entity, Character, Zombie, Player, Item, Box, Door, Panel, Generator, Objective, Chain, Step } do
    table.freeze(c)
end
return H
)lua"
