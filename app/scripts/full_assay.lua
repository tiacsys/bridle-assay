-- SPDX-FileCopyrightText: 2026 TiaC Systems
-- SPDX-License-Identifier: Apache-2.0

-- The complete assay: check that the syringe and the detector are empty, fill
-- the syringe and warm up, push the liquid until the detector sees it, record
-- the signals, empty the syringe, cool down.
-- The texts are the same in each run, so that you can compare the runs.

-- Other values: script start full_assay volume=8 record=120
-- The tube up to the detector holds about 3 ml: less liquid never reaches it.
params = {
    warm = { 37, unit = "C", min = 30, max = 90, help = "Temperature of the block" },
    cold = { 30, unit = "C", min = 22, max = 60, help = "Cool down below this" },
    volume = { 5, unit = "ml", min = 3.5, max = 10, help = "Liquid to push at most" },
    rate = { 0.5, unit = "ml/s", min = 0.2, max = 2, help = "Flow rate of the push" },
    record = { 60, unit = "s", min = 1, max = 3600, help = "Time of the recording" },
}

local function wait_for_pump()
    wait_until(pump.finished, { timeout = 60 })
end

function check()
    -- record() cannot start while somebody else records. Find this out now,
    -- not after the heater and the pump have done their work. The text tells
    -- the user what to do.
    assert(not measure.recording(), "a recording runs already: use measure stop")

    -- Homing pushes a rest of the last run into the tube, and the detector does
    -- not see it. The volume is not known after a start, a fault or a stopped
    -- homing. Then pump.volume() is an error, and nobody notices a rest.
    local known, volume = pcall(pump.volume)
    if known and volume > 0 then
        error("the syringe is not empty: pump home, wait for 'idle, homed: yes', "
            .. "then tube new, or the result is wrong")
    end
    pump.home()
    wait_for_pump()
    assert(not measure.fluid(), "fluid at the detector, insert a new tube")
    print("detector is dry")
end

function fill()
    pump.move(params.volume)
    wait_for_pump()
    print("syringe is full")
end

function warm_up()
    wait_until(heater.reached, { timeout = 60 })
    print("warm")
end

-- The closed loop: the detector stops the pump.
function push()
    pump.move(-params.volume, params.rate) -- also ends without the detector
    wait_until(function()
        return measure.fluid() or pump.finished()
    end, { timeout = 60 })
    pump.stop()
    if not measure.fluid() then
        sleep(0.1) -- the samples of the last drop
    end
    assert(measure.fluid(), "no fluid at the detector, although the syringe is empty")
    print("fluid detected")
end

function record()
    measure.start(params.record)
    wait_until(function()
        -- After a fault, heater.reached() raises an error.
        assert(heater.reached(), "the heater does not hold the temperature")
        return measure.finished()
    end, { timeout = params.record + 5 })
    print("recorded")
    if measure.missed() > 0 then
        print("missing samples: " .. measure.missed())
    end
end

-- What is left goes through the used tube, not into the next one.
function empty()
    pump.move(-pump.volume())
    wait_for_pump()
    print("syringe is empty")
end

function cool_down()
    heater.off()
    wait_until(function()
        return heater.temperature() < params.cold
    end, { timeout = 300 })
    print("cold")
end

function main()
    check()
    heater.set(params.warm) -- returns at once
    fill() -- the heater warms up in the meantime
    warm_up()
    push()
    record()
    empty()
    cool_down()
end

-- Also after an error and after "script stop".
function teardown()
    -- If one of these fails, the application switches off the rest.
    measure.stop()
    heater.off()
    pump.stop()
end
