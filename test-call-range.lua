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

local function moveTiles(g, texture, positions)
    for i = 1, 15 do
        positions[i] = positions[i] + 2
        g.draw(texture, positions[i], math.floor((i - 1) / 5) * 2)
    end
end

local function scroll(texture)
    local positions = {}
    for i = 1, 15 do positions[i] = ((i - 1) % 5) * 2 end
    for i = 1, 15 do positions[i] = positions[i] - 2 end
    moveTiles(graphics, texture, positions)
    for i = 1, 15 do assert(positions[i] == ((i - 1) % 5) * 2) end
    local draws = 0
    local custom = {draw = function(_, x, y)
        draws = draws + 1
        assert(x == positions[draws] and y == math.floor((draws - 1) / 5) * 2)
        if draws == 1 then positions[2] = 19 end
        if draws == 2 then assert(x == 21) end
    end}
    moveTiles(custom, texture, positions)
    assert(draws == 15)
    positions[8] = false
    local before, after = positions[7], positions[9]
    assert(not pcall(moveTiles, graphics, texture, positions))
    assert(positions[7] == before + 2 and positions[9] == after)
end

local function sprites(batch)
    local function current() return batch end
    for i = 0, 14 do
        batch:add((i % 5) * 2, math.floor(i / 5) * 2)
    end
    assert(current() == batch)
end

local function swapped()
    local count = 0
    local nextBatch = {add = function() count = count + 1 end}
    local batch = {}
    batch.add = function() batch = nextBatch end
    for i = 1, 12 do batch:add(i, -i) end
    assert(count == 11 and batch == nextBatch)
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

local function build(rows, scale)
    for i = 1, 19 do
        rows[i] = {a = i * scale, b = -i, c = i % 3, d = 2}
    end
end

local function total(rows, seed)
    for i = 1, #rows do
        seed = seed + rows[i].a + rows[i].b
    end
    return seed
end

local function checkRecords()
    local rows = {}
    build(rows, 3)
    assert(#rows == 19 and total(rows, 5) == 385)
    rows[1].a, rows[1].c, rows[1][1], rows[1].extra = 11, nil, true, 12
    assert(rows[1] ~= rows[2] and rows[2].a == 6 and rows[2].c == 2)
    assert(rows[2][1] == nil and rows[2].extra == nil and rows[19].d == 2)
    assert(total(rows, 5) == 393)
    local writes = 0
    build(setmetatable({}, {__newindex = function(t, k, v)
        writes = writes + 1
        assert(k == writes and v.a == 4 * k)
        rawset(t, k, v)
    end}), 4)
    assert(writes == 19)
    local reads = 0
    rows[10] = setmetatable({}, {__index = function(_, k)
        reads = reads + 1
        assert(k == (reads == 1 and 'a' or 'b'))
        return 10
    end})
    assert(total(rows, 5) == 393 and reads == 2)
    -- Keys a and i collide at capacity eight. The next row can put a in a
    -- different slot, grow the hash or replace a present number entirely.
    local varied = {{a = 1, b = 2}, {i = 50, a = 3, b = 4}, {b = 5, a = 6}}
    assert(total(varied, 7) == 28)
    update(varied, 1)
    assert(varied[2].a == 7 and varied[2].b == 11 and varied[2].i == 50)
    assert(total(varied, 0) == 3 + 5 + 7 + 11 + 11 + 16)
    assert(total({{a = -1e20, b = 1}}, 1e20) == 1)
    assert(not pcall(total, {{a = 2, b = 3}, {a = 1}}, 0))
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
    local repeated = {}
    for i = 1, 192 do repeated[i] = i % 3 == 1 and '\255\0' or 'A' end
    assert(table.concat(repeated) == string.rep('\255\0AA', 64))
    repeated[192] = 'B'
    assert(table.concat(repeated) == string.rep('\255\0AA', 63) .. '\255\0AB')
    repeated[192] = false
    assert(not pcall(table.concat, repeated))
    for i = 1, 192 do repeated[i] = '' end
    assert(table.concat(repeated) == '')
    local signed = {}
    for i = 1, 5 do signed[i] = ((i - 3) % 4) * 2 end
    assert(signed[1] == 4 and signed[2] == 6 and signed[3] == 0 and signed[5] == 4)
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
    assert(table.concat({'', '', '', ''}) == '')
    assert(table.concat({'', 'a', '', 'b', ''}) == 'ab')
    local mixed = {1, 'x', 3}
    assert(table.concat(mixed) == '1x3')
end

local function checkBinary()
    local digest = data.hash('sha256', 'abc')
    assert(data.encode('string', 'hex', digest) ==
        'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad')
    assert(data.hash('string', 'sha256', 'abc') == digest)
    assert(data.hash('data', 'sha256', 'abc'):getString() == digest)
    assert(not pcall(data.hash, 'not-a-hash', 'abc'))
    assert(not pcall(data.encode, false, 'hex', digest))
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
    swapped()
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
    check(scroll, texture)
    sprites(batch)
    assert(batch:getCount() == 15 and batch:getBufferSize() >= 15)
    check(graphics.draw, batch)
    local other = graphics.newCanvas(3, 2)
    graphics.setCanvas(other)
    graphics.clear(1, 0, 0, 1)
    assert(canvas:newImageData(1, 1, 3, 2, 5, 3):getString() == string.rep(string.char(255), 60))
    graphics.setColor(0, 1, 0, 1)
    graphics.rectangle('fill', 0, 0, 3, 1)
    graphics.setCanvas()
    assert(other:newImageData():getString() == string.rep(string.char(0,255,0,255), 3) ..
        string.rep(string.char(255,0,0,255), 3))
    graphics.setColor(1, 1, 1, 1)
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
