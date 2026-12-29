-- SPDX-FileCopyrightText: 2026 TiaC Systems
-- SPDX-License-Identifier: Apache-2.0

-- The first assay: warm up, add the liquid, incubate, cool down.
-- Each step is a function. Try them with "script repl assay".

local WARM = 37
local COLD = 30
local VOLUME = 5 -- ml
local INCUBATE = 10

-- The syringe must hold this volume. Somebody else can use the pump, too.
local function expect_volume(ml)
    local holds = pump.volume()
    assert(math.abs(holds - ml) < 0.01, "the syringe holds " .. holds .. " ml, not " .. ml)
end

function setup()
    print("start at " .. heater.temperature() .. " C")
end

function heat()
    heater.set(WARM) -- returns at once
end

function fill()
    pump.home()
    wait_until(pump.finished, { timeout = 60 })
    pump.move(VOLUME)
    wait_until(pump.finished, { timeout = 60 })
    expect_volume(VOLUME)
    print("filled: " .. pump.volume() .. " ml")
end

function warm_up()
    wait_until(heater.reached, { timeout = 60 })
    print("warm: " .. heater.temperature() .. " C")
end

function add_liquid()
    expect_volume(VOLUME)
    pump.move(-VOLUME)
    wait_until(pump.finished, { timeout = 60 })
    expect_volume(0)
    print("added: " .. VOLUME .. " ml")
end

function incubate()
    sleep(INCUBATE)
end

function cool_down()
    heater.off()
    wait_until(function()
        return heater.temperature() < COLD
    end, { timeout = 300 })
    print("cold: " .. heater.temperature() .. " C")
end

function main()
    heat()
    fill() -- the heater warms up in the meantime
    warm_up()
    add_liquid()
    incubate()
    cool_down()
    expect_volume(0) -- nothing came back
end

-- Also after an error and after "script stop".
function teardown()
    -- If one of these fails, the application switches off the rest.
    heater.off()
    pump.stop()
end
