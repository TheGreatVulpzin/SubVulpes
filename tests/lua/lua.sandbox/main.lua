-- The limit tests that need their own plugin: lua.test has the most commands that a plugin may have.
-- A call that the manifest does not allow: this plugin has no "write" capability.
sv.command("luacap", "local", function()
  local ok, err = pcall(function() return sv.write.kick(1) end)
  sv.log("capability: " .. tostring(ok) .. " " .. tostring(err))
end)
-- The ways out of the sandbox. Each one must fail, and none of them may stop the plugin.
sv.command("luasandbox", "local", function()
  local tries = {
    function() return os.execute("echo escaped") end,
    function() return io.popen("echo escaped") end,
    function() return require("os") end,
    function() return dofile("main.lua") end,
    function() return loadfile("main.lua") end,
    function() return debug.getinfo(1) end,
    function() return package.loadlib("x", "y") end,
    function() return string.dump(function() end) end,
    function() return assert(load("\27Lua")) end,
    function() return print("escaped") end,
    function() return math.random() end,
  }
  for i, try in ipairs(tries) do
    local ok, err = pcall(try)
    sv.log("sandbox " .. i .. ": " .. tostring(ok) .. " " .. tostring(err))
  end
end)
-- A loop of errors that a handler catches.
sv.command("luaxpcall", "local", function() while true do xpcall(function() error("x") end, function(m) return m end) end end)
