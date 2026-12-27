-- Reuse bounds across stationary steps, then invalidate them in different ways.
function love.load()
    local p = love.physics
    local w = p.newWorld(0, 0, false)
    local empty = p.newBody(w, 80, 0)
    local wall = p.newBody(w, 0, 0)
    local body = p.newBody(w, 2, 0, 'dynamic')
    local sensor = p.newFixture(wall, p.newCircleShape(3))
    sensor:setSensor(true)
    local disk = p.newFixture(body, p.newCircleShape(3))
    local begin, finish = 0, 0
    local function check(n)
        for i = 1, 4 do w:update(1 / 60) end
        assert(w:getContactCount() == n)
    end
    check(1)
    local saved = w:getContacts()[1]
    saved:setEnabled(false)
    w:update(1 / 60)
    assert(saved:isEnabled() and saved:isTouching() and w:getContacts()[1] == saved)
    disk:setCategory(2)
    sensor:setMask(2)
    check(0)
    sensor:setMask()
    check(1)
    disk:setGroupIndex(-2)
    sensor:setGroupIndex(-2)
    check(0)
    sensor:setFilterData(1, 65535, 0)
    check(1)
    body:setType('static')
    check(0)
    body:setType('dynamic')
    check(1)
    local filters = 0
    w:setContactFilter(function() filters = filters + 1; return false end)
    check(0)
    assert(filters == 4)
    w:setContactFilter(nil)
    disk:setCategory(1)
    disk:setGroupIndex(0)
    body:setPosition(40, 0)
    check(0)
    body:setPosition(2, 0)
    w:setCallbacks(function() begin = begin + 1 end, function() finish = finish + 1 end)
    check(1)
    empty:destroy()
    check(1)
    assert(begin == 1 and finish == 0)
    body:setPosition(40, 0)
    check(0)
    assert(finish == 1)
    body:setPosition(2, 0)
    check(1)
    local hit = w:getContacts()[1]
    check(1)
    assert(w:getContacts()[1] == hit)
    disk:setMask(1)
    check(0)
    disk:setMask()
    check(1)
    body:setActive(false)
    check(0)
    body:setActive(true)
    check(1)
    disk:destroy()
    check(0)
    disk = p.newFixture(body, p.newCircleShape(3))
    check(1)
    body:setLinearVelocity(600, 0)
    check(0)
    body:setLinearVelocity(0, 0)
    body:setPosition(2, 0)
    check(1)
    local shape = disk:getShape()
    disk:getShape()
    check(1)
    shape:setPoint(30, 0)
    check(0)
    shape:setRadius(35)
    check(1)
    disk:destroy()
    check(0)
    local offset = p.newFixture(body, p.newCircleShape(5, 0, 2))
    check(0)
    body:setAngle(math.pi)
    check(1)
    w:setCallbacks()
    check(1)
    sensor:setSensor(false)
    local start = body:getX()
    w:update(1 / 60)
    assert(body:getX() ~= start)
    offset:destroy()
    check(0)
    w:destroy()
    -- Shape copies are independent even before the first getShape call.
    local scene = p.newWorld(0, 0, false)
    local base = p.newBody(scene, 0, 0)
    local ball = p.newBody(scene, 0, 1, 'dynamic')
    local source = p.newCircleShape(4)
    local first = p.newFixture(base, source)
    first:setSensor(true)
    local second = p.newFixture(ball, source)
    source:setRadius(12)
    local retained = first:getShape()
    assert(retained == first:getShape() and math.abs(retained:getRadius() - 4) < 0.0001)
    retained:setRadius(5)
    assert(math.abs(second:getShape():getRadius() - 4) < 0.0001)
    local edge = p.newFixture(base, p.newEdgeShape(50, 0, 60, 0))
    local joint = p.newDistanceJoint(base, ball, 0, 0, 0, 1, true)
    scene:update(1 / 60)
    local contact = scene:getContacts()[1]
    assert(contact:isTouching())
    scene:destroy()
    assert(scene:isDestroyed() and base:isDestroyed() and ball:isDestroyed())
    assert(first:isDestroyed() and second:isDestroyed() and edge:isDestroyed())
    assert(joint:isDestroyed() and not contact:isTouching())
    assert(math.abs(retained:getRadius() - 5) < 0.0001)
    -- Each tick clears forces, updates velocities and moves the bodies. Check
    -- the same interval with a counted call and individual scalar updates.
    local function moving()
        local world = p.newWorld(0, 10, false)
        local b = p.newBody(world, 0, 1, 'dynamic')
        p.newFixture(b, p.newCircleShape(2))
        b:setLinearVelocity(9, 4)
        b:applyForce(1, -3)
        return world, b
    end
    local a, left = moving()
    local b, right = moving()
    for i = 1, 37 do a:update(1 / 60) end
    local n = 37
    while n > 0 do
        b:update(1 / 60)
        n = n - 1
    end
    assert(left:getX() == right:getX() and left:getY() == right:getY())
    local vx, vy = left:getLinearVelocity()
    local rx, ry = right:getLinearVelocity()
    assert(vx == rx and vy == ry)
    a:destroy()
    b:destroy()
    local ok = pcall(function() for i = 1, 3 do a:update(1 / 60) end end)
    assert(not ok)
    -- Disjoint endpoints do not prove disjoint paths. Compare the whole
    -- trajectory against scalar updates for both a crossing and a near miss.
    local function lanes(y, counted)
        local world = p.newWorld(0, 0, false)
        local wall = p.newBody(world, 0, 0)
        p.newFixture(wall, p.newRectangleShape(4, 4))
        local disk = p.newBody(world, -10, y, 'dynamic')
        p.newFixture(disk, p.newCircleShape(2))
        disk:setLinearVelocity(60, 0)
        if counted then
            for i = 1, 23 do world:update(1 / 60) end
        else
            local n = 23
            while n > 0 do world:update(1 / 60); n = n - 1 end
        end
        local x, dy = disk:getPosition()
        local vx = disk:getLinearVelocity()
        local contacts = world:getContactCount()
        disk:setPosition(0, 0)
        world:update(1 / 60)
        assert(world:getContactCount() == 1)
        world:destroy()
        return x, dy, vx, contacts
    end
    for _, y in ipairs({0, 5}) do
        local x, dy, vx, hits = lanes(y, true)
        local a, b, c, d = lanes(y, false)
        assert(x == a and dy == b and vx == c and hits == d)
        assert((y == 0 and x < 0) or (y == 5 and x > 0))
    end
    -- Check the first mismatch, short circuiting, method overrides and
    -- replacements of math.abs using the same compiled loop.
    local function deviations(items)
        for i = 1, #items do
            local x, y = items[i]:getPosition()
            if math.abs(x - 12) > 0.01 or math.abs(y - 7 * i) > 0.02 then return i end
        end
        return 0
    end
    local vectors = p.newWorld(0, 0, false)
    local items = {}
    for i = 1, 8 do
        items[i] = p.newBody(vectors, 12, 7 * i, 'dynamic')
        items[i]:setLinearVelocity(i * 4, 9)
    end
    assert(deviations(items) == 0)
    for i = 1, #items do
        local x, y = items[i]:getLinearVelocity()
        if math.abs(x - i * 4) > 0.01 or math.abs(y - 9) > 0.01 then error(i) end
    end
    items[4]:setY(29)
    assert(deviations(items) == 4)
    local calls, absolute = 0, math.abs
    math.abs = function(x) calls = calls + 1; return absolute(x) end
    assert(deviations(items) == 4 and calls == 8)
    math.abs = absolute
    local last = items[4]
    items[4] = {getPosition = function() calls = calls + 1; return 12, 28 end}
    assert(deviations(items) == 0 and calls == 9)
    items[4] = last
    items[6]:destroy()
    assert(deviations(items) == 4)
    last:setY(28)
    assert(not pcall(deviations, items))
    vectors:destroy()
    print('LÖVE physics sweep passed')
    love.event.quit(0)
end
