local plugins = sv.plugins
local calls = 0
local ok, err, code = plugins.provide("svc.lib", 1, {
  add = function(a, b) calls = calls + 1 return a + b end,
  echo = function(value) return value end,
  count = function() return calls end,
  hello = function(text) sv.log("hello from the service: " .. text) return "hello " .. text end,
  boom = function() error("service boom") end,
  spin = function() while true do end end,
  func = function() return function() end end,
  many = function() return 1, 2, 3 end,
  deep = function(value) return value end,
  cmd = function() sv.command("zz", "local", function() end) end,
  relay = function()
    local user, e = plugins.borrow("svc.user", 1)
    if not user then return "no user: " .. tostring(e) end
    return user.ping()
  end,
})
sv.log("provide: " .. tostring(ok) .. " " .. tostring(err) .. " " .. tostring(code))
local ok2, err2 = plugins.provide("svc.lib", 1, {x = function() end})
sv.log("provide again: " .. tostring(ok2) .. " " .. tostring(err2))
local ok3, err3 = plugins.provide("other.name", 1, {x = function() end})
sv.log("provide other name: " .. tostring(ok3) .. " " .. tostring(err3))
