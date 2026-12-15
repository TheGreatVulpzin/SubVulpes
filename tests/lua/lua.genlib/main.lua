local plugins = sv.plugins

local function try(fn, ...)
  local ok, message = pcall(fn, ...)
  return tostring(message)
end

sv.command("gentest", "local", function(actor, args)
  local lib, err = plugins.borrow("test.genlib", 1)
  sv.log("gen lib: " .. type(lib) .. " " .. tostring(err))

  -- Scalars.
  sv.log("gen add: " .. tostring(lib.add(2, 40)) .. " " .. math.type(lib.add(2, 40)))
  sv.log("gen add negative: " .. tostring(lib.add(-5, 2)))
  sv.log("gen add float integral: " .. tostring(lib.add(2.0, 40)))
  sv.log("gen add bad: " .. try(lib.add, 1.5, 2))
  sv.log("gen add range: " .. try(lib.add, 1 << 40, 1))
  sv.log("gen add missing: " .. try(lib.add, 1))
  sv.log("gen add text: " .. try(lib.add, "1", 2))

  -- A vector in, a float, a vector out.
  local moved = lib.move(2, {x = 1, y = 2, z = 3})
  sv.log("gen move: " .. moved.x .. " " .. moved.y .. " " .. moved.z)
  sv.log("gen move half: " .. lib.move(0.5, {x = 1, y = 2, z = 3}).y)
  sv.log("gen move bad: " .. try(lib.move, 2, {x = 1}))
  sv.log("gen move huge: " .. try(lib.move, 1e39, {x = 1, y = 2, z = 3}))

  -- A text.
  sv.log("gen greet length: " .. tostring(lib.greet("lua")))
  sv.log("gen greet bad: " .. try(lib.greet, 5))

  -- A record that goes in and comes out again, with every kind of field.
  sv.log("gen store: " .. tostring(lib.store(1, {
    label = "box", level = -5, id = 123456789012, scale = 1.5, position = {x = 1, y = 2, z = 3},
    weights = {0.5, 1.5, 2.5}, note = "hello", part = {a = 3, b = 0.25}, parts = {{a = 1, b = 1.5}, {a = 2, b = 2.5}}})))
  local item = lib.load(1)
  sv.log("gen load: " .. item.label .. " " .. item.level .. " " .. item.id .. " " .. item.scale .. " " .. item.note)
  sv.log("gen load position: " .. item.position.x .. " " .. item.position.y .. " " .. item.position.z)
  sv.log("gen load weights: " .. #item.weights .. " " .. item.weights[1] .. " " .. item.weights[2] .. " " .. item.weights[3])
  sv.log("gen load part: " .. item.part.a .. " " .. item.part.b .. " " .. #item.parts .. " " .. item.parts[1].a .. " " .. item.parts[2].b)
  sv.log("gen store small: " .. tostring(lib.store(2, {label = "min"})))
  local small = lib.load(2)
  sv.log("gen load small: " .. small.label .. " " .. small.level .. " " .. tostring(small.note) .. " " .. #small.weights .. " " .. small.part.a)
  sv.log("gen store bad label: " .. try(lib.store, 1, {label = 5}))
  sv.log("gen store long label: " .. try(lib.store, 1, {label = "this label is far too long"}))
  sv.log("gen store weights: " .. try(lib.store, 1, {weights = {1, 2}}))
  sv.log("gen store level: " .. try(lib.store, 1, {level = 1 << 31}))
  sv.log("gen store inner: " .. try(lib.store, 1, {part = {a = "x"}}))
  sv.log("gen store not a table: " .. try(lib.store, 1, 5))
  local a, b, c = lib.store(9, {label = "x"})
  sv.log("gen store slot: " .. tostring(a) .. " " .. tostring(b) .. " " .. tostring(c))
  local x, y, z = lib.load(3)
  sv.log("gen load missing: " .. tostring(x) .. " " .. tostring(y) .. " " .. tostring(z))

  -- Lists and fixed arrays.
  sv.log("gen sum list: " .. tostring(lib.sum_list({1, 2, 3, 4})))
  sv.log("gen sum empty: " .. tostring(lib.sum_list({})))
  sv.log("gen sum bad: " .. try(lib.sum_list, {1, "x"}))
  sv.log("gen sum not a list: " .. try(lib.sum_list, 5))
  sv.log("gen sum parts: " .. tostring(lib.sum_parts({{a = 1, b = 0.5}, {a = 2, b = 0.25}})))
  sv.log("gen triple: " .. tostring(lib.triple({1, 2, 3})))
  sv.log("gen triple count: " .. try(lib.triple, {1, 2}))

  -- Results.
  local first, second = lib.two()
  sv.log("gen two: " .. tostring(first) .. " " .. tostring(second))
  local code = {lib.code()}
  sv.log("gen code: " .. tostring(code[1]) .. " " .. tostring(code[2]) .. " " .. tostring(code[3]))
  sv.log("gen nothing: " .. tostring(lib.nothing()))
  kept = lib
end)

sv.command("genkept", "local", function(actor, args)
  sv.log("gen kept: " .. try(kept.add, 1, 2))
end)
