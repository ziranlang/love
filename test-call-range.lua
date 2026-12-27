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

function love.load()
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
