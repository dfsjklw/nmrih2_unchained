-- Greets players, and adds a few commands. Edit this file or add your own next to it, then type !reload.
On("player_connect", function(e)
    PrintToAll(e.player.name .. " joined")
    e.player:Print(`Welcome to the server, {e.player.name}! Type !commands to see what you can do.`)
end)
On("player_disconnect", function(e)
    PrintToAll(e.player.name .. " left")
end)

AddCommand("commands", function(player)
    player:Print("!players  !where  !kick <name> (admins)")
end)
AddCommand("players", function(player)
    local names = {}
    for _, p in GetPlayers() do
        table.insert(names, p.name)
    end
    player:Print("Players: " .. table.concat(names, ", "))
end)
AddCommand("where", function(player)
    player:Print(`You are at {player:GetOrigin()}`)
end)

AddAdminCommand("kick", function(player, args)
    local target = FindPlayer(args)
    if not target then
        player:Print(`No single player matches "{args}"`)
    elseif target.host then
        player:Print("You cannot kick the host")
    else
        target:Kick("An admin kicked you")
        PrintToAll(target.name .. " got kicked")
    end
end)
