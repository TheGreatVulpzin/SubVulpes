-- Every callback fails. After 10 errors in one minute the host stops this plugin.
sv.command("brokencmd", "local", function() error("command error") end)
sv.command("brokentimer", "local", function() sv.every(1, function() error("timer error") end) end)
sv.on("tick", function() error("tick error") end)
