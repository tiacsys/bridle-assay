-- SPDX-FileCopyrightText: 2026 TiaC Systems
-- SPDX-License-Identifier: Apache-2.0

-- The first assay: warm up, add the liquid, incubate, cool down.
-- Each step is a function. Try them with "script repl assay".

-- Other values: script start assay volume=2 incubate=30
params = {
    warm = { 37, unit = "C", min = 30, max = 90, help = "Temperature of the block" },
    cold = { 30, unit = "C", min = 22, max = 60, help = "Cool down below this" },
    volume = { 5, unit = "ml", min = 0.1, max = 10, help = "Liquid to add" },
    incubate = { 10, unit = "s", min = 1, max = 3600, help = "Time of the incubation" },
}

local incubation -- the timer of the incubation, started by add_liquid()

-- The syringe must hold this volume. Somebody else can use the pump, too.
local function expect_volume(ml)
    local holds = pump.volume()
    assert(math.abs(holds - ml) < 0.01, "the syringe holds " .. holds .. " ml, not " .. ml)
end

function setup()
    print("start at " .. heater.temperature() .. " C")
end

function heat()
    heater.set(params.warm) -- returns at once
end

function fill()
    pump.home()
    wait_until(pump.finished, { timeout = 60 })
    pump.move(params.volume)
    wait_until(pump.finished, { timeout = 60 })
    expect_volume(params.volume)
    print("filled: " .. pump.volume() .. " ml")
end

function warm_up()
    wait_until(heater.reached, { timeout = 60 })
    print("warm: " .. heater.temperature() .. " C")
end

function add_liquid()
    expect_volume(params.volume)
    -- The sample reacts as soon as the first liquid arrives. Thus the time of the
    -- incubation starts now, and not after the pump.
    incubation = timer.start(params.incubate)
    pump.move(-params.volume)
    wait_until(pump.finished, { timeout = 60 })
    expect_volume(0)
    print("added: " .. params.volume .. " ml")
end

function incubate()
    -- Without add_liquid(), for example at the prompt: wait the full time.
    local t = incubation or timer.start(params.incubate)
    incubation = nil
    t:join() -- wait for the rest of the time
end

function cool_down()
    heater.off()
    wait_until(function()
        return heater.temperature() < params.cold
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
