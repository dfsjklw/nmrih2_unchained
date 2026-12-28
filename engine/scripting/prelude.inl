// What scripts start with, written in Luau: the first part of one chunk that library.inl and more.inl continue. N holds
// the natives, which scripts never see. H is what the engine calls. Scripts can use everything global here and cannot
// change it.
R"lua(
local N = ...
local act, engine, fault = N.act, N.engine, N.fault
local H = {}
local hooks, commands, timers, asked, keys, calls = {}, {}, {}, {}, {}, {}
local nextTimer = 1

local function join(a, b)
    return tostring(a) .. tostring(b)
end
-- Runs a script's function. An error goes to the log with its line, and the rest goes on.
local function run(fn, ...)
    local ok, r = xpcall(fn, fault, ...)
    if not ok and r ~= nil then
        fault(r)
    end
    return ok, r
end
local function need(fn, what)
    if type(fn) ~= "function" then
        error(what .. ": expected a function", 0)
    end
end

local V = {}
function Vector(x, y, z)
    return vector.create(x or 0, y or 0, z or 0)
end
function V.Length(a)
    return vector.magnitude(a)
end
function V.Length2D(a)
    return math.sqrt(a.x * a.x + a.y * a.y)
end
function V.Dot(a, b)
    return vector.dot(a, b)
end
function V.Cross(a, b)
    return vector.cross(a, b)
end
function V.Normalize(a)
    local l = vector.magnitude(a)
    return if l > 0.000001 then a / l else vector.zero
end
function V.Distance(a, b)
    return vector.magnitude(a - b)
end
function V.Lerp(a, b, part)
    return a + (b - a) * part
end
function V.ToAngles(a)
    return Vector(math.deg(math.atan2(a.z, V.Length2D(a))), math.deg(math.atan2(a.y, a.x)), 0)
end
function V.ToForward(a)
    local p, w = math.rad(a.x), math.rad(a.y)
    return Vector(math.cos(p) * math.cos(w), math.cos(p) * math.sin(w), math.sin(p))
end
N.vectors(table.freeze({
    __index = table.freeze(V),
    __concat = join,
    __tostring = function(a)
        return string.format("%.0f %.0f %.0f", a.x, a.y, a.z)
    end,
}))
local function spot(o)
    return if o then Vector(o[1], o[2], o[3]) else nil
end

local function class(base, text)
    local c = {}
    c.__index = c
    c.__concat = join
    c.__tostring = text
    c.__eq = function(a, b)
        return a.id == b.id and getmetatable(a) == getmetatable(b)
    end
    if base then
        setmetatable(c, table.freeze({ __index = base }))
    end
    return c
end
local function new(cls, id)
    return setmetatable({ id = id }, cls)
end

-- Anything in the world, by the names the game itself uses. What it has: GetProperties() and GetFunctions().
local Entity = class(nil, function(e)
    return e:GetClass() or "nothing"
end)
function Entity:_ref()
    return self.id
end
function Entity:IsValid()
    return engine("class", self:_ref(), "") ~= nil
end
function Entity:GetClass()
    return engine("class", self:_ref(), "")
end
function Entity:GetName()
    return engine("name", self:_ref(), "")
end
function Entity:GetPath()
    return engine("path", self:_ref(), "")
end
function Entity:IsA(name)
    return engine("isa", self:_ref(), name) == true
end
function Entity:Is(other)
    local r = self:_ref()
    return other ~= nil and r ~= 0 and r == other:_ref()
end
function Entity:Has(name)
    return engine("has", self:_ref(), name) == true
end
function Entity:Get(name)
    return engine("get", self:_ref(), name)
end
function Entity:Set(name, value)
    return engine("set", self:_ref(), name, value) == true
end
function Entity:Call(name, ...)
    return engine("call", self:_ref(), name, ...)
end
function Entity:CallNamed(name, args)
    return engine("callnamed", self:_ref(), name, args or {})
end
function Entity:GetProperties()
    return engine("properties", self:_ref(), "")
end
function Entity:GetFunctions()
    return engine("functions", self:_ref(), "")
end
function Entity:GetComponents(name)
    return engine("components", self:_ref(), name or "ActorComponent") or {}
end
function Entity:GetComponent(name)
    return self:GetComponents(name)[1]
end
function Entity:AddComponent(name)
    return engine("callnamed", self:_ref(), "AddComponentByClass", { Class = name })
end
function Entity:GetOuter()
    return engine("outer", self:_ref(), "")
end
function Entity:GetOwner()
    if self:IsA("Actor") or self:IsA("ActorComponent") then
        return self:Call("GetOwner")
    end
    return self:GetOuter()
end
function Entity:GetOrigin()
    return engine("at", self:_ref(), "")
end
function Entity:_root()
    return if self:IsA("Actor") then self:Get("RootComponent") else self
end
function Entity:_mount()
    if not self:IsA("Actor") then
        return self
    end
    return (if self:Has("Mesh") then self:Get("Mesh") else nil) or self:Get("RootComponent")
end
function Entity:_movable()
    local c = self:_root()
    if c and c:Get("Mobility") ~= "Movable" then
        c:Call("SetMobility", "Movable")
    end
end
function Entity:_either(actor, component, ...)
    return self:Call(if self:IsA("Actor") then actor else component, ...)
end
function Entity:SetOrigin(v)
    self:_movable()
    return self:_either("K2_SetActorLocation", "K2_SetWorldLocation", v, false, true) ~= false
end
function Entity:GetAngles()
    return self:_either("K2_GetActorRotation", "K2_GetComponentRotation")
end
function Entity:SetAngles(pitch, yaw, roll)
    self:_movable()
    local a = Vector(pitch, yaw, roll)
    if self:IsA("Actor") then
        self:Call("K2_SetActorRotation", a, true)
    else
        self:Call("K2_SetWorldRotation", a, false, true)
    end
    return true
end
function Entity:GetForward()
    local a = self:GetAngles()
    return if a then a:ToForward() else nil
end
function Entity:GetScale()
    return self:_either("GetActorScale3D", "K2_GetComponentScale")
end
function Entity:SetScale(k)
    if type(k) == "number" then
        k = Vector(k, k, k)
    end
    self:_movable()
    self:_either("SetActorScale3D", "SetWorldScale3D", k)
    return true
end
function Entity:GetVelocity()
    return self:_either("GetVelocity", "GetComponentVelocity")
end
function Entity:GetBounds()
    local b = engine("helper", 0, "KismetSystemLibrary.GetActorBounds", { Actor = self })
    return if b then { origin = b.Origin, size = b.BoxExtent * 2 } else nil
end
function Entity:SetVisible(on)
    if self:IsA("Actor") then
        self:Call("SetActorHiddenInGame", not on)
    else
        self:Call("SetVisibility", on, true)
    end
    return true
end
function Entity:SetSolid(on)
    if self:IsA("Actor") then
        self:Call("SetActorEnableCollision", on)
    else
        self:Call("SetCollisionEnabled", if on then "QueryAndPhysics" else "NoCollision")
    end
    return true
end
function Entity:SetPhysics(on)
    self:_movable()
    local c = self:_root()
    if not c or not c:IsA("PrimitiveComponent") then
        return false
    end
    if on then
        c:Call("SetCollisionEnabled", "QueryAndPhysics")
    end
    c:Call("SetSimulatePhysics", on)
    return true
end
function Entity:Push(v)
    local c = self:_root()
    if not c or not c:IsA("PrimitiveComponent") then
        return false
    end
    c:Call("AddImpulse", v, "", true)
    return true
end
function Entity:AttachTo(other, socket, offset, angles)
    self:_movable()
    local to = other:_mount()
    if not to then
        return false
    end
    self:Call("K2_AttachToComponent", to, socket or "", "SnapToTarget", "SnapToTarget", "KeepWorld", false)
    if offset or angles then
        self:_root()
            :Call("K2_SetRelativeLocationAndRotation", offset or vector.zero, angles or vector.zero, false, true)
    end
    return true
end
function Entity:Detach()
    self:_either("K2_DetachFromActor", "K2_DetachFromComponent", "KeepWorld", "KeepWorld", "KeepWorld")
    return true
end
function Entity:SetGlow(on, color)
    local g = self:GetComponent("KGlowableComponent")
    if not g then
        return false
    end
    if color then
        g:Call("SetGlowColor", color)
    end
    g:Call("SetGlowState", on, true)
    return true
end
function Entity:_mesh()
    return if self:IsA("Actor") then self:GetComponent("MeshComponent") else self
end
function Entity:SetMaterial(path, index)
    local c = self:_mesh()
    if not c then
        return false
    end
    c:Call("SetMaterial", index or 0, path)
    return true
end
function Entity:SetTint(name, color, index)
    local c = self:_mesh()
    local m = c and c:Call("CreateDynamicMaterialInstance", index or 0)
    if not m then
        return false
    end
    m:Call("SetVectorParameterValue", name, color)
    return true
end
function Entity:SetLifeSpan(seconds)
    self:Call("SetLifeSpan", seconds)
    return true
end
function Entity:Remove()
    return engine("destroy", self:_ref(), "") == true
end
local function same(a, b)
    if type(a) ~= "table" or type(b) ~= "table" then
        return a == b
    end
    if a._ref or b._ref then
        return a._ref ~= nil and b._ref ~= nil and a:Is(b)
    end
    return ToJson(a) == ToJson(b)
end
-- fn(new, old, entity) whenever a property changes, looked at five times a second. Cancel(id) ends it.
function Entity:Watch(name, fn)
    need(fn, "Watch")
    local was, timer = self:Get(name), nil
    timer = Every(0.2, function()
        if not self:IsValid() then
            Cancel(timer)
            return
        end
        local now = self:Get(name)
        if not same(now, was) then
            local old = was
            was = now
            fn(now, old, self)
        end
    end)
    return timer
end

local Character = class(Entity)
function Character:_ref()
    return engine("body", self.id, "") or 0
end
function Character:IsValid()
    return act(self.id, "alive") ~= nil
end
function Character:IsAlive()
    return act(self.id, "alive") == 1
end
function Character:GetHealth()
    local h = act(self.id, "health")
    return if h then h[1] else 0
end
function Character:GetMaxHealth()
    local h = act(self.id, "health")
    return if h then h[2] else 0
end
function Character:Hurt(amount, attacker)
    return act(self.id, "hurt", amount, if attacker then attacker.id else 0) ~= nil
end
function Character:Heal(amount)
    return act(self.id, "heal", amount) ~= nil
end
function Character:Kill()
    return act(self.id, "kill") ~= nil
end
function Character:GetOrigin()
    return spot(act(self.id, "origin"))
end
function Character:SetOrigin(v)
    return act(self.id, "teleport", v.x, v.y, v.z) ~= nil
end
function Character:GetVelocity()
    return spot(act(self.id, "velocity"))
end
function Character:SetVelocity(v)
    return act(self.id, "launch", v.x, v.y, v.z) ~= nil
end

-- What scripts remember about somebody: every call makes a new table for the same player, only .data stays.
local stash = {}
local function keep(id)
    local d = stash[id]
    if not d then
        d = {}
        stash[id] = d
    end
    return d
end
local function lost(_, name)
    error("." .. tostring(name) .. " would be lost: use .data." .. tostring(name), 2)
end
local Zombie = class(Character, function(z)
    return z.type
end)
local kinds = { "shambler", "walker", "runner", "zombie", "crawler" }
local function zombie(id)
    local t = act(id, "type")
    return setmetatable({ id = id, type = if t then kinds[t + 1] or "" else "", data = keep(id) }, Zombie)
end
-- Steering by script. Walk goes on in the direction of v until the next Walk; Vector() stops. SetMind(false) stops its own thinking.
function Zombie:Walk(v)
    return act(self.id, "walk", v.x, v.y, v.z) ~= nil
end
function Zombie:Face(yaw)
    return act(self.id, "face", yaw) ~= nil
end
function Zombie:SetSpeed(speed)
    return act(self.id, "speed", speed) ~= nil
end
function Zombie:SetMind(on)
    return act(self.id, "mind", if on then 1 else 0) ~= nil
end

local Player = class(Character, function(p)
    return p.name
end)
function Player:Print(text)
    N.tell(self.id, tostring(text))
end
function Player:Kick(reason)
    if not N.kick then
        error("Kick: only the server can do this", 0)
    end
    return N.kick(self.id, tostring(reason or "The server kicked you"))
end
function Player:IsConnected()
    return GetPlayer(self.id) ~= nil
end
function Player:SetHealth(amount)
    return act(self.id, "sethealth", amount) ~= nil
end
function Player:IsDowned()
    return act(self.id, "alive") == 2
end
function Player:Revive()
    return act(self.id, "revive") ~= nil
end
function Player:IsInfected()
    return act(self.id, "infected") == 1
end
function Player:Infect()
    return act(self.id, "infect") ~= nil
end
function Player:Cure()
    return act(self.id, "cure") ~= nil
end
function Player:Give(item)
    local at = self:GetOrigin()
    local i = at and SpawnItem(tostring(item), at)
    if i then
        return i:GiveTo(self)
    end
    return act(self.id, "give", 0, 0, 0, tostring(item)) ~= nil
end
function Player:Jump(hold)
    if act(self.id, "jump", 1) == nil then
        return false
    end
    if not hold then
        After(0.1, function()
            act(self.id, "jump", 0)
        end)
    end
    return true
end
function Player:StopJump()
    return act(self.id, "jump", 0) ~= nil
end
function Player:SetPlayerCollision(on)
    return act(self.id, "collide", on and 1 or 0, 0, 0) ~= nil
end
function Player:Send(text)
    N.mail(self.id, tostring(text))
end
function Player:Fade(color, from, to, seconds)
    return act(self.id, "fade", from, to, seconds, color) ~= nil
end
function Player:GetAngles()
    return spot(act(self.id, "angles"))
end
function Player:SetAngles(pitch, yaw, roll)
    return act(self.id, "turn", pitch, yaw, roll or 0) ~= nil
end
function Player:SetFrozen(on)
    return act(self.id, "freeze", if on then 1 else 0) ~= nil
end
-- The server takes this player's word for where they are, until told otherwise.
function Player:SetTrusted(on)
    local m = self:Get("CharacterMovement")
    if not m then
        return false
    end
    return m:Set("bIgnoreClientMovementErrorChecksAndCorrection", on == true)
        and m:Set("bServerAcceptClientAuthoritativePosition", on == true)
end
function Player:GetItems()
    local r = {}
    for l in string.gmatch(N.text(self.id, "carried"), "[^\n]+") do
        table.insert(r, l)
    end
    return r
end
function Player:HasItem(item)
    return table.find(self:GetItems(), item) ~= nil
end
function Player:DropItem(item)
    return act(self.id, "itemdrop", 0, 0, 0, item) ~= nil
end
)lua"
    R"lua(
function IsPlayer(x)
    return type(x) == "table" and getmetatable(x) == Player
end
function IsZombie(x)
    return type(x) == "table" and getmetatable(x) == Zombie
end

local Item = class(Entity, function(i)
    return i:GetTitle()
end)
local function item(id)
    local i = new(Item, id)
    i.name = N.text(id, "name")
    return i
end
function Item:_ref()
    return engine("item", self.id, "") or 0
end
function Item:GetTitle()
    return N.text(self.id, "title")
end
function Item:IsValid()
    return act(self.id, "itemalive") ~= nil
end
function Item:IsHidden()
    return act(self.id, "itemhidden") == 1
end
function Item:GetOrigin()
    return spot(act(self.id, "itemorigin"))
end
function Item:SetOrigin(v)
    return act(self.id, "itemmove", v.x, v.y, v.z) ~= nil
end
function Item:Hide()
    return act(self.id, "itemhide", 1) ~= nil
end
function Item:Show()
    return act(self.id, "itemhide", 0) ~= nil
end
function Item:GiveTo(player)
    return act(self.id, "itemgive", player.id) ~= nil
end
function Item:Remove()
    return act(self.id, "itemremove") ~= nil
end

local Box = class(Entity)
Box.__tostring = Entity.__tostring
Character.__tostring = Entity.__tostring
function Box:_ref()
    return engine("box", self.id, "") or 0
end
function Box:IsValid()
    return act(self.id, "boxalive") ~= nil
end
function Box:GetOrigin()
    return spot(act(self.id, "boxat"))
end
function Box:SetOrigin(v)
    return act(self.id, "boxmove", v.x, v.y, v.z) ~= nil
end
function Box:SetAngles(pitch, yaw, roll)
    return act(self.id, "boxturn", pitch, yaw, roll or 0) ~= nil
end
function Box:SetSolid(on)
    return act(self.id, "boxghost", if on then 0 else 1) ~= nil
end
function Box:Remove()
    return act(0, "unbox", self.id) ~= nil
end
function Box:AttachTo(who, bone, offset, pitch, yaw, roll)
    return act(
        who.id,
        "wear",
        offset.x,
        offset.y,
        offset.z,
        string.format("%d %s %f %f %f", self.id, bone, pitch or 0, yaw or 0, roll or 0)
    ) ~= nil
end

local function player(t)
    t.data = keep(t.id)
    return setmetatable(t, Player)
end
Zombie.__newindex = lost
Player.__newindex = lost
function GetPlayers()
    local r = N.clients()
    for _, t in r do
        player(t)
    end
    return r
end
function GetPlayer(id)
    for _, t in N.clients() do
        if t.id == id then
            return player(t)
        end
    end
    return nil
end
function FindPlayer(text)
    text = string.lower(tostring(text))
    local found = nil
    for _, p in GetPlayers() do
        local n = string.lower(p.name)
        if n == text or p.steamid == text then
            return p
        end
        if string.find(n, text, 1, true) then
            if found then
                return nil
            end
            found = p
        end
    end
    return found
end
local function who(id)
    return if id > 0 then GetPlayer(id) elseif id < 0 then zombie(id) else nil
end
function H.thing(id, w)
    return (if w ~= 0 then who(w) else nil) or new(Entity, id)
end
function PrintToAll(text)
    N.tell(0, tostring(text))
end
function Log(text)
    N.log(tostring(text))
end
function print(...)
    local l = table.pack(...)
    for i = 1, l.n do
        l[i] = tostring(l[i])
    end
    N.log(table.concat(l, " "))
end
function Trim(text)
    return string.match(text, "^%s*(.-)%s*$")
end
function AddCommand(name, fn, help)
    need(fn, "AddCommand")
    name = string.lower(name)
    N.added(name, help or "")
    commands[name] = { fn = fn, admin = false }
end
function AddAdminCommand(name, fn, help)
    AddCommand(name, fn, help)
    commands[string.lower(name)].admin = true
end

-- Shows a menu to the player at this computer. fn gets the number of the choice, or nil when they close it.
local menu, menuId, grid, gridId = nil, 0, nil, 0
function ShowMenu(title, items, fn)
    need(fn, "ShowMenu")
    local l = {}
    for _, i in items do
        table.insert(l, tostring(i))
    end
    menu = fn
    menuId += 1
    N.menu(menuId, tostring(title), l)
end
function CloseMenu()
    if menu then
        menu = nil
        menuId += 1
        N.menu(menuId, "", {})
    end
end
function H.picked(id, n)
    if id ~= menuId or not menu then
        return
    end
    local fn = menu
    menu = nil
    fn(if n < 0 then nil else n + 1)
end
function GetItemTitle(name)
    return N.text(0, "named " .. name)
end
function ShowGrid(groups, fn)
    need(fn, "ShowGrid")
    local l = {}
    for _, g in groups do
        table.insert(l, string.format("#%d %s", g.slots or 0, g.title))
        for _, i in g.items do
            table.insert(l, if type(i) == "string" then i elseif i.item then i.item .. "\t" .. i.text else i.name)
        end
    end
    if not grid then
        gridId += 1
    end
    grid = fn
    N.grid(gridId, l)
end
function CloseGrid()
    if grid then
        grid = nil
        gridId += 1
        N.grid(gridId, {})
    end
end
function H.gridded(id, n)
    if id ~= gridId or not grid then
        return
    end
    local fn = grid
    if n < 0 then
        grid = nil
        fn(nil)
    else
        fn(n // 1000 + 1, n % 1000 + 1)
    end
end

local function timer(seconds, fn, every)
    need(fn, "timer")
    local id = nextTimer
    nextTimer += 1
    timers[id] = { at = GetTime() + seconds, every = every, fn = fn, busy = false }
    return id
end
function After(seconds, fn)
    return timer(seconds, fn, nil)
end
function Every(seconds, fn)
    return timer(seconds, fn, math.max(seconds, 0.05))
end
function Cancel(id)
    if id ~= nil then
        timers[id] = nil
    end
end
function H.tick()
    local now, due = GetTime(), {}
    for id, t in timers do
        if now >= t.at then
            table.insert(due, id)
        end
    end
    table.sort(due)
    for _, id in due do
        local t = timers[id]
        if not t then
            continue
        end
        if t.busy or not t.every then
            timers[id] = nil
        end
        if t.busy then
            continue
        end -- used up all its time in an earlier run
        t.busy = true
        t.at = now + (t.every or 0)
        if run(t.fn) then
            t.busy = false
        else
            timers[id] = nil
        end
    end
end

function SpawnItem(name, at)
    local n = act(0, "itemspawn", at.x, at.y, at.z, name)
    return if n then item(n) else nil
end
function GetItemsNear(at, radius)
    local r = {}
    for _, n in act(0, "itemsnear", at.x, at.y, at.z, tostring(radius)) do
        table.insert(r, item(n))
    end
    return r
end
function DefineItem(name, look)
    N.define(
        name,
        look.name or "",
        look.text or "",
        look.icon or "",
        look.model or "",
        look.hold or "",
        look.weight or -1
    )
end
function GetZombies()
    local r = {}
    for _, n in act(0, "zombies") do
        table.insert(r, zombie(n))
    end
    return r
end
function SpawnZombie(kind, at)
    return act(0, "spawn", at.x, at.y, at.z, string.lower(tostring(kind))) ~= nil
end
function KillAllZombies()
    local n = 0
    for _, z in GetZombies() do
        if z:IsAlive() and z:Kill() then
            n += 1
        end
    end
    return n
end
function RespawnPlayers()
    return act(0, "respawn") ~= nil
end
function SetTimeScale(speed)
    return act(0, "timescale", speed) ~= nil
end
function CreateBox(at, size, look)
    local n = act(0, "box", at.x, at.y, at.z, string.format("%f %f %f %s", size.x, size.y, size.z, look or "plain"))
    return if n then new(Box, n) else nil
end
function CreateProp(model, at, scale)
    scale = scale or 1
    return CreateBox(at, Vector(scale, scale, scale), model)
end
-- What is between two points: { hit, at, normal, part (0 to 1 of the way) }
function Trace(from, to)
    local r = act(0, "trace", from.x, from.y, from.z, string.format("%f %f %f", to.x, to.y, to.z))
    if type(r) ~= "table" then
        return { hit = false, at = to, normal = Vector(0, 0, 1), part = 1 }
    end
    return { hit = r[1] < 1, at = Vector(r[2], r[3], r[4]), normal = Vector(r[5], r[6], r[7]), part = r[1] }
end
function CreateEffect(path, at, size, yaw)
    local n = act(0, "effect", at.x, at.y, at.z, string.format("%f %f %s", size or 1, yaw or 0, path))
    return if n then new(Box, n) else nil
end
function PlaySound(path, at)
    at = at or vector.zero
    return act(0, "sound", at.x, at.y, at.z, path) ~= nil
end
function IsKeyDown(key)
    return act(0, "key", 0, 0, 0, key) == 1
end
function BindKey(key, fn)
    need(fn, "BindKey")
    keys[key] = { fn = fn, was = false }
    N.want("frame")
end
function SetScreenFade(color, from, to, seconds)
    return act(0, "fade", from, to, seconds, color) ~= nil
end
function SendToAll(text)
    N.mail(0, tostring(text))
end
local nades = { "grenade", "molotov", "pipebomb", "dynamite", "bottle" }
function GetThrown()
    local r, l = {}, act(0, "thrown")
    for i = 1, #l - 2, 3 do
        local b = new(Box, l[i])
        b.kind = nades[l[i + 1] + 1]
        b.owner = l[i + 2]
        table.insert(r, b)
    end
    return r
end
function Share(name, value)
    N.share(tostring(name), if value == nil then nil else tostring(value))
end
local natives, listening = {}, {}
function AddNative(name, fn)
    need(fn, "AddNative")
    N.addnative(name)
    natives[name] = fn
end
function HasNative(name)
    return N.hasnative(name)
end
function CallNative(name, text)
    return N.callnative(name, tostring(text or ""))
end
function H.native(name, text)
    local ok, r = run(natives[name], text)
    return if ok and r ~= nil then tostring(r) else nil
end
function Forward(name, text)
    N.forward(name, tostring(text or ""))
end
function OnForward(name, fn)
    need(fn, "OnForward")
    listening[name] = listening[name] or {}
    table.insert(listening[name], fn)
end
function H.forward(name, text)
    for _, fn in table.clone(listening[name] or {}) do
        run(fn, text)
    end
end
function SetGravity(amount)
    N.physics("gravity", amount or 0)
end
function SetAutoJump(on)
    N.physics("autojump", if on then 1 else 0)
end
function SetHudText(name, text, x, y, size, color)
    N.hud(tostring(name), if text == nil then "" else tostring(text), x or 0.5, y or 0.5, size or 1, color or "ffffff")
end
function SetPlayerModel(name)
    return N.model(tostring(name or ""))
end
function SetCamera(where, distance, turn)
    N.camera(tostring(where or ""), distance or 260, turn or 0)
end

-- These run many times a second, so we drop one that fails and keep the log short.
local trying = {}
local function each(name, e)
    local l, used, i = hooks[name], false, 1
    while i <= #l do
        local fn = l[i]
        local ok, r = not trying[fn], nil
        if ok then
            trying[fn] = true
            ok, r = run(fn, e)
            trying[fn] = nil
        end
        if ok then
            used = used or r == true
            i += 1
        else
            table.remove(l, i)
            N.log(name .. ": stopped after an error")
        end
    end
    return used
end
function H.frame(dt)
    for key, k in keys do
        local on = IsKeyDown(key)
        if on ~= k.was then
            k.was = on
            run(k.fn, on)
        end
    end
    if hooks.frame then
        each("frame", { name = "frame", dt = dt })
    end
end
local m = {}
function H.move(id, mine, ground, landed, jump, duck, dt, speed, forward, side, wish, velocity)
    if not hooks.player_move then
        return nil
    end
    m.id = id
    m.mine = mine
    m.ground = ground
    m.landed = landed
    m.jump = jump
    m.duck = duck
    m.dt = dt
    m.speed = speed
    m.forward = forward
    m.side = side
    m.wish = wish
    m.velocity = velocity
    return if each("player_move", m) then m.velocity else nil
end
function H.jump(id, mine, before, velocity)
    if not hooks.player_jump then
        return nil
    end
    local e = { id = id, mine = mine, before = before, velocity = velocity }
    return if each("player_jump", e) then e.velocity else nil
end

local function tell(name, e) -- true when a script returned true
    local stop = false
    for _, fn in table.clone(hooks[name]) do
        local ok, r = run(fn, e)
        if ok and r == true then
            stop = true
        end
    end
    return stop
end
function H.fire(name, id, text)
    if not hooks[name] then
        return false
    end
    return tell(
        name,
        {
            name = name,
            player = if id > 0 then GetPlayer(id) else nil,
            zombie = if id < 0 then zombie(id) else nil,
            text = text,
        }
    )
end
function H.item(name, id, thing, action)
    if not hooks[name] then
        return false
    end
    return tell(name, { name = name, player = GetPlayer(id), item = item(thing), action = action, text = "" })
end
-- player_hurt and zombie_hurt. Scripts may change e.damage; true, or nothing left, blocks it.
function H.hurt(name, id, by, amount, headshot)
    if not hooks[name] then
        return amount
    end
    local v = who(id)
    local e =
        { name = name, victim = v, player = if id > 0 then v else nil, attacker = who(by), damage = amount, headshot = headshot, text = "" }
    if tell(name, e) then
        return 0
    end
    local d = e.damage
    return if type(d) ~= "number" then amount elseif d > 0 then d else 0
end
function H.death(name, id, by, headshot, reason)
    if not hooks[name] then
        return
    end
    local v = who(id)
    tell(
        name,
        {
            name = name,
            victim = v,
            player = if id > 0 then v else nil,
            attacker = who(by),
            headshot = headshot,
            reason = reason,
            text = "",
        }
    )
end
)lua"
    R"lua(
function H.called(id, entity, args)
    local fn = calls[id]
    return fn ~= nil and fn({ entity = entity, args = args }) == true
end
function H.command(name, id, args)
    local a, n = asked[id], tonumber(name)
    if a and n and n >= 1 and n <= a.n and n % 1 == 0 then
        asked[id] = nil
        a.fn(n)
        return true
    end
    local c, p = commands[name], GetPlayer(id)
    if not c or not p then
        return false
    end
    if c.admin and not p.admin then
        p:Print("Admins only")
    else
        run(c.fn, p, args)
    end
    return true
end
)lua"
