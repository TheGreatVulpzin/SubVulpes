-- A plugin to test the answers of event handlers with real players. Every decision is off at the start.
-- An administrator arms a decision with the command "evtest", and the log shows what each handler did.
--   evtest                  show the state
--   evtest off              turn every decision off
--   evtest join [N]         deny the next N joins (default 1)
--   evtest chat on|off      replace the word "pizza" with "[pizza]" and drop a text that starts with "drop:"
--   evtest damage MODE      normal, half (half of the damage), zero (amount 0) or cancel (drop the damage)
--   evtest phone on|off     deny every phone call
--   evtest core NAME|off    deny the game command NAME (for example "kill")
--   evtest login on|off     deny every admin login (the administrators that are in stay in)
local state = { join = 0, chat = false, damage = "normal", phone = false, core = nil, login = false }

local function name_of(ref)
  local player = ref and ref ~= 0 and sv.read.player(ref)
  return player and player.name or "?"
end

local function reply(actor, text)
  sv.log(text)
  if actor ~= 0 then sv.tell(actor, text) end
end

local function describe()
  return string.format("join=%d chat=%s damage=%s phone=%s core=%s login=%s", state.join, tostring(state.chat), state.damage,
    tostring(state.phone), tostring(state.core), tostring(state.login))
end

local function on_off(word)
  if word == "on" then return true end
  if word == "off" then return false end
  return nil
end

sv.command("evtest", "admin", function(actor, arguments)
  local word, rest = arguments:match("^%s*(%S*)%s*(.-)%s*$")
  if word == "" then
    reply(actor, "evtest: " .. describe())
  elseif word == "off" then
    state = { join = 0, chat = false, damage = "normal", phone = false, core = nil, login = false }
    reply(actor, "evtest: every decision is off")
  elseif word == "join" then
    state.join = tonumber(rest) or 1
    reply(actor, "evtest: the next " .. state.join .. " join(s) are denied")
  elseif word == "chat" or word == "phone" or word == "login" then
    local value = on_off(rest)
    if value == nil then reply(actor, "evtest: use " .. word .. " on or off") return end
    state[word] = value
    reply(actor, "evtest: " .. word .. " " .. rest)
  elseif word == "damage" then
    if rest ~= "normal" and rest ~= "half" and rest ~= "zero" and rest ~= "cancel" then
      reply(actor, "evtest: damage takes normal, half, zero or cancel")
      return
    end
    state.damage = rest
    reply(actor, "evtest: damage " .. rest)
  elseif word == "core" then
    state.core = (rest ~= "" and rest ~= "off") and rest or nil
    reply(actor, "evtest: core command denied: " .. tostring(state.core))
  else
    reply(actor, "evtest: unknown word " .. word)
  end
end)

sv.on("join", function(ev)
  local who = name_of(ev.player)
  if state.join > 0 then
    state.join = state.join - 1
    sv.log("event join " .. who .. ": denied")
    return false
  end
  sv.log("event join " .. who .. ": allowed")
end)

sv.on("leave", function(ev) sv.log("event leave " .. name_of(ev.player)) end)
-- A bot has an empty name. Only named players are logged.
sv.on("spawn", function(ev)
  local who = name_of(ev.player)
  if who ~= "" and who ~= "?" then sv.log("event spawn " .. who) end
end)
sv.on("death", function(ev) sv.log("event death " .. name_of(ev.player) .. " killer " .. name_of(ev.actor)) end)
sv.on("round", function(ev) sv.log("event round") end)

sv.on("chat", function(ev)
  if not state.chat then return end
  if ev.text:sub(1, 5) == "drop:" then
    sv.log("event chat " .. name_of(ev.player) .. ": dropped")
    return false
  end
  local changed, count = ev.text:gsub("pizza", "[pizza]")
  if count > 0 then
    sv.log("event chat " .. name_of(ev.player) .. ": text replaced")
    return changed
  end
end)

sv.on("damage", function(ev)
  if state.damage == "normal" then return end
  sv.log("event damage " .. ev.amount .. ": " .. state.damage)
  if state.damage == "cancel" then return false end
  if state.damage == "zero" then return 0 end
  return ev.amount // 2
end)

sv.on("phone_call", function(ev)
  if not state.phone then return end
  sv.log("event phone_call " .. ev.number .. ": denied")
  return false
end)

sv.on("core_command", function(ev)
  if state.core and ev.name == state.core then
    sv.log("event core_command " .. ev.name .. " by " .. name_of(ev.player) .. ": denied")
    return false
  end
end)

sv.on("admin_login", function(ev)
  if not state.login then return end
  sv.log("event admin_login " .. name_of(ev.player) .. ": denied")
  return false
end)

sv.on("admin_success", function(ev) sv.log("event admin_success " .. name_of(ev.player)) end)
