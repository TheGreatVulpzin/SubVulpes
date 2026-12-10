sv.log("main chunk runs")
sv.log("os=" .. tostring(os) .. " io=" .. tostring(io) .. " require=" .. tostring(require) .. " debug=" .. tostring(debug) .. " dofile=" .. tostring(dofile))
local f, err = load("\27Lua")
sv.log("binary load: " .. tostring(f) .. " " .. tostring(err))
local g = load("return 1 + 2")
sv.log("text load: " .. tostring(g and g()))

local ticks = 0
sv.on("tick", function(ev)
  ticks = ticks + 1
  if ticks == 5 then sv.log("tick 5 reached, ev.kind=" .. ev.kind .. " tick=" .. ev.tick) end
end)

sv.command("luaecho", "local", function(actor, args)
  sv.log("luaecho actor=" .. actor .. " args=[" .. args .. "]")
  return "echo " .. args
end)
sv.command("luaboom", "local", function(actor, args) error("boom from lua") end)
sv.command("luaspin", "local", function(actor, args) while true do end end)
sv.command("luamem", "local", function(actor, args)
  local t = {}
  for i = 1, 100000000 do t[i] = ("x"):rep(1000) .. i end
end)
sv.command("luastatus", "local", function(actor, args)
  local s = sv.status()
  sv.log("status players=" .. s.players .. " bots=" .. s.bots .. " ticks=" .. ticks)
  sv.log("random " .. sv.random(6) .. " " .. sv.random(6) .. " " .. string.format("%.3f", sv.random()))
end)
sv.command("luatimer", "local", function(actor, args)
  sv.after(3, function(id) sv.log("after fired id=" .. id) end)
  local n = 0
  sv.every(2, function(id) n = n + 1; sv.log("every " .. n); if n == 3 then return false end end)
end)

sv.command("luaapi", "local", function(actor, args)
  local w, e, c = sv.read.world()
  sv.log("world: " .. tostring(w and (w.mode .. " " .. w.max_players .. " " .. w.server_name)) .. " err=" .. tostring(e))
  local list, nextc = sv.read.entities(sv.const.ENTITY_PLAYER, 0)
  sv.log("players: " .. #list .. " next=" .. tostring(nextc))
  sv.log("put: " .. tostring(sv.storage.put("server", "counter", "41")))
  sv.log("get: " .. tostring(sv.storage.get("server", "counter")))
  sv.log("erase: " .. tostring(sv.storage.erase("server", "counter")))
  sv.log("get after erase: " .. tostring(sv.storage.get("server", "counter")) )
  sv.log("props.find health: " .. tostring(sv.props.find("human.health")))
  local pos = sv.read.within(sv.const.ENTITY_HUMAN, {x=0,y=0,z=0}, 100)
  sv.log("within: " .. #pos)
  sv.log("cfg: " .. tostring(sv.config.get_text("nothing")))
  sv.log("const DENIED=" .. sv.const.DENIED .. " NOT_FOUND=" .. sv.const.NOT_FOUND)
  local ok, err = pcall(function() return sv.write.kick(1) end)
  sv.log("write without capability: " .. tostring(ok) .. " " .. tostring(err))
  ok, err = pcall(function() return sv.read.player("x") end)
  sv.log("bad arg: " .. tostring(ok) .. " " .. tostring(err))
  ok, err = pcall(function() return sv.read.line({x=0/0,y=0,z=0}, {x=1,y=1,z=1}, 7, 0) end)
  sv.log("nan: " .. tostring(ok) .. " " .. tostring(err))
end)

sv.command("luapat", "local", function() sv.log("find: " .. tostring(string.find(("a"):rep(40), ("a*"):rep(20) .. "b"))) end)
sv.command("luapcall", "local", function() while true do pcall(function() end) end end)
sv.command("luarep", "local", function() for i = 1, 1000000 do local s = ("x"):rep(4000000) end end)
sv.command("luaeq", "local", function()
  local a, b = ("x"):rep(1500000), ("x"):rep(1500000)
  for i = 1, 10000000 do local _ = (a == b) end
end)
sv.command("luaco", "local", function()
  local co = coroutine.create(function() while true do end end)
  while true do coroutine.resume(co) end
end)
sv.command("luaco2", "local", function() coroutine.wrap(function() while true do end end)() end)
sv.command("luaxpcall", "local", function() while true do xpcall(function() error("x") end, function(m) return m end) end end)
sv.command("luaok", "local", function()
  sv.log("gsub: " .. string.gsub("hello world", "o", "0") .. " find: " .. tostring(string.find("hello world", "wor")) ..
    " match: " .. tostring(string.match("key=value", "(%w+)=(%w+)")))
  local ok, err = pcall(error, "caught")
  sv.log("pcall: " .. tostring(ok) .. " " .. tostring(err))
end)
sv.command("luaevents", "local", function()
  local names = { "tick", "stop", "lost", "spawn", "death", "leave", "chat", "join", "phone_digit", "phone_call", "damage",
    "config", "round", "vehicle", "shot", "object_gone", "item", "setting", "account_save", "core_command", "admin_login",
    "admin_success" }
  local out = {}
  for _, n in ipairs(names) do
    local ok, err = pcall(sv.on, n, function(ev) return nil end)
    out[#out + 1] = n .. "=" .. (ok and "ok" or ("no(" .. tostring(err):gsub("^.-:%d+: ", "") .. ")"))
  end
  sv.log(table.concat(out, " "))
end)
