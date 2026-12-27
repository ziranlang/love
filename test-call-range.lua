-- Use the same call sites with ordinary tables and with LÖVE's native entries.
local graphics = love.graphics
local data = love.data

local function paint(g)
    for i = 0, 14 do
        g.rectangle('fill', (i % 5) * 2, math.floor(i / 5) * 2, 2, 2)
    end
end

local function stamps(texture)
    for i = 0, 14 do
        graphics.draw(texture, (i % 5) * 2, math.floor(i / 5) * 2)
    end
end

local function sprites(batch)
    for i = 0, 14 do
        batch:add((i % 5) * 2, math.floor(i / 5) * 2)
    end
end

local function packets()
    for i = 1, 137 do
        local bytes = data.pack('string', '>I2i2d', i, -i, i / 4)
        local a, b, c, pos = data.unpack('>I2i2d', bytes)
        if a ~= i or b ~= -i or c ~= i / 4 or pos ~= 13 then return i end
    end
    return 0
end

local function narrowed()
    for i = 1, 135 do
        local bytes = data.pack('string', '<I2', i)
        local low, pos = data.unpack('B', bytes)
        if low ~= i or pos ~= 2 then return i end
    end
    return 0
end

local function inexact()
    for i = 1, 300 do
        local bytes = data.pack('string', '<I2', i)
        local low, pos = data.unpack('B', bytes)
        if low ~= i or pos ~= 2 then return i end
    end
    return 0
end

local function events(k)
    for i = 1, 19 do love.event.push('turn', k, i) end
end

local function drain(k, iterator)
    local count = 0
    for name, step, i in iterator do
        if name ~= 'turn' or step ~= k or i ~= count % 19 + 1 then return count, name end
        count = count + 1
    end
    return count
end

local function checkQueue()
    love.event.clear()
    -- Wrap the ring and put a mismatch between two valid spans.
    events(12)
    assert(drain(12, love.event.poll()) == 19)
    events(12)
    love.event.push('stop')
    events(13)
    local count, name = drain(12, love.event.poll())
    assert(count == 19 and name == 'stop')
    assert(drain(13, love.event.poll()) == 19)
    local called = 0
    assert(drain(14, function(_, control)
        called = called + 1
        if called == 1 then assert(control == nil); return 'turn', 14, 1 end
        assert(control == 'turn')
    end) == 1 and called == 2)
end

local function update(records, passes)
    for tick = 1, passes do
        for i = 1, #records do
            local item = records[i]
            item.a = item.a + item.b
            item.b = item.b + item.a
        end
    end
end

local function checkRecords()
    local item = {a = 1, b = 2}
    update({item, item}, 2)
    assert(item.a == 55 and item.b == 89)
    local calls = 0
    local other = setmetatable({a = 3}, {__index = function(_, key)
        assert(key == 'b' and item.a == 144 and item.b == 233)
        calls = calls + 1
        return 4
    end})
    update({item, other}, 1)
    assert(calls == 2 and other.a == 7 and other.b == 11)
    local ok = pcall(update, {item, {a = 2, b = false}}, 2)
    assert(not ok and item.a == 377 and item.b == 610)
    update({item}, 0)
    assert(item.a == 377 and item.b == 610)
end

local function order(t)
    for i = 1, 127 do t[i] = (i * 31) % 127 end
    table.sort(t)
    for i = 1, 127 do
        if t[i] ~= i - 1 then return i end
    end
    return 0
end

local function fragments(t)
    for i = 1, 30 do t[i] = i % 3 == 1 and '\255\0' or 'A' end
    return table.concat(t)
end

local function checkTables()
    local expected = string.rep('\255\0AA', 10)
    assert(order({}) == 0 and fragments({}) == expected)
    local writes = 0
    local observed = setmetatable({}, {__newindex = function(t, k, v)
        writes = writes + 1
        rawset(t, k, v)
    end})
    assert(fragments(observed) == expected and writes == 30)
    local sort, concat = table.sort, table.concat
    table.sort = function(t) sort(t); t[97] = 0 end
    table.concat = function(t) return #t, 'overridden' end
    local mismatch = order({})
    local n, marker = fragments({})
    table.sort, table.concat = sort, concat
    assert(mismatch == 97 and n == 30 and marker == 'overridden')
    local mixed = {1, 'x', 3}
    assert(table.concat(mixed) == '1x3')
end

local function checkBinary()
    local fs = love.filesystem
    fs.setIdentity('love-byte-call-test')
    local filename = 'round-trip.bin'
    local encode = data.encode
    local function indirect(...) return encode(...) end
    for _, pixel in ipairs({string.char(0, 195, 169, 10), string.char(255, 0, 128, 1),
                          string.char(239, 191, 189, 0)}) do
        local bytes = string.rep(pixel, 2048)
        local encoded = indirect('string', 'base64', bytes)
        assert(data.decode('string', 'base64', encoded) == bytes)
        local packed = data.compress('string', 'lz4', bytes)
        assert(data.decompress('string', 'lz4', packed) == bytes)
        local image = love.image.newImageData(64, 32, 'rgba8', bytes)
        assert(image:getString() == bytes)
        assert(love.image.newImageData(image:encode('png')):getString() == bytes)
        assert(fs.write(filename, bytes, 5) and fs.append(filename, pixel))
        assert(fs.read(filename) == bytes:sub(1, 5) .. pixel)
        assert(fs.remove(filename))
    end
end

function love.load()
    checkBinary()
    checkTables()
    checkRecords()
    checkQueue()
    assert(packets() == 0 and narrowed() == 0 and inexact() == 256)
    local unpack = data.unpack
    local calls = 0
    data.unpack = function(...)
        calls = calls + 1
        if calls == 73 then return 0 end
        return unpack(...)
    end
    assert(packets() == 73 and calls == 73)
    data.unpack = unpack
    love.event.clear()
    events(7)
    for i = 1, 19 do
        local name, k, seq = love.event.poll()()
        assert(name == 'turn' and k == 7 and seq == i)
    end
    assert(love.event.poll()() == nil)
    local tile = love.image.newImageData(2, 2, 'rgba8', string.rep(string.char(255), 16))
    local texture = graphics.newImage(tile)
    local batch = graphics.newSpriteBatch(texture, 2)
    local canvas = graphics.newCanvas(10, 6)
    local function check(draw, arg)
        graphics.setCanvas(canvas)
        graphics.clear(0, 0, 0, 1)
        draw(arg)
        graphics.setCanvas()
        assert(canvas:newImageData():getString() == string.rep(string.char(255), 240))
    end
    check(paint, graphics)
    check(stamps, texture)
    sprites(batch)
    assert(batch:getCount() == 15 and batch:getBufferSize() >= 15)
    check(graphics.draw, batch)
    local floor = math.floor
    calls = 0
    math.floor = function(v) calls = calls + 1; return floor(v) end
    check(paint, graphics)
    math.floor = floor
    assert(calls == 15)
    calls = 0
    paint(setmetatable({}, {__index = function(_, key)
        assert(key == 'rectangle')
        calls = calls + 1
        return function(mode, x, y, w, h)
            assert(mode == 'fill' and w == 2 and h == 2)
            assert(x == ((calls - 1) % 5) * 2 and y == floor((calls - 1) / 5) * 2)
        end
    end}))
    assert(calls == 15)
    print('LÖVE call ranges passed')
    love.event.quit(0)
end
