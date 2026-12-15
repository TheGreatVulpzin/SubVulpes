-- The health commands in Lua: /heal, /kill and /imortal. The C version in ../c/health.c does the same, and one scenario
-- (../health.svtest) passes for both. Each command takes an optional player name. Without a name it acts on the caller.
local HEALTH_FULL = 100
local HEALTH_DEAD = -5

-- The game is not ready while the main chunk runs, so the property ids come with the first use.
local health, bleeding, stun
local function find_props()
  if not health then
    health = sv.props.find("human.health")
    bleeding = sv.props.find("human.bleeding")
    stun = sv.props.find("human.stun")
  end
end
-- The players that /imortal protects, by player reference.
local immortal = {}

local function trim(text)
  return (text:gsub("^ +", ""):gsub(" +$", ""))
end

-- The target of a command: the player with this name, or the caller when the name is empty.
local function find_target(actor, name)
  if name == "" then
    if actor == 0 then return nil, "invalid" end
    return sv.read.player(actor)
  end
  local list = sv.read.entities(sv.const.ENTITY_PLAYER, 0)
  for _, ref in ipairs(list) do
    local player = sv.read.player(ref)
    if player and player.name == name then return player end
  end
  return nil, "not_found"
end

local function act(actor, arguments, kind)
  find_props()
  local name = trim(arguments)
  local player, why = find_target(actor, name)
  if not player then
    if why == "not_found" then sv.log("No player named " .. name .. ".") end
    return
  end
  if player.human == 0 then
    sv.log(player.name .. " has no body.")
    return
  end
  if kind == "heal" then
    sv.props.set(health, player.human, 0, HEALTH_FULL)
    sv.props.set(bleeding, player.human, 0, 0)
    sv.props.set(stun, player.human, 0, 0)
    sv.log("Healed " .. player.name .. ".")
  elseif kind == "kill" then
    sv.props.set(health, player.human, 0, HEALTH_DEAD)
    sv.props.set(bleeding, player.human, 0, 1)
    sv.log("Killed " .. player.name .. ".")
  elseif immortal[player.entity] then
    immortal[player.entity] = nil
    sv.log(player.name .. " is no longer immortal.")
  else
    immortal[player.entity] = true
    sv.props.set(health, player.human, 0, HEALTH_FULL)
    sv.log(player.name .. " is now immortal.")
  end
end

sv.command("heal", "admin", function(actor, arguments) act(actor, arguments, "heal") end)
sv.command("kill", "admin", function(actor, arguments) act(actor, arguments, "kill") end)
sv.command("imortal", "admin", function(actor, arguments) act(actor, arguments, "imortal") end)

-- Each tick an immortal player gets full health. A player that left is forgotten.
sv.on("tick", function()
  for ref in pairs(immortal) do
    local player = sv.read.player(ref)
    if not player then
      immortal[ref] = nil
    elseif player.human ~= 0 then
      sv.props.set(health, player.human, 0, HEALTH_FULL)
    end
  end
end)
