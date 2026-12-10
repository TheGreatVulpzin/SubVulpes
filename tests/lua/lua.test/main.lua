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
