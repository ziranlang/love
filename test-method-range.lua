-- Run this file as a game in a private display. Exercise the same call sites
-- with registered objects and with Lua methods whose effects must be observed.
local function coordinates(object)
    local sum = 0
    for i = 1, 519 do
        local x, y = object:transformPoint(i, -i)
        sum = sum + x + y
    end
    return sum
end

local function samples(pcm, last)
    for i = 0, last do pcm:setSample(i, (i % 3) - 1) end
end

local function mismatch(pcm)
    for i = 0, 262 do
        if math.abs(pcm:getSample(i) - ((i % 3) - 1)) > 0.00004 then return i end
    end
    return -1
end

local function pasteTiles(dst, src)
    for i = 0, 11 do
        dst:paste(src, (i % 4) * 2, math.floor(i / 4) * 2, 0, 0, 2, 2)
    end
end

local function spread(dst, src)
    for i = 1, 5 do dst:paste(src, i, 0, i - 1, 0, 1, 1) end
end

local function checkPaste()
    local pixel = string.char(255, 128, 0, 255)
    local src = love.image.newImageData(2, 2, 'rgba8', string.rep(pixel, 4))
    local dst = love.image.newImageData(7, 5)
    pasteTiles(dst, src)
    assert(dst:getString() == string.rep(pixel, 35))
    local rows = 'abcdefgh' .. 'ijklmnop' .. 'qrstuvwx' .. 'yz012345'
    -- A nonuniform tile covers the destination exactly, including a short
    -- final replication. A published view must observe all writes.
    local tile = love.image.newImageData(2, 2, 'rgba8', rows:sub(1, 16))
    local full = love.image.newImageData(8, 6)
    local view = love.data.newDataView(full, 0, full:getSize())
    pasteTiles(full, tile)
    local band = string.rep(rows:sub(1, 8), 4) .. string.rep(rows:sub(9, 16), 4)
    assert(full:getString() == string.rep(band, 3) and view:getString() == full:getString())
    local shared = love.image.newImageData(8, 6)
    local owner = love.image.newImageData(8, 6)
    shared:paste(owner, 0, 0)
    pasteTiles(shared, tile)
    assert(shared:getString() == full:getString() and owner:getString() == string.rep('\0', 192))
    local odd = love.image.newImageData(6, 8)
    pasteTiles(odd, tile)
    assert(odd:getString() == string.rep(string.rep(rows:sub(1, 8), 3) ..
        string.rep(rows:sub(9, 16), 3), 3) .. string.rep('\0', 48))
    local stripes = love.image.newImageData(2, 4, 'rgba8', rows)
    local clipped = love.image.newImageData(2, 3)
    clipped:paste(stripes, 0, -1, 0, 0, 2, 4)
    assert(clipped:getString() == rows:sub(9))
    clipped:paste(stripes, 0, 1, 0, 0, 2, 2)
    assert(clipped:getString() == rows:sub(9, 16) .. rows:sub(1, 16))
    assert(stripes:getString() == rows)
    local line = love.image.newImageData(6, 1)
    line:paste(src, 0, 0, 0, 0, 1, 1)
    spread(line, line)
    assert(line:getString() == string.rep(pixel, 6))
    local calls = 0
    pasteTiles({paste = function(_, s, x, y)
        assert(s == src and x == (calls % 4) * 2 and y == math.floor(calls / 4) * 2)
        calls = calls + 1
    end}, src)
    assert(calls == 12)
end

local function recolor(image)
    image:mapPixel(function(x, y, r, g, b, a) return b, 1 - g, r, a end)
end

local function checkImageCopies()
    local red = string.char(255, 0, 0, 255)
    local blue = string.char(0, 0, 255, 255)
    local original = string.rep(red, 64)
    local a = love.image.newImageData(32, 2, 'rgba8', original)
    local b = love.image.newImageData(32, 2)
    local c = love.image.newImageData(32, 2)
    b:paste(a, 0, 0, 0, 0, 32, 2)
    c:paste(b, 0, 0, 0, 0, 32, 2)
    local snapshot = c:getString()
    a:setPixel(0, 0, 0, 0, 1)
    assert(a:getString() == blue .. original:sub(5))
    recolor(b)
    assert(b:getString() == string.rep(string.char(0, 255, 255, 255), 64))
    assert(c:getString() == original)
    b:paste(c, 0, 0, 0, 0, 32, 2)
    for x = 0, 31 do b:setPixel(x, 1, 0, 0, 1, 1) end
    assert(b:getString() == string.rep(red, 32) .. string.rep(blue, 32))
    assert(c:getString() == original)
    b:paste(c, 0, 0, 0, 0, 32, 2)
    b:paste(a, 1, 0, 0, 0, 1, 1)
    assert(b:getString() == red .. blue .. original:sub(9))
    assert(c:getString() == original)
    a:paste(c, 0, 0, 0, 0, 32, 2)
    a:mapPixel(function(x, y) return x % 2, 0, y, 1 end)
    assert(a:getString() ~= original and c:getString() == original)
    a:paste(c, 0, 0, 0, 0, 32, 2)
    local view = love.data.newDataView(a, 0, 8)
    a:paste(b, 0, 0, 0, 0, 32, 2)
    assert(view:getString() == red .. blue and c:getString() == original)
    b:paste(a, 0, 0, 0, 0, 32, 2)
    b:setPixel(0, 0, 0, 0, 1)
    assert(view:getString() == red .. blue)
    c:paste(b, 0, 0, 0, 0, 32, 2)
    local live = love.data.newDataView(b, 0, 8)
    b:setPixel(0, 0, 1, 0, 0)
    assert(live:getString() == red .. blue and c:getString():sub(1, 8) == blue .. blue)
    assert(snapshot == original)
    local d = love.image.newImageData(32, 2)
    for i = 1, 5 do d:paste(c, 0, 0, 0, 0, 32, 2) end
    c = nil
    collectgarbage('collect')
    assert(d:getString() == blue .. blue .. original:sub(9))
end

function love.load()
    checkPaste()
    checkImageCopies()
    local t = love.math.newTransform(2, 5, 0, 1, 2)
    assert(coordinates(t) == 7 * 519 - 519 * 520 / 2)
    local calls = 0
    local fake = setmetatable({}, {__index = function(self, name)
        assert(name == 'transformPoint')
        calls = calls + 1
        return function(_, x, y) return x, -y end
    end})
    assert(coordinates(fake) == 519 * 520 and calls == 519)
    local pcm = love.sound.newSoundData(263, 22050, 16, 1)
    samples(pcm, 262)
    for i = 0, 262 do assert(pcm:getSample(i) == (i % 3) - 1) end
    assert(mismatch(pcm) == -1)
    pcm:setSample(258, 0)
    assert(mismatch(pcm) == 258)
    pcm:setSample(258, -1)
    local abs = math.abs
    local checked = 0
    math.abs = function(x)
        checked = checked + 1
        return abs(x)
    end
    assert(mismatch(pcm) == -1 and checked == 263)
    math.abs = abs
    pcm:setSample(0, 0)
    assert(not pcall(samples, pcm, 263))
    assert(pcm:getSample(0) == -1)
    local image = love.image.newImageData(47, 19)
    local sum = 0
    for y = 0, 18 do
        for x = 0, 46 do
            local c = (x + y) % 2
            image:setPixel(x, y, c, 0, 1 - c, 1)
            sum = sum + image:getPixel(x, y)
        end
    end
    assert(sum == 446)
    recolor(image)
    local count = 0
    image:mapPixel(function(x, y, r, g, b, a)
        count = count + 1
        assert(r == 1 - (x + y) % 2 and g == 1 and b == (x + y) % 2 and a == 1)
        return r, g, b, a
    end)
    assert(count == 47 * 19)
    recolor({mapPixel = function(_, fn)
        local r, g, b, a = fn(0, 0, .25, .5, .75, 1)
        assert(r == .75 and g == .5 and b == .25 and a == 1)
        count = count + 1
    end})
    assert(count == 47 * 19 + 1)
    print('LÖVE method ranges passed')
    love.event.quit(0)
end
