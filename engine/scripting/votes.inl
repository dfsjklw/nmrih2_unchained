// what players can vote on, on every server
R"lua(
local running, wait = false, {}
local function Vote(p, title, fn)
    if running then
        p:Print("A vote is already running")
        return
    end
    if GetTime() < (wait[p.steamid] or 0) then
        p:Print("You can call one vote a minute")
        return
    end
    running = true
    wait[p.steamid] = GetTime() + 60
    PrintToAll(`{p.name} called a vote`)
    StartVote(title, { "Yes", "No" }, 20, function(_, counts)
        running = false
        local passed = counts[1] * 2 > #GetPlayers()
        PrintToAll(if passed then "Vote passed" else "Vote failed")
        if passed then
            fn()
        end
    end)
end
local function WithMap(p, map, fn)
    local maps = GetMaps()
    if map == "" then
        p:ShowMenu("Map", maps, function(n)
            if n then
                fn(maps[n])
            end
        end)
        return
    end
    for _, m in maps do
        if string.lower(m) == string.lower(map) then
            fn(m)
            return
        end
    end
    p:Print("No map is called " .. map)
end
local kinds = {
    restart = function(p)
        Vote(p, "Restart the round?", function()
            OpenMap(GetMap())
        end)
    end,
    nextmap = function(p, map)
        WithMap(p, map, function(m)
            Vote(p, `Play {m} next?`, function()
                SetNextMap(m)
            end)
        end)
    end,
    map = function(p, map)
        WithMap(p, map, function(m)
            Vote(p, `Change to {m}?`, function()
                OpenMap(m)
            end)
        end)
    end,
}
AddCommand("callvote", function(p, args)
    local kind, map = string.match(args, "^%s*(%S*)%s*(.-)%s*$")
    local fn = kinds[string.lower(kind)]
    if fn then
        fn(p, map)
        return
    end
    p:ShowMenu("Call vote", { "Restart round", "Next map", "Change map" }, function(n)
        fn = kinds[({ "restart", "nextmap", "map" })[n or 0]]
        if fn then
            fn(p, "")
        end
    end)
end, "callvote [restart, nextmap or map] [map]: call a vote")
)lua"
