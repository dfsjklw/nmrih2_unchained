// Runs on the computer of everybody who plays and does what scripts of the server ask for: see more.inl. Nothing here
// can do more than any client script.
R"lua(
local made, huds, keys, tries = {}, {}, {}, {}
local function value(v)
    if v == "\1nil" then
        return nil
    elseif type(v) == "table" and type(v.x) == "number" and type(v.y) == "number" and type(v.z) == "number" then
        return Vector(v.x, v.y, v.z)
    end
    return v
end
local function values(c, from)
    local t, n = {}, #c
    for i = from, n do
        t[i - from + 1] = value(c[i])
    end
    return table.unpack(t, 1, math.max(n - from + 1, 0))
end
local function answer(...)
    SendToServer("\2" .. ToJson({ ... }))
end
local R = {}
for name, fn in { SetHudText = SetHudText, SetHudBox = SetHudBox, SetHudImage = SetHudImage, RemoveHud = RemoveHud } do
    R[name] = function(c)
        huds[c[2]] = true
        fn(values(c, 2))
    end
end
for name, fn in { ShowMessage = ShowMessage, PlaySound = PlaySound, CreateEffect = CreateEffect, SetFog = SetFog, SetSun = SetSun } do
    R[name] = function(c)
        fn(values(c, 2))
    end
end
local make = {
    CreateBox = CreateBox,
    CreateLight = CreateLight,
    CreateSpotLight = CreateSpotLight,
    CreateText = CreateText,
    CreateDecal = CreateDecal,
}
function R.make(c)
    local fn = make[c[3]]
    if fn and not made[c[2]] then
        made[c[2]] = fn(values(c, 4))
    end
end
local can = {
    SetOrigin = true,
    SetAngles = true,
    SetSolid = true,
    SetVisible = true,
    SetScale = true,
    SetMaterial = true,
    SetTint = true,
    SetText = true,
    SetLight = true,
}
R["do"] = function(c)
    local o = made[c[2]]
    if can[c[3]] and o and o:IsValid() then
        o[c[3]](o, values(c, 4))
    end
end
function R.drop(c)
    local o = made[c[2]]
    made[c[2]] = nil
    if o and o:IsValid() then
        o:Remove()
    end
end
-- On another player, once the game has them here. Hidden from the one who wears it.
function R.wear(c)
    local o = made[c[2]]
    if not o then
        return
    end
    for _, body in FindActors("KPlayerCharacter") do
        local state = body:Get("PlayerState")
        if state and state:Get("PlayerId") == c[3] then
            local me = GetLocalPlayer()
            if me and me:GetState() == state then
                o:SetVisible(false)
            else
                o:SetSolid(false)
                o:_stick(body, c[4], value(c[5]), Vector(c[6], c[7], c[8]))
            end
            return
        end
    end
    local n = (tries[c[2]] or 0) + 1
    tries[c[2]] = n
    if n < 20 then
        After(1, function()
            R.wear(c)
        end)
    end
end
function R.key(c)
    local key = c[2]
    if not keys[key] then
        keys[key] = true
        BindKey(key, function(down)
            if keys[key] then
                answer("key", key, down)
            end
        end)
    end
end
function R.menu(c)
    ShowMenu(c[4], c[5], function(choice)
        answer("menu", c[2], c[3], choice or 0)
    end)
end
function R.closemenu()
    CloseMenu()
end
function R.grid(c)
    for _, g in c[4] do
        if type(g.items) ~= "table" then
            g.items = {}
        end
    end
    ShowGrid(c[4], function(group, index)
        answer("grid", c[2], c[3], group or 0, index or 0)
    end)
end
function R.closegrid()
    CloseGrid()
end
function R.reset()
    for key in made do
        pcall(R.drop, { "drop", key })
    end
    for name in huds do
        RemoveHud(name)
    end
    huds = {}
    keys = {}
    tries = {}
    CloseMenu()
    CloseGrid()
end
On("screen", function(e)
    for _, line in string.split(e.text, "\n") do
        if line == "" then
            continue
        end
        local ok, c = pcall(FromJson, line)
        local fn = ok and type(c) == "table" and R[c[1]]
        if fn then
            local fine, why = pcall(fn, c)
            if not fine then
                Log(tostring(c[1]) .. ": " .. tostring(why))
            end
        end
    end
end)
local hello
hello = Every(0.5, function()
    if SendToServer("\2hello") then
        Cancel(hello)
    end
end)
)lua"
